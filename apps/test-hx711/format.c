/* test-hx711 log schema -- raw HX711 counts + conversion counter. See apps/template/format.c for the schema notes.
=============================================================================*/

#include "format.h"
#include <stddef.h>
#include <stdio.h>

const ow_field_t ow_schema[] = {
  { "frame",  OW_U32,   offsetof(state_t, frame)             },
  { "hx_raw",   OW_I32, offsetof(state_t, hx_raw)   },
  { "hx_count", OW_U32, offsetof(state_t, hx_count) },
  { "r5fvar", OW_U32,   offsetof(state_t, r5f_state.r5fvar)  },
};
const size_t ow_schema_count = sizeof ow_schema / sizeof ow_schema[0];

void FormatSprintParams(const param_mem_t* param, char* buff) {
  sprintf(buff, "\n#Parameters:\n"
          "#\tFs = %i (Hz)\n"
          "#\tR5F decimate = %i (hooks every Nth PRU frame)\n#",
          param->fs_hz, param->r5f_decimate);
}
