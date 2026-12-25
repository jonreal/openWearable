/* Copyright 2017-2019 Jonathan Realmuto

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

#include "pruloop.h"

// ---------------------------------------------------------------------------
// PRU0
//
// Skeleton: just spins a counter each tick. Add real-time I/O in the hooks.
// ---------------------------------------------------------------------------
void Pru0Init(pru_mem_t* mem) {
}

void Pru0UpdateState(const pru_view_t* view, pru_io_t* io) {
  // io->s is this tick's slot in the state ring, so a running count is kept here
  // and written into the slot (io->s->pru0var++ would count visits to one slot).
  static uint32_t ticks = 0;
  io->s->pru0var = ++ticks;

  // Echo what the host commanded into the state, so it rides the telemetry and the
  // log: the command channel sends no acknowledgement, the operator sees the echo.
  io->s->setpoint = view->p->setpoint;
  io->s->armed    = (*io->cmd & ARM_ARMED) ? 1u : 0u;
}

void Pru0UpdateControl(const pru_view_t* view, pru_io_t* io) {
}

void Pru0Cleanup(void) {
}

// ---------------------------------------------------------------------------
// PRU1
//
// Skeleton: just spins a counter each tick. Add real-time I/O in the hooks.
// ---------------------------------------------------------------------------
void Pru1Init(pru_mem_t* mem) {
}

void Pru1UpdateState(const pru_view_t* view, pru_io_t* io) {
  // io->s is this tick's slot in the state ring, so a running count is kept here
  // and written into the slot (io->s->pru1var++ would count visits to one slot).
  static uint32_t ticks = 0;
  io->s->pru1var = ++ticks;
}

void Pru1UpdateControl(const pru_view_t* view, pru_io_t* io) {
}

void Pru1Cleanup(void) {
}
