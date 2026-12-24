/* test-ads131m08 log schema -- the 8 ADS131M08 channels (read by the R5F over
 * McSPI7), plus the R5F loop counter, the ADC response word, and the McSPI7
 * HL_REV reach self-check. See apps/template/format.c for the schema notes.
=============================================================================*/

#include "format.h"
#include "config.h"
#include <stddef.h>
#include <stdio.h>

const ow_field_t ow_schema[] = {
  { "frame",  OW_U32, offsetof(state_t, frame)              },
  { "r5fvar", OW_U32, offsetof(state_t, r5f_state.r5fvar)   },
  { "adc0",   OW_I32, offsetof(state_t, r5f_state.adc[0])   },
  { "adc1",   OW_I32, offsetof(state_t, r5f_state.adc[1])   },
  { "adc2",   OW_I32, offsetof(state_t, r5f_state.adc[2])   },
  { "adc3",   OW_I32, offsetof(state_t, r5f_state.adc[3])   },
  { "adc4",   OW_I32, offsetof(state_t, r5f_state.adc[4])   },
  { "adc5",   OW_I32, offsetof(state_t, r5f_state.adc[5])   },
  { "adc6",   OW_I32, offsetof(state_t, r5f_state.adc[6])   },
  { "adc7",   OW_I32, offsetof(state_t, r5f_state.adc[7])   },
  { "resp",   OW_U32, offsetof(state_t, r5f_state.response) },
  { "hlrev",  OW_U32, offsetof(state_t, r5f_state.hlrev)    },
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
const cfg_param_t ow_config[] = {
  { "loop_rate_hz",              CFG_U32,   offsetof(param_mem_t, fs_hz),        1, 1000, 10, 20000 },
  { "r5f_every_n_ticks",         CFG_U32,   offsetof(param_mem_t, r5f_decimate), 1, 10, 1, 10000 },
};
const size_t ow_config_count = sizeof ow_config / sizeof ow_config[0];
