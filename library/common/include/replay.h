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

#ifndef _REPLAY_H_
#define _REPLAY_H_

#include <stdint.h>

// Replay: a recorded signal played back as if a sensor were producing it.
//
// The A72 reads a recorded trial from a file (-r <file>) and keeps a small ring
// in shared memory filled with its samples; a real-time core takes one sample
// from the ring whenever its sensor would have delivered one (ReplayPop, below).
// The real-time side sets the pace, so the samples come out at exactly the rate
// that core runs at, and everything downstream sees an ordinary sensor.
//
// Uses: running an app without its sensor attached, and running a whole
// pipeline on known data so its output can be checked.
//
// One sample is a "frame" of up to REPLAY_MAX_CH values, each a raw 32-bit
// number exactly as it is in the file (an ADC count, a label, a fix16 value).
//
// The ring lives in the parameter page of the shared RAM, above the parameter
// struct (which must stay smaller than REPLAY_RAM_OFFSET - param_ram_offset).
// One writer per word: the A72 owns `head`, `n_ch` and `ended`; the core that
// pops owns `tail` and `underruns`.

#define REPLAY_MAX_CH      28u
#define REPLAY_RING        16u            // frames; a power of two (16 x 28 values fit the space)
#define REPLAY_RAM_OFFSET  0xE800u        // from the start of the shared RAM (params are at 0xE000)

typedef struct {
  volatile uint32_t head;                 // frames put in so far            (A72)
  volatile uint32_t tail;                 // frames taken out so far         (reader)
  volatile uint32_t n_ch;                 // values per frame; 0 = replay is off (A72)
  volatile uint32_t ended;                // 1 once the last frame of the file is in the ring (A72)
  volatile uint32_t underruns;            // times the reader found the ring empty (reader)
  volatile int32_t  frame[REPLAY_RING][REPLAY_MAX_CH];
} replay_mem_t;

// Take the next frame: copies n_ch values to out[]. Returns 1 if a frame was
// taken, 0 if replay is off or has ended, and -1 if the ring was empty although
// more is to come (counted in `underruns`; out[] is left as it was).
static inline int ReplayPop(replay_mem_t* r, int32_t* out) {
  uint32_t n = r->n_ch;
  uint32_t tail = r->tail;
  if (n == 0u)
    return 0;
  if (tail == r->head) {
    if (r->ended)
      return 0;
    r->underruns++;
    return -1;
  }
  if (n > REPLAY_MAX_CH)
    n = REPLAY_MAX_CH;
  for (uint32_t i = 0; i < n; i++)
    out[i] = r->frame[tail % REPLAY_RING][i];
  r->tail = tail + 1u;
  return 1;
}

#endif /* _REPLAY_H_ */
