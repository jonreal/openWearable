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

#ifndef _MEM_TYPES_
#define _MEM_TYPES_

#include <stddef.h>
#include "state.h"
#include "error.h"

#define PRU_CTRL_BASE     0x00022000
//#define STATE_BUFF_LEN    149
#define STATE_BUFF_LEN    96

// Debug pins
#define PRU0_DEBUG_PIN  5
#define PRU1_DEBUG_PIN  8

// Structures ----------------------------------------------------------------

// Owned-words signaling labels (enum, not #define). Explicit masks: this struct
// is a shared-memory ABI across clpru, gcc (A72) and gcc (R5F), so no bitfields.
// App command/signal bits use 8..30 (named per app in its state.h); bit 31
// avoided (int enum, --c99).
enum arm_bit {            // written only by the A72
  ARM_RUN   = 1u << 0,    // enable the control loop
  ARM_ARMED = 1u << 1,    // command channel: changes accepted only while set
  ARM_R5F_UP = 1u << 2,   // the R5F control firmware is running: PRU0 watches its heartbeat
};

// Watchdog. The A72 app and the R5F each count up a heartbeat word while they
// are alive. PRU0 looks at both every tick and raises a fault if one stands
// still for longer than this, so a dead, hung or paused Linux app (or a hung
// R5F) stops the run through every core's Cleanup instead of leaving the
// outputs as they were.
#define HEARTBEAT_TIMEOUT_MS  100u
enum pru_bit {            // written only by the owning PRU (pru0 / pru1)
  PRU_READY = 1u << 0,    // driver + app init complete
  PRU_FAULT = 1u << 1,    // reserved; fault today via shared_mem_t.fault
};

// Shared Memory -> mapped to SRAM
typedef struct {
  volatile uint32_t cbuff_index;
  state_t state[STATE_BUFF_LEN];
  cpu_state_t cpu_state;
  r5f_state_t r5f_state;
  volatile error_t fault;      // latched fault (fail-stop); the A72 reads .raised
  // Owned-words signaling: ONE writer per word; every core reads all of it.
  volatile uint32_t arm;       // A72-owned : ARM_RUN + A72->PRU commands
  volatile uint32_t pru0;      // PRU0-owned: PRU_READY/FAULT + signals
  volatile uint32_t pru1;      // PRU1-owned: PRU_READY/FAULT + signals
  volatile uint32_t pru0_tick; // PRU0-owned: tick n has started (PRU0 owns the timer)
  volatile uint32_t pru0_seq;  // PRU0-owned: state update of tick n is done
  volatile uint32_t pru1_seq;  // PRU1-owned: control update of tick n is done
  volatile uint32_t arm_beat;  // A72-owned : heartbeat, counts up while the app is alive
  volatile uint32_t r5f_beat;  // R5F-owned : heartbeat, counts up every pass of its loop
  volatile uint32_t arm_gap;   // PRU0-owned: longest time arm_beat stood still this run (ticks)
  volatile uint32_t r5f_gap;   // PRU0-owned: the same for r5f_beat
} shared_mem_t;

// Lookuptable
typedef struct {
  int16_t lut[1000];
} lut_mem_t;

// Pointers to memory
typedef struct {
  shared_mem_t* s;
  param_mem_t* p;
  lut_mem_t* l;
} pru_mem_t;

// Counters
typedef struct {
  uint32_t frame;
  uint32_t index;
} pru_count_t;

#endif

