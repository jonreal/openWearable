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

#include "ui.h"
#include <stdlib.h>
#include <stdio.h>
#include <signal.h>
#include <sys/time.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "cpuloop.h"
#include "log.h"
#include "pru.h"
#include "debug.h"
#include "format.h"
#include "nn.h"
#include "dsp.h"
#include "config.h"
#include "rt.h"
#include "replayer.h"
//#include "roshelper.h"

volatile sig_atomic_t input_ready;
volatile sig_atomic_t sigexit;
ui_data_t uidata;

static struct timespec run_deadline;     // end of a -t run; tv_sec 0 = no limit

static void sigintHandler(int sig) {     // Ctrl-C and SIGTERM: end the run cleanly
  sigexit = 1;
  signal(sig, SIG_IGN);
}

// ---------------------------------------------------------------------------
static void UiInputCallback(int sig) {
  input_ready = 1;
}

// ---------------------------------------------------------------------------
// Heartbeat (mem_types.h): PRU0 stops the run if arm_beat stands still for
// HEARTBEAT_TIMEOUT_MS. It is counted by a small real-time thread, every 5 ms,
// so that an ordinary pause of the main thread does not stop a run: closing a
// large log (fsync) can block the main thread for longer than the timeout.
//
// The thread dies with the process and stops with it (crash, kill, SIGSTOP), so
// those are caught. To also catch a main thread that has hung for good, it stops
// beating if the timer callback has not run for MAIN_STALL_LIMIT_MS.
// ---------------------------------------------------------------------------
#define HEARTBEAT_PERIOD_US   5000
#define MAIN_STALL_LIMIT_MS   2000
static volatile uint32_t timer_ticks = 0;     // counted by the timer callback (main thread)
static volatile int      heartbeat_run = 0;
static pthread_t         heartbeat_thread;

static void* UiHeartbeat(void* arg) {
  (void) arg;
  sigset_t set;                           // the timer signal stays on the main thread
  sigemptyset(&set);
  sigaddset(&set, SIGALRM);
  sigaddset(&set, SIGIO);
  sigaddset(&set, SIGINT);
  sigaddset(&set, SIGTERM);
  pthread_sigmask(SIG_BLOCK, &set, NULL);
  RtThisThread("Heartbeat", RT_BRIDGE_PRIORITY + 10);

  uint32_t seen = timer_ticks;
  uint32_t stalled_ms = 0;
  while (heartbeat_run) {
    if (timer_ticks != seen) {
      seen = timer_ticks;
      stalled_ms = 0;
    } else {
      stalled_ms += HEARTBEAT_PERIOD_US / 1000;
    }
    if (stalled_ms < MAIN_STALL_LIMIT_MS)
      uidata.pru_mem->s->arm_beat++;
    usleep(HEARTBEAT_PERIOD_US);
  }
  return NULL;
}

static void UiTimerCallback(int sig) {

  timer_ticks++;                         // the heartbeat thread watches this

  //DebugPinHigh();

  // always update circular buffer
  LogCircBuffUpdate(uidata.log);

  if (uidata.flag.logging)
    LogWriteStateToFile(uidata.log);

  //if (uidata.flag.rospublish) {
  //  FormatSprintPublishState(
  //    &uidata.log->pru_mem->s->state[uidata.log->cbuff->end % STATE_BUFF_LEN],
  //    uidata.rosbuffer);
  //  RosPubPublish(uidata.ros, uidata.rosbuffer);
  //}

  if (uidata.flag.udppublish) {
    UdpPublish(uidata.log, uidata.udp);
    static unsigned schema_beat = 0;
    if ((schema_beat++ % 200) == 0)      // about once a second: lets a late listener start
      UdpPublishSchema(uidata.udp);
    if ((schema_beat % 40) == 0)         // five times a second
      UiPublishStatus(1);
  }

  CpuLoop(uidata.cpu_state);

  //DebugPinLow();
}
// ----------------------------------------------------------------------------


