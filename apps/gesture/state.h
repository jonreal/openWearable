#ifndef _STATE_
#define _STATE_

#include "fix16.h"

// gesture: shared-memory layout. Every core includes this file.
// packing can be an issue -- use 32-bit types

#define EMG_N_CH   8          // EMG channels (one ADS1299, or one replayed recording)

// --- Model I/O (C7x) ----------------------------------------------------------
// The model sees the last GESTURE_STEPS feature vectors, one per C66x block, each
// with one envelope per EMG channel, oldest first: [1, 1, GESTURE_STEPS, EMG_N_CH].
// Its output is one score per gesture. These sizes must match the compiled net.
#define GESTURE_STEPS 32
#define N_FEAT (GESTURE_STEPS * EMG_N_CH)   // model input width  (256)
#define N_OUT  6                            // model output width: the gestures, in order
// Gesture k (0..5) of the dataset: rest, fist, wrist flexion, wrist extension,
// radial deviation, ulnar deviation. The dataset's own labels are k + 1.

// A72-private model input (never in shared RAM).
typedef struct {
  float x[N_FEAT];
} nn_feat_t;

// Model output. Written by the A72 inference thread; PRU0 snapshots cpu_state
// into the state ring every tick. Seqlock: `seq` is odd while being written.
typedef struct {
  volatile fix16_t  y[N_OUT];   // score per gesture (Q16.16)
  volatile uint32_t seq;        // seqlock counter (even = stable)
  volatile uint32_t stamp;      // state.frame when the input window was taken
  volatile int32_t  status;     // 0 = ok, <0 = no answer from the C7x
  volatile uint32_t gesture;    // index of the largest score: the decision (0..N_OUT-1)
} nn_out_t;

// --- C66x result: one envelope per EMG channel, refreshed once per block ----------
#define DSP_N_CH EMG_N_CH
typedef struct {
  volatile fix16_t  env[DSP_N_CH];  // band-passed RMS envelope per channel (Q16.16)
  volatile uint32_t seq;            // seqlock counter (even = stable)
  volatile uint32_t stamp;          // state.frame of the last sample in the block
  volatile uint32_t drops;          // PRU samples the A72 missed (should stay 0)
  volatile int32_t  status;         // 0 = ok, >0 = C66x error, <0 = no answer
} dsp_out_t;

// --- cpu_state: what the A72 writes
typedef struct {
  volatile uint32_t cpuvar;
  nn_out_t nn;
  dsp_out_t dsp;
} cpu_state_t;

// --- r5f_state: the R5F's output. It is the ADC front end: one EMG sample per
// tick, from the ADS1299 or, with -r, from a replayed recording.
typedef struct {
  volatile int32_t  emg[EMG_N_CH];  // raw counts
  volatile uint32_t label;          // replay only: the recording's label for this sample (0 = none)
  volatile uint32_t nsample;        // samples delivered so far
  volatile uint32_t underruns;      // replay only: ticks with no sample ready (should stay 0)
  volatile uint32_t r5fvar;
} r5f_state_t;

// --- State: one per PRU tick, logged and streamed
typedef struct {
  volatile uint32_t frame;        // monotonic loop counter
  volatile uint32_t pru0var;
  volatile uint32_t pru1var;
  volatile uint32_t armed;        // 1 while the host has armed the command channel
  cpu_state_t cpu_state;
  r5f_state_t r5f_state;
 } state_t;

// --- Parameters
typedef struct {
  volatile uint32_t debug_buff[10];
  uint32_t fs_hz;
  uint32_t fs_ticks;
  uint32_t r5f_decimate;   // R5F runs its hooks every Nth PRU frame: 1 = one EMG sample per tick
  uint32_t dsp_block;      // EMG samples per C66x block = the hop between feature vectors
  fix16_t  emg_scale;      // counts -> the unit the filter and model work in (multiplier)
} param_mem_t;


// -- Shared Memory layout -- must match .cmd files
static const uintptr_t global_sharedram_base = 0x0b010000;
static const uintptr_t sharedram_base = 0x00010000;

static const uintptr_t state_ram_offset = 0x0;
static const uintptr_t param_ram_offset = 0xE000;
static const uintptr_t lut_ram_offset = 0xF000;

#endif
