/* test-fault log schema -- the three core counters. See apps/template/format.c for the schema notes.
=============================================================================*/

#include "format.h"
#include <stddef.h>
#include <stdio.h>

const ow_field_t ow_schema[] = {
  { "frame",   OW_U32, offsetof(state_t, frame)            },
  { "pru0var", OW_U32, offsetof(state_t, pru0var)          },
  { "pru1var", OW_U32, offsetof(state_t, pru1var)          },
  { "r5fvar",  OW_U32, offsetof(state_t, r5f_state.r5fvar) },
};
const size_t ow_schema_count = sizeof ow_schema / sizeof ow_schema[0];

void FormatSprintParams(const param_mem_t* param, char* buff) {
  sprintf(buff, "\n#Parameters:\n"
          "#\tFs = %i (Hz)\n"
          "#\tR5F decimate = %i (hooks every Nth PRU frame)\n"
          "#\tFault mode = %i at frame %i\n#",
          param->fs_hz, param->r5f_decimate, param->fault_mode, param->fault_frame);
}