// ----------------------------------------------------------------------------
// Function init_tui()
// ----------------------------------------------------------------------------
ui_flags_t UiInitFlags(void) {
  ui_flags_t f;
  f.debug = 0;
  f.logging = 0;
  f.logfile = 0;
  //f.rospublish = 0;
  f.udppublish = 0;
  f.nodma = 1;
  f.show_stats = 0;  // Stats hidden by default
  f.nn_enable = 0;   // C7x inference off unless -n is given
  f.nn_net[0] = '\0';
  f.nn_io[0] = '\0';
  f.dsp_core = 0;    // C66x filter service off unless -p is given
  f.run_seconds = 0; // no run-time limit unless -t is given
  f.replay[0] = '\0';
  f.app[0] = '\0';
  return f;
}

int UiInit(pru_mem_t* pru_mem, ui_flags_t flags) {

  sigexit = 0;
  run_deadline.tv_sec = 0;
  signal(SIGINT, sigintHandler);
  signal(SIGTERM, sigintHandler);

  uidata.flag = flags;

  uidata.log = LogInit(pru_mem);

  //uidata.rosbuffer[0] = '\0';
  uidata.counter = 0;
  uidata.pru_mem = pru_mem;
  uidata.cpu_state = &pru_mem->s->cpu_state;
  // The PRU clears its state ring at start but not this block, which the A72 writes
  // (C7x and C66x results): clear it, so a run never shows the previous run's values.
  for (size_t i = 0; i < sizeof(cpu_state_t) / sizeof(uint32_t); i++)
    ((volatile uint32_t*) uidata.cpu_state)[i] = 0u;
  // The R5F clears its own block when its firmware starts, which is a moment after
  // the loop is enabled: clear it here too, so the first ticks do not show the
  // previous run's values.
  for (size_t i = 0; i < sizeof(r5f_state_t) / sizeof(uint32_t); i++)
    ((volatile uint32_t*) &pru_mem->s->r5f_state)[i] = 0u;

  // Set the use_dma flag in the log structure based on the nodma flag
  //if (uidata.log && uidata.flag.nodma) {
  //  printf("DMA disabled by command line flag\n");
  //  uidata.log->use_dma = 0;
  //} 
  // Set the show_stats flag in the log structure
  if (uidata.log) {
    uidata.log->show_stats = uidata.flag.show_stats;
  }

  CpuInit(uidata.cpu_state);

  if (uidata.flag.nn_enable) {
    if (NnStart(pru_mem, uidata.flag.nn_net, uidata.flag.nn_io) != 0) {
      printf("C7x inference init failed -- continuing without it.\n");
      uidata.flag.nn_enable = 0;
    }
  }

  if (uidata.flag.dsp_core) {
    if (DspStart(pru_mem, uidata.flag.dsp_core, uidata.flag.app) != 0) {
      printf("C66x filter service init failed -- continuing without it.\n");
      uidata.flag.dsp_core = 0;
    }
  }

  if (uidata.flag.replay[0] != '\0') {
    if (ReplayStart(pru_mem, uidata.flag.replay) != 0) {
      printf("Replay init failed.\n");
      return -1;
    }
  }

  if (uidata.flag.udppublish)
    uidata.udp = UdpInit(flags.udphost);

  //if (uidata.flag.rospublish)
  //  uidata.ros = RosPubInit();

  // init debug pin
  if (DebugInit() != 0) {
    printf("DebugInit() failed.");
    return -1;
  }

  // Setup stdin flags
  if (fcntl(0, F_SETOWN, getpid()) == -1) {
    printf("F_SETOWN error.\n");
    return -1;
  }
  if (fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_ASYNC | O_NONBLOCK) == -1) {
    printf("Error setting stdin fd flags.\n");
    return -1;
  }

  // Setup action for SIGIO for user inputs
  struct sigaction action_ui;
  action_ui.sa_handler = UiInputCallback;
  sigemptyset(&action_ui.sa_mask);
  action_ui.sa_flags = 0;
  if (sigaction(SIGIO, &action_ui, NULL) == -1)
    printf("Error sigaction\n");

  // Setup action for SIGVTALRM
  struct sigaction action_timer;
  sigset_t block_mask;
  sigfillset(&block_mask);
  action_timer.sa_handler = UiTimerCallback;
  action_timer.sa_mask = block_mask;
  action_timer.sa_flags = 0;
  if (sigaction(SIGALRM, &action_timer, NULL) == -1)
    printf("Error sigvtalrm\n");

  // Configure timer (60 Hz)
	struct itimerval timer;
 	timer.it_value.tv_sec = 0;
 	timer.it_value.tv_usec = 5000;
 	timer.it_interval.tv_sec = 0;
 	timer.it_interval.tv_usec = 5000;
	setitimer(ITIMER_REAL, &timer, NULL);

  heartbeat_run = 1;
  if (pthread_create(&heartbeat_thread, NULL, UiHeartbeat, NULL) != 0) {
    printf("Could not start the heartbeat thread.\n");
    heartbeat_run = 0;
    return -1;
  }

  printf("TUI initialized.\n");
  fflush(stdout);
  return 0;
}

