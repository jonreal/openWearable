/* test-dsp filter hooks -- what the C66x filters and where the result goes.
 *
 * The library (library/a72/src/dsp.c) owns the mailbox and the thread that
 * follows the PRU state ring; this file owns only the signal, the filter and the
 * result. Enable at run time with: -p 1 (or -p 2 for the second C66x core).
 *
 * The signal is a stand-in for real sensor channels: eight sines, one per
 * channel, generated from each PRU sample's frame counter, each with a DC offset.
 * Replace the body of DspSample() with e.g. (float)s->r5f_state.adc[ch].
 * This app brings its own C66x code (c66loop.c: band-pass, then a mean-absolute-
 * value envelope), so the expected envelopes are about
 *   5 Hz 0.03, 20 Hz 0.43, 50..300 Hz 0.64, 450 Hz 0.45, 480 Hz 0.10
 * (the mean absolute value of a unit sine is 2/pi = 0.637).
=============================================================================*/
#include "dsp.h"
#include "fix16.h"
#include <math.h>

#define FS_HZ  1000.0f                   // PRU loop rate (PruLoadParams)

static const float tone_hz[DSP_N_CH] = { 5, 20, 50, 100, 200, 300, 450, 480 };

uint32_t DspChannels(void) {
  return DSP_N_CH;
}

// EMG-style front end: Butterworth band-pass 20-450 Hz (order 2: two biquads)
// for fs = 1 kHz, then a 50 ms envelope. Coefficients from
//   scipy.signal.butter(2, [20, 450], "bandpass", fs=1000, output="sos")
void DspConfig(dsp_config_t* cfg) {
  cfg->n_sections = 2;
  cfg->section[0] = (dsp_biquad_t){ 0.7320224765566226f, 1.4640449531132451f, 0.7320224765566226f,
                                    1.559708144216098f,  0.6416146817745441f };
  cfg->section[1] = (dsp_biquad_t){ 1.0f, -2.0f, 1.0f, -1.8224796026964678f, 0.8372542587637753f };
  cfg->env_alpha  = 1.0f - expf(-1.0f / (FS_HZ * 0.050f));
}

float DspSample(const state_t* s, uint32_t ch) {
  // phase from the frame counter, wrapped every second so the float stays exact
  float t = (float)(s->frame % (uint32_t)FS_HZ) / FS_HZ;
  return sinf(6.2831853f * tone_hz[ch] * t) + 0.5f * (float)ch;
}

// Seqlock write into cpu_state.dsp, which PRU0 snapshots into the log every tick.
void DspPublish(pru_mem_t* mem, const dsp_result_t* r) {
  dsp_out_t* d = &mem->s->cpu_state.dsp;
  d->seq++;                              // odd: write in progress
  __sync_synchronize();
  for (uint32_t c = 0; c < r->n_ch && c < DSP_N_CH; c++)
    d->env[c] = fix16_from_float(r->env[c]);
  d->stamp  = r->stamp;
  d->blocks = r->blocks;
  d->drops  = r->drops;
  d->status = r->status;
  __sync_synchronize();
  d->seq++;                              // even: result stable
}
