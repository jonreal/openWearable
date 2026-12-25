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

#include "format.h"
#include "config.h"
#include <stddef.h>
#include <stdio.h>

// ---------------------------------------------------------------------------
//  Log schema: the fields of state_t that are logged and streamed.
//  { name, type, offsetof(state_t, field) }
// ---------------------------------------------------------------------------
const ow_field_t ow_schema[] = {
  { "frame",     OW_U32,   offsetof(state_t, frame)                    },
  { "nsample",   OW_U32,   offsetof(state_t, r5f_state.nsample)        },
  { "emg1",      OW_I32,   offsetof(state_t, r5f_state.emg[0])         },
  { "emg2",      OW_I32,   offsetof(state_t, r5f_state.emg[1])         },
  { "emg3",      OW_I32,   offsetof(state_t, r5f_state.emg[2])         },
  { "emg4",      OW_I32,   offsetof(state_t, r5f_state.emg[3])         },
  { "emg5",      OW_I32,   offsetof(state_t, r5f_state.emg[4])         },
  { "emg6",      OW_I32,   offsetof(state_t, r5f_state.emg[5])         },
  { "emg7",      OW_I32,   offsetof(state_t, r5f_state.emg[6])         },
  { "emg8",      OW_I32,   offsetof(state_t, r5f_state.emg[7])         },
  { "label",     OW_U32,   offsetof(state_t, r5f_state.label)          },
  { "env1",      OW_FIX16, offsetof(state_t, cpu_state.dsp.env[0])     },
  { "env2",      OW_FIX16, offsetof(state_t, cpu_state.dsp.env[1])     },
  { "env3",      OW_FIX16, offsetof(state_t, cpu_state.dsp.env[2])     },
  { "env4",      OW_FIX16, offsetof(state_t, cpu_state.dsp.env[3])     },
  { "env5",      OW_FIX16, offsetof(state_t, cpu_state.dsp.env[4])     },
  { "env6",      OW_FIX16, offsetof(state_t, cpu_state.dsp.env[5])     },
  { "env7",      OW_FIX16, offsetof(state_t, cpu_state.dsp.env[6])     },
  { "env8",      OW_FIX16, offsetof(state_t, cpu_state.dsp.env[7])     },
  { "dsp_stamp", OW_U32,   offsetof(state_t, cpu_state.dsp.stamp)      },
  { "dsp_drops", OW_U32,   offsetof(state_t, cpu_state.dsp.drops)      },
  { "dsp_status",OW_I32,   offsetof(state_t, cpu_state.dsp.status)     },
  { "score1",    OW_FIX16, offsetof(state_t, cpu_state.nn.y[0])        },
  { "score2",    OW_FIX16, offsetof(state_t, cpu_state.nn.y[1])        },
  { "score3",    OW_FIX16, offsetof(state_t, cpu_state.nn.y[2])        },
  { "score4",    OW_FIX16, offsetof(state_t, cpu_state.nn.y[3])        },
  { "score5",    OW_FIX16, offsetof(state_t, cpu_state.nn.y[4])        },
  { "score6",    OW_FIX16, offsetof(state_t, cpu_state.nn.y[5])        },
  { "gesture",   OW_U32,   offsetof(state_t, cpu_state.nn.gesture)     },
  { "nn_seq",    OW_U32,   offsetof(state_t, cpu_state.nn.seq)         },
  { "nn_stamp",  OW_U32,   offsetof(state_t, cpu_state.nn.stamp)       },
  { "nn_status", OW_I32,   offsetof(state_t, cpu_state.nn.status)      },
  { "underruns", OW_U32,   offsetof(state_t, r5f_state.underruns)      },
  { "armed",     OW_U32,   offsetof(state_t, armed)                    },
};
const size_t ow_schema_count = sizeof ow_schema / sizeof ow_schema[0];

// ---------------------------------------------------------------------------
//  Parameters -- the app's settings, by name (library/a72/include/config.h).
//  { name, type, offsetof(param_mem_t, field), count, default, min, max }
//
//  c66_block_samples is the hop between feature vectors: with 25 samples at 1 kHz
//  the model's 32-step window covers 0.8 s and a decision can follow every 25 ms.
//  emg_scale turns raw counts into the unit the filter and the model were set up
//  for; it belongs to the recording (or the ADC gain), like the model does.
// ---------------------------------------------------------------------------
const cfg_param_t ow_config[] = {
  { "loop_rate_hz",              CFG_U32,   offsetof(param_mem_t, fs_hz),        1, 1000, 10, 20000 },
  { "r5f_every_n_ticks",         CFG_U32,   offsetof(param_mem_t, r5f_decimate), 1, 1, 1, 10000 },
  { "c66_block_samples",         CFG_U32,   offsetof(param_mem_t, dsp_block),    1, 25, 1, 256 },
  { "emg_counts_to_units",       CFG_FIX16, offsetof(param_mem_t, emg_scale),    1, 0.03125, 0.0001, 100 },
};
const size_t ow_config_count = sizeof ow_config / sizeof ow_config[0];
