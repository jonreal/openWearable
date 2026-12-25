/* test-fault -- deliberately breaks the run, to prove the fail-stop path.
 *
 * The A72 selects one fault (param fault_mode, from the OW_FAULT environment
 * variable) and the frame at which it happens. Each case must end the same way:
 * both PRU loops leave through their cleanup, the R5F stops its hooks, and the
 * A72 prints one [FAULT] line and exits with status 2. See README.md.
=============================================================================*/
#include "pruloop.h"
#include "error.h"

volatile register uint32_t __R30;
volatile register uint32_t __R31;

// A wedged driver: never returns. The flag is volatile so the optimiser cannot
// decide the loop does nothing and drop the call.
static volatile uint32_t wedged = 1;
static void stall(void) {
  while (wedged) { }
}

// --- PRU0 -------------------------------------------------------------------
void Pru0Init(pru_mem_t* mem) {}

void Pru0UpdateState(const pru_view_t* view, pru_io_t* io) {
  // io->s is this tick's slot in the state ring, so a running count is kept here
  // and written into the slot (io->s->pru0var++ would count visits to one slot).
  static uint32_t ticks = 0;
  io->s->pru0var = ++ticks;
  if (view->p->fault_mode == FAULT_STALL_PRU0 && view->c->frame == view->p->fault_frame)
    stall();
}

void Pru0UpdateControl(const pru_view_t* view, pru_io_t* io) {}
void Pru0Cleanup(void) {}

// --- PRU1 -------------------------------------------------------------------
void Pru1Init(pru_mem_t* mem) {}

void Pru1UpdateState(const pru_view_t* view, pru_io_t* io) {
  // io->s is this tick's slot in the state ring, so a running count is kept here
  // and written into the slot (io->s->pru1var++ would count visits to one slot).
  static uint32_t ticks = 0;
  io->s->pru1var = ++ticks;
  if (view->c->frame != view->p->fault_frame)
    return;
  if (view->p->fault_mode == FAULT_RAISE_PRU1)
    ErrorRaise(ERR_APP, 0xF001u);
  if (view->p->fault_mode == FAULT_STALL_PRU1)
    stall();
}

void Pru1UpdateControl(const pru_view_t* view, pru_io_t* io) {}
void Pru1Cleanup(void) {}
