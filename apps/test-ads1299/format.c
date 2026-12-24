/* test-ads1299 log schema -- the 8 ADS1299 channels (read by the R5F over
 * McSPI7), plus the counters that show the link is healthy: the R5F loop
 * counter, samples read, samples with a bad status header, the status word,
 * the ID register and the McSPI7 reach self-check. See apps/template/format.c
 * for the schema notes.
=============================================================================*/

#include "format.h"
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

void FormatSprintParams(const param_mem_t* param, char* buff) {
  sprintf(buff, "\n#Parameters:\n"
          "#\tFs = %i (Hz)\n"
          "#\tR5F decimate = %i (R5F runs every Nth PRU frame)\n"
          "#\tADC rate code = %i, gain code = %i, mux code = %i, srb1 = %i (see ads1299.h)\n#",
          param->fs_hz, param->r5f_decimate,
          param->adc_rate, param->adc_gain, param->adc_mux, param->adc_srb1);
}
