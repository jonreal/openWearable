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
  { "adc9",    OW_I32, offsetof(state_t, r5f_state.adc[8])   },
  { "adc10",   OW_I32, offsetof(state_t, r5f_state.adc[9])   },
  { "adc11",   OW_I32, offsetof(state_t, r5f_state.adc[10])  },
  { "adc12",   OW_I32, offsetof(state_t, r5f_state.adc[11])  },
  { "adc13",   OW_I32, offsetof(state_t, r5f_state.adc[12])  },
  { "adc14",   OW_I32, offsetof(state_t, r5f_state.adc[13])  },
  { "adc15",   OW_I32, offsetof(state_t, r5f_state.adc[14])  },
  { "adc16",   OW_I32, offsetof(state_t, r5f_state.adc[15])  },
  { "status",  OW_U32, offsetof(state_t, r5f_state.status)   },
  { "status2", OW_U32, offsetof(state_t, r5f_state.status2)  },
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
//  The ADC settings apply to every channel of every board and are written as what they
//  mean, not as register codes (PruLoadParams in uiloop.c converts and checks
//  them). The defaults select the internal test signal, a square wave of about
//  1.9 mV at about 1 Hz, so the board can be checked with no electrodes.
//  With both adc_input_* settings at 0 the channels read the electrodes.
const cfg_param_t ow_config[] = {
  { "loop_rate_hz",              CFG_U32,   offsetof(param_mem_t, fs_hz),        1, 1000, 10, 20000 },
  { "r5f_every_n_ticks",         CFG_U32,   offsetof(param_mem_t, r5f_decimate), 1, 1, 1, 10000 },
  { "adc_sample_rate_sps",       CFG_U32,   offsetof(param_mem_t, set_rate_sps), 1, 500, 250, 16000 },
  { "adc_gain",                  CFG_U32,   offsetof(param_mem_t, set_gain),     1, 24, 1, 24 },
  { "adc_input_test_signal",     CFG_U32,   offsetof(param_mem_t, set_test),     1, 1, 0, 1 },
  { "adc_input_shorted",         CFG_U32,   offsetof(param_mem_t, set_shorted),  1, 0, 0, 1 },
  { "adc_single_ended_srb1",     CFG_U32,   offsetof(param_mem_t, adc_srb1),     1, 0, 0, 1 },
  { "adc_chained_boards",       CFG_U32,   offsetof(param_mem_t, adc_boards),   1, 1, 1, 2 },
};
const size_t ow_config_count = sizeof ow_config / sizeof ow_config[0];