void UiStartLog(void) {
  uidata.flag.logging = 1;
}

// The two halves of UiStopAndSaveLog, for the end of a run (main.c): stop taking
// records, and later close the file.
void UiStopLog(void) {
  uidata.flag.logging = 0;
}

void UiSaveLog(void) {
  LogSaveFile(uidata.log);
  uidata.flag.logfile = 0;
}

void UiStopAndSaveLog(void) {
  if (uidata.flag.logging) {
    uidata.flag.logging = 0;
    LogSaveFile(uidata.log);
  }
  uidata.flag.logging = 0;
  uidata.flag.logfile = 0;
}

void UiNewLogFile(char* log_file) {
  if (LogNewFile(uidata.log, log_file) == 0)
    uidata.flag.logfile = 1;
}

// One STATUS frame to the host (no-op without -u). `running` is 0 for the last
// frame of a run, sent from main() after the cores have stopped.
void UiPublishStatus(int running) {
  if (!uidata.flag.udppublish || uidata.udp == NULL)
    return;
  static const char* const core_name[] = { "PRU0", "PRU1", "A72", "R5F" };
  const shared_mem_t* s = uidata.pru_mem->s;
  unsigned core = s->fault.core;
  char text[700];
  snprintf(text, sizeof(text),
           "app=%s running=%d armed=%d logging=%d file=%.400s fault=%d code=%u core=%s context=0x%06x frame=%u",
           uidata.flag.app, running, (s->arm & ARM_ARMED) ? 1 : 0, uidata.flag.logging,
           uidata.flag.logging ? uidata.log->file : "-",
           s->fault.raised ? 1 : 0, (unsigned) s->fault.code, core < 4 ? core_name[core] : "?",
           (unsigned) s->fault.context, (unsigned) s->fault.frame);
  UdpPublishStatus(uidata.udp, text);
}

// A line in the current log's event file (log.h); nothing if no log is being written.
void UiLogEvent(const char* event, const char* detail) {
  if (uidata.log != NULL)
    LogEvent(uidata.log, event, detail);
}

int UiSetParam(const char* name, double value) {
  char detail[160];
  int rc = ConfigSet(uidata.pru_mem->p, name, 0, value);
  snprintf(detail, sizeof(detail), "\"name\": \"%s\", \"value\": %.7g, \"from\": \"menu\"", name, value);
  UiLogEvent(rc == 0 ? "set" : "refused", detail);
  return rc;
}

// Start a log from the host (command "record_start <trial>"): datalog/<trial>,
// relative to where the app was started, like the menu's `s`. The name may hold
// letters, digits, '-', '_' and '.', nothing else, so it cannot leave datalog/.
// Returns 0 if a log is now being written.
int UiRecordStart(const char* trial) {
  if (uidata.flag.logging)
    return 0;                             // already recording: leave it
  size_t n = strlen(trial);
  if (n == 0 || n > 100 || trial[0] == '.')
    return -1;
  for (size_t i = 0; i < n; i++) {
    char c = trial[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
          c == '-' || c == '_' || c == '.'))
      return -1;
  }
  char path[160];
  mkdir("datalog", 0755);                 // exists already, normally
  snprintf(path, sizeof(path), "datalog/%s", trial);
  UiNewLogFile(path);
  if (!uidata.flag.logfile)
    return -1;
  UiStartLog();
  return 0;
}

