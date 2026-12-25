/* Copyright 2026 Jonathan Realmuto

 Licensed under the Apache License, Version 2.0 (the "License");
 you may not use this file except in compliance with the License.
 You may obtain a copy of the License at

     http://www.apache.org/licenses/LICENSE-2.0

 Unless required by applicable law or agreed to in writing, software
 distributed under the License is distributed on an "AS IS" BASIS,
 WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 See the License for the specific language governing permissions and
 limitations under the License.
=============================================================================*/

#include "replayer.h"
#include "rt.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// The replay ring sits above the parameter struct in the same page.
_Static_assert(sizeof(param_mem_t) <= 0x800, "param_mem_t has grown into the replay ring (replay.h)");
_Static_assert(sizeof(replay_mem_t) <= 0x800, "the replay ring no longer fits below the lookup table (replay.h)");

#define FEED_PERIOD_US 500               // the ring holds REPLAY_RING frames of slack

static replay_mem_t*     g_ring  = NULL;
static int32_t*          g_data  = NULL;   // n_frames x n_ch, as in the file
static uint32_t          g_nch   = 0;
static uint32_t          g_total = 0;      // frames in the file
static pthread_t         g_thr;
static volatile int      g_run   = 0;
static volatile int      g_done  = 0;

// Read the log header and pick the columns to replay: every 32-bit column except
// `frame`. Fills col_offset[] (byte offset of each picked column in a record).
// Returns the record size, or 0 if this is not a usable log.
static size_t parse_header(const char* header, uint32_t* col_offset, uint32_t* n_cols) {
  const char* f = strstr(header, "#fields:");
  const char* r = strstr(header, "#record_bytes:");
  if (f == NULL || r == NULL)
    return 0;
  size_t record = (size_t) strtoul(r + 14, NULL, 10);
  size_t offset = 0;
  *n_cols = 0;
  f += 8;
  while (*f == ' ') f++;
  while (*f != '\0' && *f != '\n') {
    char name[64], type[16];
    if (sscanf(f, "%63[^:,\n]:%15[^,\n]", name, type) != 2)
      return 0;
    size_t width = (strstr(type, "64") != NULL) ? 8 : (strstr(type, "16") != NULL && strcmp(type, "fix16") != 0) ? 2
                 : (strcmp(type, "u8") == 0 || strcmp(type, "i8") == 0) ? 1 : 4;
    int is32 = strcmp(type, "u32") == 0 || strcmp(type, "i32") == 0 || strcmp(type, "fix16") == 0;
    if (is32 && strcmp(name, "frame") != 0 && *n_cols < REPLAY_MAX_CH)
      col_offset[(*n_cols)++] = (uint32_t) offset;
    offset += width;
    f += strcspn(f, ",\n");
    if (*f == ',') f++;
  }
  return (offset == record) ? record : 0;
}

static int load(const char* file) {
  FILE* fp = fopen(file, "rb");
  if (fp == NULL) { printf("Replay: cannot open %s\n", file); return -1; }
  fseek(fp, 0, SEEK_END);
  long size = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  char* raw = malloc((size_t) size + 1);
  if (raw == NULL || fread(raw, 1, (size_t) size, fp) != (size_t) size) {
    printf("Replay: cannot read %s\n", file);
    fclose(fp); free(raw); return -1;
  }
  fclose(fp);
  raw[size] = '\0';

  char* data = strstr(raw, "#DATA\n");
  uint32_t col_offset[REPLAY_MAX_CH];
  size_t record = 0;
  if (data != NULL) {
    *data = '\0';                          // header is now a string
    record = parse_header(raw, col_offset, &g_nch);
    data += 6;
  }
  if (record == 0 || g_nch == 0) {
    printf("Replay: %s is not an openWearable log with 32-bit columns\n", file);
    free(raw); return -1;
  }
  g_total = (uint32_t) (((size_t) size - (size_t) (data - raw)) / record);
  g_data = malloc((size_t) g_total * g_nch * sizeof(int32_t));
  if (g_data == NULL) { free(raw); return -1; }
  for (uint32_t i = 0; i < g_total; i++)
    for (uint32_t c = 0; c < g_nch; c++)
      memcpy(&g_data[(size_t) i * g_nch + c], data + (size_t) i * record + col_offset[c], 4);
  free(raw);
  printf("Replay: %s, %u frames of %u values.\n", file, (unsigned) g_total, (unsigned) g_nch);
  return 0;
}

// Put frames into the ring while there is room. A frame's values are written
// before `head` moves, so the reader never sees a half-written frame.
static uint32_t fill(uint32_t pos) {
  uint32_t head = g_ring->head;
  while (pos < g_total && (uint32_t) (head - g_ring->tail) < REPLAY_RING) {
    for (uint32_t c = 0; c < g_nch; c++)
      g_ring->frame[head % REPLAY_RING][c] = g_data[(size_t) pos * g_nch + c];
    head++;
    pos++;
    g_ring->head = head;
  }
  if (pos == g_total)
    g_ring->ended = 1u;
  return pos;
}

static void* feeder(void* arg) {
  sigset_t set;                           // keep the control-side signals on the main thread
  sigemptyset(&set);
  sigaddset(&set, SIGALRM);
  sigaddset(&set, SIGIO);
  sigaddset(&set, SIGINT);
  pthread_sigmask(SIG_BLOCK, &set, NULL);
  RtThisThread("Replay", RT_BRIDGE_PRIORITY);

  uint32_t pos = (uint32_t) (uintptr_t) arg;
  while (g_run) {
    pos = fill(pos);
    if (pos == g_total && g_ring->tail == g_ring->head) {
      usleep(100000);                     // the last frames taken still have to reach the log
      g_done = 1;
    }
    usleep(FEED_PERIOD_US);
  }
  return NULL;
}

int ReplayStart(pru_mem_t* pru_mem, const char* file) {
  g_ring = (replay_mem_t*) ((uintptr_t) pru_mem->s + REPLAY_RAM_OFFSET);
  g_ring->n_ch = 0u;                      // off while the ring is set up
  if (load(file) != 0)
    return -1;
  g_ring->head = 0u;
  g_ring->tail = 0u;
  g_ring->ended = 0u;
  g_ring->underruns = 0u;
  uint32_t pos = fill(0u);                // the reader starts with a full ring
  g_ring->n_ch = g_nch;
  g_done = 0;
  g_run = 1;
  if (pthread_create(&g_thr, NULL, feeder, (void*) (uintptr_t) pos) != 0) {
    printf("Replay: pthread_create failed\n");
    g_run = 0;
    g_ring->n_ch = 0u;
    return -1;
  }
  return 0;
}

void ReplayStop(void) {
  if (g_run) {
    g_run = 0;
    pthread_join(g_thr, NULL);
    printf("Replay: %u of %u frames taken, ring empty %u times.\n",
           (unsigned) g_ring->tail, (unsigned) g_total, (unsigned) g_ring->underruns);
  }
  if (g_ring != NULL)
    g_ring->n_ch = 0u;
  free(g_data);
  g_data = NULL;
}

int ReplayFinished(void) {
  return g_done;
}
