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

#ifndef _TUI_H__
#define _TUI_H_

#include "pru.h"
#include <pthread.h>
#include "log.h"
#include "udp.h"

typedef struct {
  int debug;
  int logging;
  int logfile;
//  int rospublish;
  int udppublish;
  char udphost[64];
  int nodma;        // Flag to disable DMA transfers
  int show_stats;   // Flag to show performance statistics
  int nn_enable;    // Flag to run C7x TIDL inference (-n given)
  char nn_net[256]; // compiled net.bin path
  char nn_io[256];  // io descriptor path
  int dsp_core;     // C66x core for the filter service (-p 1|2); 0 = off
  char app[64];     // app name (firmware suffix), to find the app's own C66x image
  int run_seconds;  // -t <seconds>: end the run by itself after this long; 0 = no limit
  char replay[256]; // -r <file>: a recorded trial to play back as the sensor (replay.h); "" = off
} ui_flags_t;

typedef struct {
  unsigned int counter;
  ui_flags_t flag;
  pru_mem_t* pru_mem;
  cpu_state_t* cpu_state;
  log_t* log;
  udp_t* udp;
//  rospub_t* ros;
//  char rosbuffer[1024];
} ui_data_t;

extern int UiLoop(const pru_mem_t* pru_mem);
extern void UiPrintMenu(const pru_mem_t* pru_mem);

ui_flags_t UiInitFlags(void);
int UiInit(pru_mem_t* pru_mem, ui_flags_t flags);
int UiCleanup(void);
void UiNewLogFile(char* log_file);
void UiStartLog(void);
void UiStopAndSaveLog(void);
void UiStopLog(void);    // stop taking records (the file stays open)
void UiSaveLog(void);    // close the file

void UiWelcome(void);
void UiPollForUserInput(void);
void UiSetCmd(const pru_mem_t* pru_mem, uint32_t mask);    // A72->PRU: assert command
void UiClearCmd(const pru_mem_t* pru_mem, uint32_t mask);  // A72->PRU: deassert command
int  UiGetCmd(const pru_mem_t* pru_mem, uint32_t mask);    // read own command bit
int  UiSignaled(const pru_mem_t* pru_mem, uint32_t mask);  // PRU->A72 signal (either core)
void UiPollSignal(const pru_mem_t* pru_mem, uint32_t mask, int value);
int  UiShouldExit(void);     // Ctrl-C / SIGTERM, a raised fault, or the -t limit: end the run
void UiStartRunClock(void);  // start the -t clock

int UiLogging(void);
void UiPublishStatus(int running);     // one STATUS frame to the host (with -u)
int UiRecordStart(const char* trial);  // start / stop a log on the host's request
void UiRecordStop(void);
void UiLogEvent(const char* event, const char* detail);

// Change one of the app's parameters (a name from its ow_config[] table) from the
// app's own menu. The value gets the table's range check, and the change goes into
// the event log like one sent from the host. Returns 0, or -1 if it was refused.
int UiSetParam(const char* name, double value);   // LogEvent on the current log, if any

#endif /* _TUI_H_ */
