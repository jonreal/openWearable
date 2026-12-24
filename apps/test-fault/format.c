/* test-fault log schema -- the three core counters. See apps/template/format.c for the schema notes.
=============================================================================*/

#include "format.h"
#include "config.h"
#include <stddef.h>
#include <stdio.h>

const ow_field_t ow_schema[] = {
  { "frame",   OW_U32, offsetof(state_t, frame)            },
  { "pru0var", OW_U32, offsetof(state_t, pru0var)          },
  { "pru1var", OW_U32, offsetof(state_t, pru1var)          },
  { "r5fvar",  OW_U32, offsetof(state_t, r5f_state.r5fvar) },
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
  { "fault_mode",                CFG_U32,   offsetof(param_mem_t, fault_mode),   1, 0, 0, 4 },
  { "fault_at_tick",             CFG_U32,   offsetof(param_mem_t, fault_frame),  1, 2000, 0, 4294967295 },
};
const size_t ow_config_count = sizeof ow_config / sizeof ow_config[0];
