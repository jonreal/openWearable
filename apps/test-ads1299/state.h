#ifndef _STATE_
#define _STATE_

#include "fix16.h"

// packing can be issue -- use 32bit types

// --- NN inference IO --------------------------------------------------------
// Kept because the shared a72 core (nn.c) always links the Nn* app hooks and
// writes cpu_state.nn. NN stays dormant unless launched with -n <net> -i <io>.
#define N_FEAT 16
#define N_OUT  8

typedef struct {
  float x[N_FEAT];
} nn_feat_t;

typedef struct {
  volatile fix16_t  y[N_OUT];
  volatile uint32_t seq;
  volatile uint32_t stamp;
  volatile int32_t  status;
} nn_out_t;

// --- cpu_state struct
typedef struct {
  volatile uint32_t cpuvar;
  nn_out_t nn;
} cpu_state_t;

#define ADC_MAX_BOARDS 2        // boards that can be chained on the one bus

// --- r5f_state: the R5F's ADS1299 read. Written by the R5F each tick; PRU0
// snapshots it into the state ring, so it rides the log like any PRU field.
// The framework zeroes this whole struct at R5F startup.
typedef struct {
  volatile uint32_t r5fvar;       // R5F loop counter (resets per run)
  volatile int32_t  adc[ADC_MAX_BOARDS * 8]; // conversions (sign-extended 24-bit): board 1 = [0..7], board 2 = [8..15]
  volatile uint32_t status;       // status word of the last sample, board 1 (the one the host plugs into)
  volatile uint32_t status2;      // same, board 2 (0 with one board)
  volatile uint32_t nsample;      // samples read (a tick with no new sample repeats the last)
  volatile uint32_t nbad;         // samples in which a board's status word lacked the 1100 header
  volatile uint32_t id;           // ID register read at init (0x1E in the low 5 bits)
  volatile uint32_t hlrev;        // McSPI7 HL_REV reach self-check (set in Init)
} r5f_state_t;

// --- State
typedef struct {
  volatile uint32_t frame;        // monotonic loop counter (PRU0 writes it)
  volatile uint32_t pru0var;
  volatile uint32_t pru1var;
  cpu_state_t cpu_state;
  r5f_state_t r5f_state;
 } state_t;

// --- Parameters
typedef struct {
  volatile uint32_t debug_buff[10];
  uint32_t fs_hz;
  uint32_t fs_ticks;
  uint32_t r5f_decimate;   // R5F runs every Nth PRU frame (A72-set)
  uint32_t adc_rate;       // ads1299_rate_t: output data rate
  uint32_t adc_gain;       // ads1299_gain_t: PGA gain, all channels
  uint32_t adc_mux;        // ads1299_mux_t: channel input, all channels
  uint32_t adc_srb1;       // 1 = single-ended against SRB1
  uint32_t adc_boards;     // boards in the chain: 1 or 2
  // The settings as they are written in a config file. PruLoadParams (uiloop.c)
  // turns them into the register codes above, which are what the R5F reads.
  uint32_t set_rate_sps;   // 250, 500, 1000, 2000, 4000, 8000 or 16000
  uint32_t set_gain;       // 1, 2, 4, 6, 8, 12 or 24
  uint32_t set_test;       // 1 = internal test signal on every channel
  uint32_t set_shorted;    // 1 = inputs shorted (offset and noise check)
} param_mem_t;


// -- Shared Memory layout -- must match .cmd files
static const uintptr_t global_sharedram_base = 0x0b010000;
static const uintptr_t sharedram_base = 0x00010000;

static const uintptr_t state_ram_offset = 0x0;
static const uintptr_t param_ram_offset = 0xE000;
static const uintptr_t lut_ram_offset = 0xF000;

#endif
