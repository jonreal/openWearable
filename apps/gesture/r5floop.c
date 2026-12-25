/* Copyright 2026 Jonathan Realmuto -- Apache-2.0
 *
 * gesture R5F hooks: the R5F is the EMG front end. Every tick it delivers one
 * sample of EMG_N_CH channels into r5f_state, which the PRU copies into that
 * tick's state.
 *
 * Here the samples come from a recording played back by the A72 (-r <file>,
 * library/common/include/replay.h): frame values 0..7 are the eight channels in
 * raw counts and value 8, if the recording has one, is its label. To run from
 * the ADS1299 instead, bring the chip up in R5f0Init and replace the ReplayPop
 * call with Ads1299Read, as in apps/test-ads1299; nothing downstream changes.
=============================================================================*/
#include "r5floop.h"
#include "replay.h"

static replay_mem_t* replay;

void R5f0Init(pru_mem_t* mem) {
  replay = (replay_mem_t*) ((uintptr_t) mem->s + REPLAY_RAM_OFFSET);
}

void R5f0UpdateState(const r5f_view_t* view, r5f_io_t* io) {
  int32_t frame[REPLAY_MAX_CH] = {0};
  int got = ReplayPop(replay, frame);

  io->s->r5fvar++;
  if (got == 1) {
    for (uint32_t c = 0; c < EMG_N_CH; c++)
      io->s->emg[c] = frame[c];
    io->s->label = (uint32_t) frame[EMG_N_CH];
    io->s->nsample++;
  }
  io->s->underruns = replay->underruns;
}

void R5f0UpdateControl(const r5f_view_t* view, r5f_io_t* io) {
}

void R5f0Cleanup(void) {
}
