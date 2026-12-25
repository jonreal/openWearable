/* Copyright 2018-2026 Jonathan Realmuto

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
// gesture model hooks: what the C7x model sees and what is done with its output.
// Enable with -n <net.bin> -i <io.bin> (the compiled model in this directory).
// ---------------------------------------------------------------------------

#include "nnloop.h"
#include "dsploop.h"

static pru_mem_t* shared;                // for NnInterpret, which is not handed it

void NnInit(void) {
}

// The model input: the last GESTURE_STEPS envelope vectors from the C66x. Until
// that window is full (the first 0.8 s) the input is all zeros.
void NnForward(const pru_mem_t* mem, nn_feat_t* feat) {
  shared = (pru_mem_t*) mem;
  if (!DspWindow(feat->x, N_FEAT))
    for (int i = 0; i < N_FEAT; i++)
      feat->x[i] = 0.0f;
}

// The decision: the gesture with the largest score. It is written next to the
// scores in cpu_state, so the PRU has it on its next tick.
void NnInterpret(const nn_out_t* out) {
  uint32_t best = 0;
  for (uint32_t k = 1; k < N_OUT; k++)
    if (out->y[k] > out->y[best])
      best = k;
  if (shared != NULL)
    shared->s->cpu_state.nn.gesture = best;
}

void NnCleanup(void) {
}
