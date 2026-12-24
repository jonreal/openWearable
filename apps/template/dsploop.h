// Template: what dsploop.c offers the rest of the app.
#ifndef _DSPLOOP_H_
#define _DSPLOOP_H_

#include <stdint.h>

// The last DSP_HISTORY envelope vectors the C66x returned, oldest first, as one
// flat window of DSP_HISTORY * DSP_N_CH floats: the C7x model's input when both
// run (nnloop.c). Returns 1 once the window is full, 0 before that or when the
// filter is not running; x is left untouched on 0.
#define DSP_HISTORY 4
int DspWindow(float* x, uint32_t n);

#endif
