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

#ifndef _DSP_H_
#define _DSP_H_

#include "mem_types.h"

// A72 <-> C66x filter service plumbing (generic; what is filtered and where the
// result goes is the app's, in the Dsp* hooks below).
//
// DspStart() first puts the right firmware on the chosen C66x core: the app's own
// image if it has one (apps/<app>/c66loop.c, installed as j7-c66_N-<app>-fw.ow),
// otherwise the default image (c66/ow). It then opens the core's mailbox
// (c66/ow/src/ow_c66.h protocol), sends the app's config and spawns a worker thread. The thread follows
// the PRU state ring: every sample the PRU completes is passed to the C66x
// exactly once and in order, in blocks of DspBlock() samples, so the filters on the
// C66x see one continuous stream. A result is at most about one block plus two PRU
// ticks old (test/latency.py measures it); smaller blocks cost more A72 time. After each block the per-channel envelopes come back and
// are handed to DspPublish().
//
// Enable at run time with -p <core> (1 or 2). An app that does not define the
// hooks gets the weak defaults in dsp.c, which leave the service off.

#define DSP_MAX_CH        24u
#define DSP_MAX_SECTIONS  4u
#define DSP_N_USER        8u

// One biquad section, a0 = 1:  y = b0 x + b1 x[-1] + b2 x[-2] - a1 y[-1] - a2 y[-2]
typedef struct {
  float b0, b1, b2, a1, a2;
} dsp_biquad_t;

// What the C66x hooks are told. The default hooks apply the biquad cascade to
// every channel, then the envelope env += alpha * (y*y - env), reported as
// sqrt(env); an app's own hooks may use the fields differently.
typedef struct {
  uint32_t     n_sections;              // 0 .. DSP_MAX_SECTIONS
  float        env_alpha;               // 0 < alpha <= 1
  dsp_biquad_t section[DSP_MAX_SECTIONS];
  float        user[DSP_N_USER];        // app-defined numbers for the app's own C66x hooks
} dsp_config_t;

// What comes back after each block.
typedef struct {
  uint32_t n_ch;
  float    env[DSP_MAX_CH];             // per-channel value at the end of the block (envelope)
  uint32_t stamp;                       // state.frame of the block's last sample
  uint32_t blocks;                      // blocks processed so far
  uint32_t drops;                       // PRU samples the worker missed (should stay 0)
  int32_t  status;                      // 0 = ok, >0 = C66x error code, <0 = no answer
  uint32_t cycles;                      // C66x CPU cycles the block took
} dsp_result_t;

// --- app hooks (weak defaults in dsp.c) ---------------------------------------
uint32_t DspChannels(void);                                   // channels to filter; 0 = service unused
uint32_t DspBlock(const pru_mem_t* mem);  /* called once, before DspConfig */                                    // PRU samples per block (default 10); sets the delay
void     DspConfig(dsp_config_t* cfg);                        // fill in the filter
float    DspSample(const state_t* s, uint32_t ch);            // channel `ch` of one completed PRU sample
void     DspPublish(pru_mem_t* mem, const dsp_result_t* r);   // store the result where the app wants it

// --- library -------------------------------------------------------------------
// Returns 0 on success; on failure the service is simply not running.
int  DspStart(pru_mem_t* pru_mem, int core, const char* app);
void DspStop(void);

#endif /* _DSP_H_ */
