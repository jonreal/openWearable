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
// gesture C66x hooks (A72 side): the feature extraction.
//
// Every EMG sample goes to a C66x core, which band-pass filters each channel and
// keeps its RMS envelope (the default C66x image, c66/ow). Once per block the
// eight envelopes come back; that vector is one time step of the model's input.
// Needs -p 1 (or 2).
// ---------------------------------------------------------------------------

#include "dsp.h"
#include "dsploop.h"
#include "nn.h"
#include "fix16.h"
#include <math.h>
#include <pthread.h>

static float emg_scale = 1.0f;           // counts -> working unit (parameter emg_counts_to_units)

uint32_t DspChannels(void) {
  return DSP_N_CH;
}

// EMG samples per block: the hop between feature vectors (parameter c66_block_samples).
uint32_t DspBlock(const pru_mem_t* mem) {
  emg_scale = fix16_to_float(mem->p->emg_scale);
  return mem->p->dsp_block;
}

// Band-pass 20-450 Hz (Butterworth, two biquads, for a 1 kHz sample rate), from
//   scipy.signal.butter(2, [20, 450], "bandpass", fs=1000, output="sos")
// then an RMS envelope with a 100 ms time constant.
void DspConfig(dsp_config_t* cfg) {
  cfg->n_sections = 2;
  cfg->section[0] = (dsp_biquad_t){ 0.7320224765566226f, 1.4640449531132451f, 0.7320224765566226f,
                                    1.559708144216098f,  0.6416146817745441f };
  cfg->section[1] = (dsp_biquad_t){ 1.0f, -2.0f, 1.0f, -1.8224796026964678f, 0.8372542587637753f };
  cfg->env_alpha  = 1.0f - expf(-1.0f / (1000.0f * 0.100f));
}

// Channel `ch` of one EMG sample, in the working unit.
float DspSample(const state_t* s, uint32_t ch) {
  return (float) s->r5f_state.emg[ch] * emg_scale;
}

// The window of the last GESTURE_STEPS envelope vectors, for the model.
static float           hist[GESTURE_STEPS][DSP_N_CH];
static uint32_t        hist_count = 0;
static pthread_mutex_t hist_lock = PTHREAD_MUTEX_INITIALIZER;

int DspWindow(float* x, uint32_t n) {
  int full = 0;
  pthread_mutex_lock(&hist_lock);
  if (hist_count >= GESTURE_STEPS && n >= GESTURE_STEPS * DSP_N_CH) {
    for (uint32_t k = 0; k < GESTURE_STEPS; k++) {           // oldest first
      const float* v = hist[(hist_count + k) % GESTURE_STEPS];
      for (uint32_t c = 0; c < DSP_N_CH; c++)
        x[k * DSP_N_CH + c] = v[c];
    }
    full = 1;
  }
  pthread_mutex_unlock(&hist_lock);
  return full;
}

// A block came back: keep the vector for the model, ask for a decision at once,
// and publish the envelopes into cpu_state (logged, streamed, readable by the PRU).
void DspPublish(pru_mem_t* mem, const dsp_result_t* r) {
  if (r->status == 0) {
    pthread_mutex_lock(&hist_lock);
    for (uint32_t c = 0; c < DSP_N_CH; c++)
      hist[hist_count % GESTURE_STEPS][c] = r->env[c];
    hist_count++;
    pthread_mutex_unlock(&hist_lock);
    NnKick();
  }

  dsp_out_t* d = &mem->s->cpu_state.dsp;
  d->seq++;                              // odd: write in progress
  __sync_synchronize();
  for (uint32_t c = 0; c < r->n_ch && c < DSP_N_CH; c++)
    d->env[c] = fix16_from_float(r->env[c]);
  d->stamp  = r->stamp;
  d->drops  = r->drops;
  d->status = r->status;
  __sync_synchronize();
  d->seq++;                              // even: result stable
}
