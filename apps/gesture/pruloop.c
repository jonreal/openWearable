/* Copyright 2026 Jonathan Realmuto -- Apache-2.0
 *
 * gesture PRU hooks. The PRUs keep the time base and carry the data: each tick's
 * state holds the EMG sample from the R5F and the newest envelopes and decision
 * from the A72 (the PRU main loop copies r5f_state and cpu_state in). An app
 * that acts on the decision does it in Pru1UpdateControl, from
 * io->s->cpu_state.nn.gesture.
=============================================================================*/
#include "pruloop.h"

// ---------------------------------------------------------------------------
// PRU0
// ---------------------------------------------------------------------------
void Pru0Init(pru_mem_t* mem) {
}

void Pru0UpdateState(const pru_view_t* view, pru_io_t* io) {
  static uint32_t ticks = 0;
  io->s->pru0var = ++ticks;
  io->s->armed   = (*io->cmd & ARM_ARMED) ? 1u : 0u;   // echo for the console
}

void Pru0UpdateControl(const pru_view_t* view, pru_io_t* io) {
}

void Pru0Cleanup(void) {
}

// ---------------------------------------------------------------------------
// PRU1
// ---------------------------------------------------------------------------
void Pru1Init(pru_mem_t* mem) {
}

void Pru1UpdateState(const pru_view_t* view, pru_io_t* io) {
  static uint32_t ticks = 0;
  io->s->pru1var = ++ticks;
}

void Pru1UpdateControl(const pru_view_t* view, pru_io_t* io) {
}

void Pru1Cleanup(void) {
}
