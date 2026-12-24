/* test-dsp C66x hooks: a band-pass filter and a mean-absolute-value envelope.
 *
 * What the C66x core does with the blocks the A72 sends it while this app runs.
 * It differs from the default hooks on purpose, to show that the app's own image
 * is the one running: the envelope is the smoothed absolute value (MAV), not the
 * RMS. For a unit sine in the pass band that is 2/pi = 0.637, against 0.707.
 *
 * Rebuild the image on an x86-64 host with  make -C c66/ow APP=$PWD
 * (c66/ow/README.md), which writes c66_1.out and c66_2.out here. The app's
 * Makefile installs them and the A72 loads the one for the chosen core (-p 1 or
 * -p 2) when the app starts. Hooks: c66/ow/src/c66loop.h.
 */
#include <math.h>
#include "c66loop.h"

const char C66AppName[] = "test-dsp: band-pass + MAV";

/* Memory kept between blocks, so consecutive blocks form one stream. */
typedef struct {
  float z1[OW_C66_MAX_SECTIONS];          /* biquad state, transposed direct form II */
  float z2[OW_C66_MAX_SECTIONS];
  float mav;                              /* smoothed |y|                        */
} channel_t;

static c66_config_t cfg;
static channel_t    chan[OW_C66_MAX_CH];

void C66Init(void)
{
}

void C66Config(const c66_config_t* new_cfg)
{
  uint32_t c, s;
  cfg = *new_cfg;
  for (c = 0u; c < OW_C66_MAX_CH; ++c) {
    for (s = 0u; s < OW_C66_MAX_SECTIONS; ++s) {
      chan[c].z1[s] = 0.0f;
      chan[c].z2[s] = 0.0f;
    }
    chan[c].mav = 0.0f;
  }
}

void C66Process(const float* in, float* out, float* feature, uint32_t n_ch, uint32_t n_samp)
{
  uint32_t c, i, s;
  const uint32_t ns    = cfg.n_sections;
  const float    alpha = cfg.env_alpha;

  for (c = 0u; c < n_ch; ++c) {
    channel_t*   ch = &chan[c];
    const float* x  = &in[c * n_samp];
    float*       y  = &out[c * n_samp];
    float mav = ch->mav;

    for (i = 0u; i < n_samp; ++i) {
      float v = x[i];
      for (s = 0u; s < ns; ++s) {         /* y = b0 x + z1; z1 = b1 x - a1 y + z2; z2 = b2 x - a2 y */
        const float w = cfg.section[s].b0 * v + ch->z1[s];
        ch->z1[s] = cfg.section[s].b1 * v - cfg.section[s].a1 * w + ch->z2[s];
        ch->z2[s] = cfg.section[s].b2 * v - cfg.section[s].a2 * w;
        v = w;
      }
      y[i] = v;
      mav  = mav + alpha * (fabsf(v) - mav);
    }
    ch->mav    = mav;
    feature[c] = mav;                     /* MAV envelope at the end of the block */
  }
}