// Stop it (command "record_stop"). Called from the command thread, while the
// timer callback on the main thread may be in the middle of writing a record:
// stop new records first, give that callback time to finish, then close the file.
void UiRecordStop(void) {
  if (!uidata.flag.logging)
    return;
  uidata.flag.logging = 0;
  usleep(20000);                          // four timer periods
  LogSaveFile(uidata.log);
  uidata.flag.logfile = 0;
}


void UiPollForUserInput(void) {
  input_ready = 0;
  while (1)
    if (input_ready || UiShouldExit())
      break;
}

void UiWelcome(void) {
  printf("\n"
         "-----------------------------\n"
         " Welcome to openWearable v0.1\n"
         "-----------------------------\n");
  printf("\nPress enter to start\n\n");
  getchar();
}

// A72->PRU commands (the A72 owns the arm word): set/clear/read own command bits.
// Through PruArmSet/Clear, because the command-channel thread writes the same word.
void UiSetCmd(const pru_mem_t* pru_mem, uint32_t mask) {
  PruArmSet(pru_mem->s, mask);
}
void UiClearCmd(const pru_mem_t* pru_mem, uint32_t mask) {
  PruArmClear(pru_mem->s, mask);
}
int UiGetCmd(const pru_mem_t* pru_mem, uint32_t mask) {
  return (pru_mem->s->arm & mask) != 0;
}

// PRU->A72 signals (the PRUs own pru0/pru1): read (OR of both cores), or block
// until the bits reach `value`.
int UiSignaled(const pru_mem_t* pru_mem, uint32_t mask) {
  return ((pru_mem->s->pru0 | pru_mem->s->pru1) & mask) != 0;
}
void UiPollSignal(const pru_mem_t* pru_mem, uint32_t mask, int value) {
  while (!UiShouldExit())
    if (UiSignaled(pru_mem, mask) == (value != 0))
      break;
}

// One question for every loop on the A72: should the run end now? True after
// Ctrl-C or SIGTERM, when a real-time core has raised a fault, or when the run
// time given with -t has passed. App menus loop on this, so a fault or a time
// limit ends the app through its normal clean-up instead of leaving it waiting
// for a key.
int UiShouldExit(void) {
  // Every waiting loop on the main thread (the menu, a live watch, the -v screen)
  // calls this once per pass, so this is also where such a loop gives up the CPU:
  // without the nap it would keep one A72 core busy for the whole run. The
  // real-time work is on the PRUs and in the timer callback, not here.
  usleep(1000);
  if (sigexit)
    return 1;
  if (uidata.pru_mem && uidata.pru_mem->s->fault.raised)
    return 1;
  if (ReplayFinished())                  // -r: the recorded trial has been played to its end
    return 1;
  if (run_deadline.tv_sec != 0) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec > run_deadline.tv_sec ||
        (now.tv_sec == run_deadline.tv_sec && now.tv_nsec >= run_deadline.tv_nsec))
      return 1;
  }
  return 0;
}

// Start the -t clock (called when the control loop is enabled). 0 = no limit.
void UiStartRunClock(void) {
  run_deadline.tv_sec = 0;
  if (uidata.flag.run_seconds > 0) {
    clock_gettime(CLOCK_MONOTONIC, &run_deadline);
    run_deadline.tv_sec += uidata.flag.run_seconds;
  }
}

int UiLogging(void) {
  return uidata.flag.logging;
}


int UiCleanup(void) {

  alarm(0);
  if (heartbeat_run) {
    heartbeat_run = 0;
    pthread_join(heartbeat_thread, NULL);
  }

  if (uidata.flag.nn_enable)
    NnStop();

  if (uidata.flag.dsp_core)
    DspStop();

  if (uidata.flag.replay[0] != '\0')
    ReplayStop();

  if(fcntl(0, F_SETOWN, getpid()) == -1){
    printf("F_SETOWN error.\n");
    return -1;
  }
  if(fcntl(0, F_SETFL, fcntl(0, F_GETFL) & ~O_ASYNC & ~O_NONBLOCK) == -1){
    printf("Error setting stdin fd flags.\n");
    return -1;
  }
//  DebugCleanup();
  //if (uidata.flag.rospublish)
  //  RosPubCleanup(uidata.ros);
  LogCleanup(uidata.log);
  CpuCleanup();
  return 0;
}

