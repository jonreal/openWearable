/* Copyright 2018 Jonathan Realmuto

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

#include "pru.h"
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>

// The board-specific values used below — rp_pru0, rp_pru1, pru_fw_prefix — are
// defined per SoC in board.c (declared in pru.h), so this file is board-agnostic.

// ---------------------------------------------------------------------------
// Function: int PruMemMap(pru_mem_t)
//
//  This function sets pointers to pru0RAM, pru1RAM, sharedRAM
//
// Inputs:    pru_mem_t* - pointer to pru_mem pointer struct
// Outputs:   returns 0 on success
// ---------------------------------------------------------------------------
// NOTE: this is the one function that differs from the am335x/main pru.c — the
// J721E uses a unified single mmap of the ICSSG shared RAM with param/LUT at
// offsets within it, vs am335x's three separate PRU0-DRAM/PRU1-DRAM/shared-RAM
// maps. Everything else in this file is byte-identical to main's pru.c.
int PruMemMap(pru_mem_t* pru_mem) {

  int fd = open("/dev/mem", O_RDWR | O_SYNC);
  volatile uint32_t* base = mmap(
      NULL, 0x10000, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
      (off_t) global_sharedram_base
  );
  if (base == MAP_FAILED) {
    printf("ERROR: mmap shared RAM\n");
    close(fd);
    return -1;
  }

  pru_mem->s = (shared_mem_t*) base;
  pru_mem->p = (param_mem_t*) ((uintptr_t) base + param_ram_offset);
  pru_mem->l = (lut_mem_t*) ((uintptr_t) base + lut_ram_offset);

  close(fd);

  PruCtlReset(pru_mem->s);

  char buff[1024] = {0,};
  PruSprintMalloc(pru_mem, buff);
  fprintf(stdout, buff);
  return 0;
}


int PruWriteFirmware(char* suffix) {
  int rtn;
  char buf[64];
  char path[256];

  // PRU0
  memset(buf, 0, sizeof(buf));
  snprintf(buf, sizeof(buf), "%s-pru0-%s-fw%s", pru_fw_prefix, suffix, pru_fw_ext);
  snprintf(path, sizeof(path), "%s/firmware", rp_pru0);
  int fd = open(path, O_WRONLY);
  if (fd == -1) {
    printf("pru0 - failed to open firmware location");
    return -1;
  }
  rtn = write(fd, buf, strlen(buf));
  close(fd);
  if (rtn == -1) {
    printf("pru0 - failed writing firmware location");
    return -1;
  }

  // PRU1
  memset(buf, 0, sizeof(buf));
  snprintf(buf, sizeof(buf), "%s-pru1-%s-fw%s", pru_fw_prefix, suffix, pru_fw_ext);
  snprintf(path, sizeof(path), "%s/firmware", rp_pru1);
  fd = open(path, O_WRONLY);
  if (fd == -1) {
    printf("pru1 - failed to open firmware location");
    return -1;
  }
  rtn = write(fd, buf, strlen(buf));
  close(fd);
  if (rtn == -1) {
    printf("pru1 - failed writing firmware location");
    return -1;
  }
  return 0;
}

// ---------------------------------------------------------------------------
// Function: int PruWaitRunning(const char* rp_path)
//
//  Polls a remoteproc's "state" until it reports "running" (bounded ~1 s).
//  The PRU boot after a "start" write is asynchronous; on a cold run the
//  firmware load takes tens of ms, during which the PRU's memInit() zeroes
//  pru_ctl and would clobber an enable bit the A-core set too early. Waiting for
//  "running" here closes that race so memInit() completes before PruEnable().
//
// Outputs:   0 once running, -1 on timeout/error
// ---------------------------------------------------------------------------
static int PruWaitRunning(const char* rp_path) {
  char state_path[256] = {0};
  snprintf(state_path, sizeof(state_path), "%s/state", rp_path);
  char buf[64];
  for (int i = 0; i < 100; i++) {        // 100 * 10 ms = ~1 s ceiling
    int fd = open(state_path, O_RDONLY);
    if (fd == -1)
      return -1;
    memset(buf, 0, sizeof(buf));
    int rtn = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (rtn > 0 && strcmp(buf, "running\n") == 0)
      return 0;
    usleep(10000);                       // 10 ms between polls
  }
  return -1;
}

// ---------------------------------------------------------------------------
// Function: int PruInit(void)
//
//  This function restarts and loads pru firmware (rproc).
//
// Outputs:   0 for success
// ---------------------------------------------------------------------------
int PruInit(char* suffix){
  int rtn;
  char buf[64] = {0};
  char path[256];

  if (PruRestart() == -1) {
    printf("restart pru failed.\n");
    return -1;
  }

  if (PruWriteFirmware(suffix) == -1) {
    printf("firmware write failed\n");
    return -1;
  }

  // PRU0
  snprintf(path, sizeof(path), "%s/state", rp_pru0);
  int fd = open(path, O_RDWR);
  if (fd == -1) {
    printf("pru0 - failed to open remoteproc driver");
    return -1;
  }
  memset(buf, 0, sizeof(buf));
  rtn = write(fd, "start", 5);
  close(fd);
  if (rtn == -1) {
    printf("pru0 - failed to start");
    printf(buf);
    return -1;
  }

  // PRU1
  snprintf(path, sizeof(path), "%s/state", rp_pru1);
  fd = open(path, O_RDWR);
  if (fd == -1) {
    printf("pru1 - failed to open remoteproc driver");
    return -1;
  }
  memset(buf, 0, sizeof(buf));
  rtn = write(fd, "start", 5);
  close(fd);
  if (rtn == -1) {
    printf("pru1 - failed to start");
    printf(buf);
    return -1;
  }

  // Wait for both cores to actually reach "running" before returning, so the
  // PRU's memInit() (which zeroes pru_ctl) finishes before the A-core enables.
  if (PruWaitRunning(rp_pru0) == -1) {
    printf("pru0 - did not reach running state\n");
    return -1;
  }
  if (PruWaitRunning(rp_pru1) == -1) {
    printf("pru1 - did not reach running state\n");
    return -1;
  }
  return 0;
}

// ---------------------------------------------------------------------------
// Function: int PruRestart(void)
//
//  This function restarts pru cores.
//
// Outputs:   0 for success
// ---------------------------------------------------------------------------
int PruRestart(void) {
  int rtn;
  char buf[64];
  char path[256];

  // PRU0
  snprintf(path, sizeof(path), "%s/state", rp_pru0);
  int fd = open(path, O_RDWR);
  if (fd == -1) {
    printf("pru0 - failed to open remoteproc driver");
    return -1;
  }
  memset(buf, 0, sizeof(buf));
  rtn = read(fd, buf, sizeof(buf));
  if (rtn == -1) {
    printf("pru0 - failed to read state");
    printf(buf);
    return -1;
  }
  if (strcmp(buf,"offline\n") == 0) {
    close(fd);
  } else {
    rtn = write(fd, "stop", 4);
    close(fd);
    if (rtn == -1) {
      printf("pru0 - failed to stop");
      printf(buf);
      return -1;
    }
  }

  // PRU1
  snprintf(path, sizeof(path), "%s/state", rp_pru1);
  fd = open(path, O_RDWR);
  if (fd == -1) {
    printf("pru1 - failed to open remoteproc driver");
    return -1;
  }
  memset(buf, 0, sizeof(buf));
  rtn = read(fd, buf, sizeof(buf));
  if (rtn == -1) {
    printf("pru1 - failed to read state");
    printf(buf);
    return -1;
  }
  if (strcmp(buf,"offline\n") == 0) {
    close(fd);
  } else {
    rtn = write(fd, "stop", 4);
    close(fd);
    if (rtn == -1) {
      printf("pru1 - failed to stop");
      printf(buf);
      return -1;
    }
  }
  return 0;
}

// ---------------------------------------------------------------------------
// Function: int PruCleanup(void)
//
// Restarts prus.
//
// Outputs:   0 for success
// ---------------------------------------------------------------------------
int PruCleanup(void) {
  if (PruRestart() == -1) {
    printf("restart pru failed.\n");
    return -1;
  }
  return 0;
}

// ---------------------------------------------------------------------------
// Function: void PruCtlReset(void)
//
// This function clears flow bit feild used by prus.
//
// Input:   pointer to pru control stuct (pru_ctl_t).
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// The arm word (A72 -> PRU: ARM_RUN, ARM_ARMED, app command bits).
//
// Only the A72 writes it, but from more than one thread: the main thread
// (run/stop, app commands) and the command-channel thread (arm/disarm). A plain
// `s->arm |= bit` from two threads can lose one of the changes. So the bits are
// kept in a private copy that is changed atomically, and the shared word is
// written from that copy; the writer checks the copy again afterwards, so the
// last write always carries every change. No lock: safe from a signal handler.
// (The shared word itself is device memory, where atomic instructions are not
// guaranteed to work, hence the copy.)
// ---------------------------------------------------------------------------
static uint32_t arm_copy = 0;

static void arm_publish(shared_mem_t* s) {
  uint32_t v;
  do {
    v = __atomic_load_n(&arm_copy, __ATOMIC_SEQ_CST);
    s->arm = v;
  } while (v != __atomic_load_n(&arm_copy, __ATOMIC_SEQ_CST));
}

void PruArmSet(shared_mem_t* s, uint32_t mask) {
  __atomic_fetch_or(&arm_copy, mask, __ATOMIC_SEQ_CST);
  arm_publish(s);
}

void PruArmClear(shared_mem_t* s, uint32_t mask) {
  __atomic_fetch_and(&arm_copy, ~mask, __ATOMIC_SEQ_CST);
  arm_publish(s);
}

// ---------------------------------------------------------------------------
// An app that exits normally stops its PRUs. If they are still listed as running
// when the next app starts, the previous one died (crash, kill, power to Linux
// only...). Nobody was left to report why the run ended, so read the fault
// record it left in shared memory and print it, before the restart clears it.
// With the watchdog this is normally "the A72 heartbeat stopped".
// ---------------------------------------------------------------------------
void PruReportLeftover(void) {
  char path[256], buf[32] = {0};
  snprintf(path, sizeof(path), "%s/state", rp_pru0);
  int fd = open(path, O_RDONLY);
  if (fd == -1)
    return;
  ssize_t n = read(fd, buf, sizeof(buf) - 1);
  close(fd);
  if (n <= 0 || strncmp(buf, "running", 7) != 0)
    return;                               // stopped normally: nothing to report

  fd = open("/dev/mem", O_RDONLY | O_SYNC);
  if (fd == -1)
    return;
  const shared_mem_t* s = mmap(NULL, 0x10000, PROT_READ, MAP_SHARED, fd, (off_t) global_sharedram_base);
  close(fd);
  if (s == MAP_FAILED)
    return;
  static const char* const core_name[] = { "PRU0", "PRU1", "A72", "R5F" };
  unsigned core = s->fault.core;
  if (s->fault.raised)
    printf("\nNote: the previous app did not shut down; its cores were still loaded.\n"
           "The previous run ended with a fault: code=%u core=%s context=0x%06x frame=%u\n\n",
           (unsigned) s->fault.code, core < 4 ? core_name[core] : "?",
           (unsigned) s->fault.context, (unsigned) s->fault.frame);
  else
    printf("\nNote: the previous app did not shut down; its cores were still loaded, with no fault recorded.\n\n");
  munmap((void*) s, 0x10000);
}

void PruCtlReset(shared_mem_t* s) {
  __atomic_store_n(&arm_copy, 0, __ATOMIC_SEQ_CST);
  s->arm = 0; s->pru0 = 0; s->pru1 = 0;
  s->pru0_tick = 0; s->pru0_seq = 0; s->pru1_seq = 0;
  s->arm_beat = 0;
}

// ---------------------------------------------------------------------------
// Function: void PruSprintMemoryAllocation(const pru_mem_t* pru_mem,
//                                          char* buff)
//
//  This function prints the size of each chunk of memory, eg, shared memory,
//  parameter memory and lookup table. The second function stores the string
//  in a buff.
//
//  Input: pointer to buff
// ---------------------------------------------------------------------------
void PruSprintMalloc(const pru_mem_t* pru_mem, char* buff) {
  sprintf(buff,
          "#\n#Memory Allocation:\n"
          "#\tParameter memory: %zu bytes.\n"
          "#\tLookup table memory: %zu bytes.\n"
          "#\tData memory: %zu bytes.\n#",
          sizeof(*(pru_mem->p)),
          sizeof(*(pru_mem->l)),
          sizeof(*(pru_mem->s)));
}

// ----------------------------------------------------------------------------
// Function: void PruEnable(int en, pru_ctl_t* ctl)
//
//  This function sets the enbable bit in the flow bit feild to 1 (enable).
// ---------------------------------------------------------------------------
void PruEnable(int en, shared_mem_t* s) {
  if (en == 1)
    PruArmSet(s, ARM_RUN);
  else
    PruArmClear(s, ARM_RUN);
}

// ---------------------------------------------------------------------------
// Function: int PruWaitReady(const shared_mem_t* s)
//
//  Wait until both PRUs have finished their init (driver + app Init hooks) and
//  published PRU_READY in their own signal word. Enabling before that would
//  start the loop on a core that is still setting up.
//
// Outputs:   0 once both are ready, -1 after 2 s
// ---------------------------------------------------------------------------
int PruWaitReady(const shared_mem_t* s) {
  for (int waited_ms = 0; waited_ms < 2000; waited_ms++) {
    if ((s->pru0 & PRU_READY) && (s->pru1 & PRU_READY))
      return 0;
    usleep(1000);
  }
  printf("PRUs not ready: pru0=0x%x pru1=0x%x\n", (unsigned)s->pru0, (unsigned)s->pru1);
  return -1;
}

// ---------------------------------------------------------------------------
// Function: void printDebugBuffer(void)
//
//  This function prints the debug buff.
// ---------------------------------------------------------------------------
void PruPrintDebugBuffer(const volatile uint32_t* db) {
  printf("\n\n---- Debug Buffer ----\n");
  for (int i=0; i<10; i++) {
    printf("0x%X\t %u\t %i\t %i\n",
            db[i], db[i], (int32_t)db[i], fix16_to_int(db[i]));
  }
}


/* ----------------------------------------------------------------------------
 * Functions: void loadLookUpTable(char* file)
 *
 * This function loads lookup table (Feedforward) from file to memory.
 * ------------------------------------------------------------------------- */
int PruLoadLut(char* file, lut_mem_t* l)
{
  FILE* fp = fopen(file, "r");
  float value;

  if(fp != NULL){
    for(int i=0; i<1000; i++){
      fscanf(fp, "%f\n", &value);
      // Scale signal by 100 to store as int16_t
      l->lut[i] = (int16_t)fix16_to_int(fix16_from_float(value * 100.0));
    }
    fclose(fp);
    return 0;
  }
  printf("File not found\n");
  return -1;
}
