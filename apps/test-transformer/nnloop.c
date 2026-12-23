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

// ---------------------------------------------------------------------------
// test-transformer NN hooks -- the per-app "forward method" for C7x + MMA inference.
//
// The library (library/a72/src/nn.c) owns the mailbox + the worker thread; this
// file owns only WHAT the model sees and (optionally) how its output is used.
// Enable at runtime with: -n <net.bin> -i <io.bin>.
// ---------------------------------------------------------------------------

#include "nnloop.h"

void NnInit(void) {
  // one-time warmup / scaling-constant setup goes here
}

// A [TF_T x TF_C] window over the PRU state ring, oldest step first, ending at the
// newest completed slot. Each channel is a bounded sawtooth of that slot's PRU frame
// counter at a per-channel rate (Q16.16 fraction, centred to [-0.5, 0.5)), so the
// window slides with the control loop and the C7x output tracks live PRU data.
// Stand-in for real sensor channels: replace the inner expression with e.g.
//   fix16_to_float(mem->s->state[slot].<channel c>)
void NnForward(const pru_mem_t* mem, nn_feat_t* feat) {
  uint32_t newest = (mem->s->cbuff_index + STATE_BUFF_LEN - 1) % STATE_BUFF_LEN;
  for (int t = 0; t < TF_T; t++) {
    uint32_t slot  = (newest + STATE_BUFF_LEN - (TF_T - 1) + t) % STATE_BUFF_LEN;
    uint32_t frame = mem->s->state[slot].frame;
    for (int c = 0; c < TF_C; c++) {
      fix16_t f = (fix16_t)((frame * (uint32_t)(c + 1) * 64u) & 0xFFFF);  // [0,1) in Q16.16
      feat->x[t * TF_C + c] = fix16_to_float(f) - 0.5f;
    }
  }
}

void NnInterpret(const nn_out_t* out) {
  // Template: the result is consumed via the log schema (format.c) and the PRU
  // snapshot of cpu_state.nn -- nothing extra to do here.
  (void)out;
}

void NnCleanup(void) {
}
