/* The per-app hooks of the C66x firmware -- what this core does with the data.
 *
 * The framework (ow_c66.c) owns the mailbox, the request protocol and the
 * start/stop handling. An app supplies these three hooks and a name in its own
 * c66loop.c; src/c66loop.c holds the defaults (band-pass and RMS envelope).
 * Build an app's image with:  make -C c66/ow APP=/path/to/apps/<app>
 */
#ifndef OW_C66LOOP_H_
#define OW_C66LOOP_H_

#include <stdint.h>
#include "ow_c66.h"

/* A plain (non-volatile) copy of the A72's config, safe to use in inner loops. */
typedef struct {
  uint32_t n_sections;
  float    env_alpha;
  struct { float b0, b1, b2, a1, a2; } section[OW_C66_MAX_SECTIONS];
  float    user[OW_C66_N_USER];
} c66_config_t;

/* Shown by the A72 when it connects, so it is clear whose code the core runs. */
extern const char C66AppName[];

/* Once, when the firmware starts. */
void C66Init(void);

/* When the A72 sends a config (at app start, or when it changes): take the new
 * settings and clear any memory kept between blocks. */
void C66Config(const c66_config_t* cfg);

/* One block. in[ch * n_samp + i] is sample i of channel ch; write the processed
 * samples to out[] in the same layout and one summary value per channel to
 * feature[ch]. Blocks arrive in order with no samples missing between them. */
void C66Process(const float* in, float* out, float* feature, uint32_t n_ch, uint32_t n_samp);

#endif /* OW_C66LOOP_H_ */
