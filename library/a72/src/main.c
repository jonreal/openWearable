/* Copyright 2017 Jonathan Realmuto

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

#include "config.h"
#include "cmd.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <signal.h>
#include <unistd.h>
#include <time.h>
#include <string.h>
#include <sys/mman.h>
#include <fcntl.h>
#include "mem_types.h"
#include "pru.h"
#include "log.h"
#include "ui.h"
#include "format.h"
#include "r5f.h"

volatile sig_atomic_t doneFlag;


// ---------------------------------------------------------------------------
// Name of the core recorded in a fault.
static const char* CoreName(unsigned core) {
  static const char* const name[] = { "PRU0", "PRU1", "A72", "R5F" };
  return core < 4 ? name[core] : "?";
}

int main(int argc, char **argv) {
  doneFlag = 0;
  char buff[65536] = {0,};
  pru_mem_t pru_mem;
  int c;
  ui_flags_t uiflags = UiInitFlags();
  char configfile[512] = {0};
  char lutfile[256] = "/root/openWearable/apps/config/";
  int configFlag = 0;
  int lutFlag = 0;
  int nodmaFlag = 0;
  int statsFlag = 0;
  int nnFlag = 0;
  char netfile[256] = {0};
  char iofile[256] = {0};
  int dspCore = 0;
  int runSeconds = 0;
  char logfile[256] = {0};
  while((c = getopt(argc, argv, "vu:r:c:l:dsn:i:p:t:o:")) != -1) {
    switch (c) {
      case 'v':
        uiflags.debug = 1;
        break;
      //case 'r':
      //  uiflags.rospublish = 1;
      //  break;
      case 'u':
        strcat(uiflags.udphost,optarg);
        printf("\nUDP channel host: %s.\n\n",uiflags.udphost);
        uiflags.udppublish = 1;
        break;
      case 'c':
        ConfigPath(APP_DIR, optarg, configfile, sizeof(configfile));
        printf("\nConfig file: %s.\n\n", configfile);
        configFlag = 1;
        break;
      case 'l':
        strcat(lutfile,optarg);
        printf("\nLoading LUT file: %s.\n\n", lutfile);
        lutFlag = 1;
        break;
      case 'd':
        nodmaFlag = 1;
        printf("\nDMA transfers disabled.\n\n");
        break;
      case 's':
        statsFlag = 1;
        printf("\nPerformance statistics enabled.\n\n");
        break;
      case 'n':
        snprintf(netfile, sizeof(netfile), "%s", optarg);
        nnFlag = 1;
        printf("\nC7x net file: %s.\n\n", netfile);
        break;
      case 'i':
        snprintf(iofile, sizeof(iofile), "%s", optarg);
        printf("\nC7x io file: %s.\n\n", iofile);
        break;
      case 't':
        runSeconds = atoi(optarg);
        printf("\nRun time limit: %d s.\n\n", runSeconds);
        break;
      case 'o':
        snprintf(logfile, sizeof(logfile), "%s", optarg);
        printf("\nLogging the whole run to %s.\n\n", logfile);
        break;
      case 'r':
        snprintf(uiflags.replay, sizeof(uiflags.replay), "%s", optarg);
        printf("\nReplaying %s as the sensor.\n\n", uiflags.replay);
        break;
      case 'p':
        dspCore = atoi(optarg);
        printf("\nC66x filter service on core %d.\n\n", dspCore);
        break;
    }
  }

  PruReportLeftover();   // before the cores are restarted: did the last app die?

  if(PruInit(FWSUFFIX) != 0) {
    printf("PruInit() failed.");
    return -1;
  }
  printf("PRUs initialized.\n");

  if (PruMemMap(&pru_mem) != 0) {
    printf("PruMemMap() failed.");
    return -1;
  }
  printf("Pru memory mapped.\n");

  PruPrintDebugBuffer(pru_mem.p->debug_buff);

  if (PruLoadParams(configFlag ? configfile : NULL, pru_mem.p) != 0) {
    if (configFlag)
      printf("\nThe config file was not applied; not starting.\n");
    PruRestart();   // the PRU firmware was loaded above to map its memory: stop it again
    return -1;
  }
  buff[0] = '\0';
  FormatSprintParams(pru_mem.p, buff);
  fprintf(stdout,buff);
  if (lutFlag) {
    if (PruLoadLut(lutfile,pru_mem.l) != 0) {
      printf("\nLookup table file not found!\n");
    }
  }

  // The PRU firmware reads its parameters once, as it starts: the loop period
  // (fs_ticks) and whatever a hook's Init uses. It was started above, before the
  // parameters of THIS run were written, so restart it now that they are in
  // place. Without this the PRUs run with the previous run's parameters, and on
  // the first run after a boot (parameter memory still zero) the loop timer
  // never fires and nothing ticks.
  if(PruInit(FWSUFFIX) != 0) {
    printf("PruInit() failed.");
    return -1;
  }

  PruPrintDebugBuffer(pru_mem.p->debug_buff);
  UiWelcome();


  // Set flags in the UI flags structure
  uiflags.nodma = nodmaFlag;
  uiflags.show_stats = statsFlag;
  uiflags.nn_enable = nnFlag;
  uiflags.dsp_core = dspCore;
  uiflags.run_seconds = runSeconds;
  snprintf(uiflags.app, sizeof(uiflags.app), "%s", FWSUFFIX);
  if (nnFlag) {
    if (iofile[0] == '\0') {
      printf("\n-n requires -i <io descriptor>.\n");
      return -1;
    }
    snprintf(uiflags.nn_net, sizeof(uiflags.nn_net), "%s", netfile);
    snprintf(uiflags.nn_io,  sizeof(uiflags.nn_io),  "%s", iofile);
  } else {
    printf("\nNN inference disabled. Pass -n <net.bin> -i <io.bin> to enable.\n\n");
  }
  if (UiInit(&pru_mem,uiflags) != 0) {
    printf("Tui init failed.\n");
    return -1;
  }

  // Both PRUs must have finished their init before the loop is enabled.
  if (PruWaitReady(pru_mem.s) != 0) {
    printf("PRU firmware did not come up.\n");
    UiCleanup();
    return -1;
  }
  pru_mem.s->fault.raised = 0;   // clear a stale record before the run

  // -o <file>: log the whole run without the menu (unattended runs, tests).
  if (logfile[0] != '\0') {
    UiNewLogFile(logfile);
    UiStartLog();
  }

  // -u <host>: telemetry goes out; commands may come back (disarmed until "arm 1").
  if (uiflags.udppublish)
    CmdInit(&pru_mem);

  PruEnable(1, pru_mem.s);
  UiStartRunClock();
  // PRU ticking -> ICSSG clocked; stop park + load control fw. Once it runs, PRU0
  // watches its heartbeat.
  if (R5fInit(FWSUFFIX) == 0)
    PruArmSet(pru_mem.s, ARM_R5F_UP);

  if (uiflags.debug) {
    circbuff_t* cb = LogNewCircBuff();
    while (!UiShouldExit()) {
      LogDebugWriteState(pru_mem.s, cb, buff);
    }
    PruPrintDebugBuffer(pru_mem.p->debug_buff);
  } else {
    UiLoop(&pru_mem);
  }

  // Every way out ends here: the menu's exit, Ctrl-C / SIGTERM, the -t limit, or
  // a fault raised by a real-time core (which has already stopped both PRUs).
  CmdCleanup();   // no more commands (they write to the event log); disarms
  if (pru_mem.s->fault.raised) {
    char detail[160];
    snprintf(detail, sizeof(detail), "\"code\": %u, \"core\": \"%s\", \"context\": %u, \"fault_frame\": %u",
             (unsigned) pru_mem.s->fault.code, CoreName(pru_mem.s->fault.core),
             (unsigned) pru_mem.s->fault.context, (unsigned) pru_mem.s->fault.frame);
    UiLogEvent("fault", detail);
  }
  // Stop taking records now, while the loop still runs, but close the file only
  // after the loop has ended: writing the last of a long log to the card can take
  // a while. (Records taken after the PRUs stop would be stale ring slots.) The
  // shared memory is still readable until the PRUs are restarted below.
  int logging = UiLogging();
  if (logging)
    UiStopLog();
  PruArmClear(pru_mem.s, ARM_R5F_UP);   // the R5F is about to stop on purpose: not a fault
  R5fCleanup();   // stop the R5F before the PRU (ICSSG stays clocked under it)
  PruEnable(0, pru_mem.s);
  if (logging)
    UiSaveLog();
  PruRestart();

  int faulted = pru_mem.s->fault.raised;
  if (faulted) {
    fprintf(stderr,
            "\n[FAULT] run stopped: code=%u core=%s context=0x%06x frame=%u\n",
            (unsigned) pru_mem.s->fault.code,
            CoreName(pru_mem.s->fault.core),
            (unsigned) pru_mem.s->fault.context,
            (unsigned) pru_mem.s->fault.frame);
  }
  printf("Heartbeats: longest gap %u ms (A72), %u ms (R5F); a gap over %u ms stops the run.\n",
         (unsigned) (pru_mem.s->arm_gap * 1000u / pru_mem.p->fs_hz),
         (unsigned) (pru_mem.s->r5f_gap * 1000u / pru_mem.p->fs_hz), (unsigned) HEARTBEAT_TIMEOUT_MS);
  UiPublishStatus(0);   // tell a listening host the run has ended, and why
  UiCleanup();
  return faulted ? 2 : 0;
}
