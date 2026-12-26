/* Copyright 2024 Jonathan Realmuto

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

#ifndef _EDGECAP_H_
#define _EDGECAP_H_

#include <stdint.h>

// Edge capture: time-stamps the rising edges of one PRU input (an R31 bit), for
// signals too short to be seen by sampling the pin once per tick, e.g. an
// external trigger pulse.
//
// The PRU main loops call EdgeCapPoll() while they wait (for the next tick, and
// for the other PRU), so the pin is watched whenever no app hook is running. An
// edge is stamped with the tick it arrived in and the timer count within that
// tick. A pulse that starts and ends inside one hook is missed: keep the hooks of
// the capturing core shorter than the shortest pulse.
//
// Use, in the app's pruloop.c on the core whose pin it is:
//   Init hook:         EdgeCapInit(bit, &mem->s->pru0_tick);
//   UpdateState hook:  EdgeCapRead(&e);   // e.count, e.ticks_ago, e.offset

typedef struct {
  uint32_t count;      // rising edges seen since EdgeCapInit
  uint32_t ticks_ago;  // last edge: how many ticks before the current one it arrived
  uint32_t offset;     // last edge: timer counts after the start of its tick
} edgecap_t;

extern uint32_t edgecap_on;       // 0 until EdgeCapInit

// r31_bit: the input (R31.n). tick: the shared tick word (pru0_tick).
void EdgeCapInit(uint8_t r31_bit, const volatile uint32_t* tick);
void EdgeCapService(void);
void EdgeCapRead(edgecap_t* out);

// For the wait loops in the PRU main files: costs one test when capture is off.
static inline void EdgeCapPoll(void) {
  if (edgecap_on)
    EdgeCapService();
}

#endif
