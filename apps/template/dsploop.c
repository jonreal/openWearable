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
// Template C66x filter hooks -- signal conditioning on a DSP core.
//
// The library (library/a72/src/dsp.c) owns the mailbox and the thread that
// follows the PRU state ring; this file owns only WHAT is filtered, the filter,
// and where the result goes. Every PRU sample reaches the C66x once and in
// order, so the filter runs as one continuous stream at the PRU rate.
// Enable at runtime with: -p 1 (or -p 2 for the second C66x core). Without -p
// none of this runs. Needs the c66/ow firmware on the DSP cores.
// ---------------------------------------------------------------------------

#include "dsp.h"
#include "dsploop.h"
#include "nn.h"
#include "fix16.h"
#include <math.h>
#include <pthread.h>

#define FS_HZ  1000.0f                   // PRU loop rate (PruLoadParams in uiloop.c)

// How many channels to send (state.h). Return 0 to leave the service unused.
uint32_t DspChannels(void) {
  return DSP_N_CH;
}

// PRU samples per block (parameter c66_block_samples). The C66x filters every
// sample either way; the block length is how often the result is refreshed: an
// envelope is at most about one block plus a tick old (test/latency.py measures
// it). Small blocks suit control, larger ones block-based processing.
uint32_t DspBlock(const pru_mem_t* mem) {
  return mem->p->dsp_block;
}

// The filter, applied to every channel: a cascade of biquads, then an envelope.
// Here: Butterworth band-pass 20-450 Hz (two biquads) for fs = 1 kHz, from
//   scipy.signal.butter(2, [20, 450], "bandpass", fs=1000, output="sos")
// and a 50 ms envelope. Each section is { b0, b1, b2, a1, a2 } with a0 = 1.
void DspConfig(dsp_config_t* cfg) {
  cfg->n_sections = 2;
  cfg->section[0] = (dsp_biquad_t){ 0.7320224765566226f, 1.4640449531132451f, 0.7320224765566226f,
                                    1.559708144216098f,  0.6416146817745441f };
  cfg->section[1] = (dsp_biquad_t){ 1.0f, -2.0f, 1.0f, -1.8224796026964678f, 0.8372542587637753f };
  cfg->env_alpha  = 1.0f - expf(-1.0f / (FS_HZ * 0.050f));
}

// Channel `ch` of one completed PRU sample. Stand-in for real sensor channels:
// a sine per channel (5, 50, 200 and 480 Hz) built from that sample's frame
// counter, plus a DC offset. Replace the body with e.g.
//   return fix16_to_float(s-><channel ch>);
// Expected envelopes with the filter above: about 0.04, 0.71, 0.71, 0.11.
float DspSample(const state_t* s, uint32_t ch) {
  static const float tone_hz[DSP_N_CH] = { 5, 50, 200, 480 };
  float t = (float)(s->frame % (uint32_t)FS_HZ) / FS_HZ;
  return sinf(6.2831853f * tone_hz[ch] * t) + 0.5f * (float)ch;
}

// A short history of envelope vectors for the C7x model (see dsploop.h). Written
// by the filter thread, read by the inference thread.
static float           hist[DSP_HISTORY][DSP_N_CH];
static uint32_t        hist_count = 0;       // vectors stored so far
static pthread_mutex_t hist_lock = PTHREAD_MUTEX_INITIALIZER;

int DspWindow(float* x, uint32_t n) {
  int full = 0;
  pthread_mutex_lock(&hist_lock);
  if (hist_count >= DSP_HISTORY && n >= DSP_HISTORY * DSP_N_CH) {
    for (uint32_t k = 0; k < DSP_HISTORY; k++) {             // oldest first
      const float* v = hist[(hist_count + k) % DSP_HISTORY];
      for (uint32_t c = 0; c < DSP_N_CH; c++)
        x[k * DSP_N_CH + c] = v[c];
    }
    full = 1;
  }
  pthread_mutex_unlock(&hist_lock);
  return full;
}

// Store the result. Here: into the history above, and a seqlock write into
// cpu_state.dsp, which PRU0 snapshots into the state ring every tick, so the
// envelopes ride the log and are readable by the PRU like the NN result.
void DspPublish(pru_mem_t* mem, const dsp_result_t* r) {
  if (r->status == 0) {
    pthread_mutex_lock(&hist_lock);
    for (uint32_t c = 0; c < DSP_N_CH; c++)
      hist[hist_count % DSP_HISTORY][c] = r->env[c];
    hist_count++;
    pthread_mutex_unlock(&hist_lock);
    NnKick();                            // new features: infer now, not at the next period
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
