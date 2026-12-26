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

#include "edgecap.h"

volatile register uint32_t __R31;

// The loop timer's counter (ICSSG IEP0 count register, PRU-local address).
#define TIMER_COUNT (*(volatile uint32_t*) 0x0002E010u)

// The timer restarts at 0 on every tick and PRU0 publishes the new tick number a
// few instructions later. An edge stamped inside this many timer counts of the
// restart waits them out before reading the tick number, so the number it reads
// is the tick the stamp belongs to. 64 counts = 256 ns at 250 MHz.
#define TICK_WORD_GUARD 64u

uint32_t edgecap_on = 0;

static uint32_t mask;
static uint32_t was_high;
static const volatile uint32_t* tick_word;
static uint32_t count;
static uint32_t last_tick;
static uint32_t last_offset;

void EdgeCapInit(uint8_t r31_bit, const volatile uint32_t* tick) {
  mask      = (uint32_t) 1u << r31_bit;
  tick_word = tick;
  was_high  = (__R31 & mask) ? 1u : 0u;    // a line that idles high is not an edge
  count = 0;
  last_tick = 0;
  last_offset = 0;
  edgecap_on = 1;
}

void EdgeCapService(void) {
  uint32_t high = (__R31 & mask) ? 1u : 0u;
  if (high && !was_high) {
    uint32_t offset = TIMER_COUNT;
    if (offset < TICK_WORD_GUARD)
      while (TIMER_COUNT < TICK_WORD_GUARD);
    last_tick   = *tick_word;
    last_offset = offset;
    count++;
  }
  was_high = high;
}

void EdgeCapRead(edgecap_t* out) {
  out->count     = count;
  out->ticks_ago = *tick_word - last_tick;
  out->offset    = last_offset;
}
