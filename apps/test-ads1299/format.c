/* test-ads1299 log schema -- the 8 ADS1299 channels (read by the R5F over
 * McSPI7), plus the counters that show the link is healthy: the R5F loop
 * counter, samples read, samples with a bad status header, the status word,
 * the ID register and the McSPI7 reach self-check. See apps/template/format.c
 * for the schema notes.
=============================================================================*/

#include "format.h"
#include "config.h"
#include <stddef.h>
#include <stdio.h>

const ow_field_t ow_schema[] = {
  { "frame",   OW_U32, offsetof(state_t, frame)              },
  { "r5fvar",  OW_U32, offsetof(state_t, r5f_state.r5fvar)   },
  { "nsample", OW_U32, offsetof(state_t, r5f_state.nsample)  },
  { "adc1",    OW_I32, offsetof(state_t, r5f_state.adc[0])   },
  { "adc2",    OW_I32, offsetof(state_t, r5f_state.adc[1])   },
  { "adc3",    OW_I32, offsetof(state_t, r5f_state.adc[2])   },
  { "adc4",    OW_I32, offsetof(state_t, r5f_state.adc[3])   },
  { "adc5",    OW_I32, offsetof(state_t, r5f_state.adc[4])   },
  { "adc6",    OW_I32, offsetof(state_t, r5f_state.adc[5])   },
  { "adc7",    OW_I32, offsetof(state_t, r5f_state.adc[6])   },
  { "adc8",    OW_I32, offsetof(state_t, r5f_state.adc[7])   },
  { "status",  OW_U32, offsetof(state_t, r5f_state.status)   },
  { "nbad",    OW_U32, offsetof(state_t, r5f_state.nbad)     },
  { "id",      OW_U32, offsetof(state_t, r5f_state.id)       },
  { "hlrev",   OW_U32, offsetof(state_t, r5f_state.hlrev)    },
};
const size_t ow_schema_count = sizeof ow_schema / sizeof ow_schema[0];

// ---------------------------------------------------------------------------
//  Parameters -- the app's settings, by name (library/a72/include/config.h).
//
//  One row per parameter: { name, type, offsetof(param_mem_t, field), count,
//  default, min, max }. A config file (-c <name> -> config/<name>.json) may set
//  any of them; the values in use are printed at start-up and written into every
//  log header. Names say what the number is and its unit.
// ---------------------------------------------------------------------------
//
//  The adc_* values are the codes in library/common/include/ads1299.h, applied to
//  all eight channels. Defaults: rate code 5 = 500 SPS, gain code 6 = gain 24,
//  input mux code 5 = the internal test signal (a square wave of about 1.9 mV at
//  about 1 Hz), so the board can be checked with no electrodes. For electrodes use
//  input mux code 0; for a noise check with the inputs shorted, 1.
const cfg_param_t ow_config[] = {
  { "loop_rate_hz",              CFG_U32,   offsetof(param_mem_t, fs_hz),        1, 1000, 10, 20000 },
  { "r5f_every_n_ticks",         CFG_U32,   offsetof(param_mem_t, r5f_decimate), 1, 1, 1, 10000 },
  { "adc_rate_code",             CFG_U32,   offsetof(param_mem_t, adc_rate),     1, 5, 0, 6 },
  { "adc_gain_code",             CFG_U32,   offsetof(param_mem_t, adc_gain),     1, 6, 0, 6 },
  { "adc_input_mux_code",        CFG_U32,   offsetof(param_mem_t, adc_mux),      1, 5, 0, 5 },
  { "adc_single_ended_srb1",     CFG_U32,   offsetof(param_mem_t, adc_srb1),     1, 0, 0, 1 },
};
const size_t ow_config_count = sizeof ow_config / sizeof ow_config[0];
