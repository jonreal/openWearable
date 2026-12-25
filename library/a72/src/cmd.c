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

#include "cmd.h"
#include "config.h"
#include "pru.h"
#include "ui.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/time.h>

#define CMD_PORT 1501

static pru_mem_t*    g_pm    = NULL;
static int           g_sock  = -1;
static pthread_t     g_thread;
static volatile int  g_run   = 0;

// Per-app hook. The default accepts any parameter the app marked CFG_LIVE in its
// ow_config[] table, with that table's range check. An app overrides this
// (uiloop.c) to map other names, e.g. to command bits in the arm word.
__attribute__((weak)) int CmdApply(pru_mem_t* pm, const char* name, float value) {
  if (ConfigSetLive(pm->p, name, (double) value) != 0) {
    fprintf(stderr, "[cmd] refused: %s %g (not a live parameter, or out of range)\n", name, value);
    return -1;
  }
  return 0;
}

static void* CmdRxLoop(void* arg) {
  (void) arg;
  char buf[256];
  while (g_run) {
    ssize_t n = recv(g_sock, buf, sizeof(buf) - 1, 0);
    if (n <= 0) continue;                 // timeout / error -> re-check g_run
    buf[n] = '\0';
    char name[64];
    char arg[128] = "";
    float value;
    if (sscanf(buf, "%63s %127s", name, arg) < 1)
      continue;

    // Recording is not actuation, so it does not need the channel armed.
    if (strcmp(name, "record_start") == 0) {
      int rc = UiRecordStart(arg);
      fprintf(stderr, "[cmd] rx: record_start %s -> %s\n", arg, rc == 0 ? "recording" : "refused");
      continue;
    }
    if (strcmp(name, "record_stop") == 0) {
      UiRecordStop();
      fprintf(stderr, "[cmd] rx: record_stop\n");
      continue;
    }
    if (sscanf(arg, "%f", &value) != 1 || !isfinite(value))
      continue;
    for (char* c = name; *c; c++)          // names are plain words; keep the event log valid JSON
      if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
            *c == '_' || *c == '-' || *c == '.'))
        *c = '_';
    fprintf(stderr, "[cmd] rx: %s %.3f\n", name, value);   // arrival log (low rate)
    if (strcmp(name, "arm") == 0) {       // the single gate (the A72 owns the arm word)
      if (value != 0.0f) PruArmSet(g_pm->s, ARM_ARMED);     // (two threads write this word: pru.c)
      else               PruArmClear(g_pm->s, ARM_ARMED);
      UiLogEvent(value != 0.0f ? "arm" : "disarm", NULL);
    } else {
      char detail[160];
      snprintf(detail, sizeof(detail), "\"name\": \"%s\", \"value\": %.9g", name, value);
      if (!(g_pm->s->arm & ARM_ARMED))       // no other change unless armed
        UiLogEvent("ignored", detail);
      else
        UiLogEvent(CmdApply(g_pm, name, value) == 0 ? "set" : "refused", detail);
    }
  }
  return NULL;
}

void CmdInit(pru_mem_t* pm) {
  g_pm = pm;
  PruArmClear(g_pm->s, ARM_ARMED);        // disarmed at startup

  g_sock = socket(AF_INET, SOCK_DGRAM, 0);
  if (g_sock < 0) { printf("cmd: socket failed\n"); return; }

  int one = 1;
  setsockopt(g_sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));  // rebind after restart

  struct sockaddr_in a;
  memset(&a, 0, sizeof(a));
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  a.sin_port = htons(CMD_PORT);
  if (bind(g_sock, (struct sockaddr*) &a, sizeof(a)) < 0) {
    printf("cmd: cannot bind port %d\n", CMD_PORT);
    close(g_sock); g_sock = -1; return;
  }
  // recv timeout so the thread can notice g_run==0 and exit.
  struct timeval tv = { 0, 200000 };
  setsockopt(g_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  g_run = 1;
  pthread_create(&g_thread, NULL, CmdRxLoop, NULL);
  printf("cmd channel: listening on udp:%d (disarmed)\n", CMD_PORT);
}

void CmdCleanup(void) {
  if (!g_run) return;
  g_run = 0;
  pthread_join(g_thread, NULL);
  PruArmClear(g_pm->s, ARM_ARMED);        // and at the end
  if (g_sock >= 0) close(g_sock);
  g_sock = -1;
}
