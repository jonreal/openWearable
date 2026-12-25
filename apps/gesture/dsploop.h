// gesture: what dsploop.c offers the rest of the app.
#ifndef _DSPLOOP_H_
#define _DSPLOOP_H_

#include <stdint.h>

// The last GESTURE_STEPS envelope vectors the C66x returned, oldest first, as one
// flat window of N_FEAT floats: the model's input. Returns 1 once the window is
// full, 0 before that or when the filter is not running; x is untouched on 0.
int DspWindow(float* x, uint32_t n);

#endif
