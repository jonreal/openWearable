/* test-fault R5F hooks: counts, and raises the injected fault when asked to. */
#include "r5floop.h"
#include "error.h"
#include "r5f_rproc.h"

void R5f0Init(pru_mem_t* mem) {}

void R5f0UpdateState(const r5f_view_t* view, r5f_io_t* io) {
  io->s->r5fvar++;
  if (view->p->fault_mode == FAULT_RAISE_R5F && view->c->frame >= view->p->fault_frame)
    ErrorRaise(ERR_APP, 0xF004u);
  if (view->p->fault_mode == FAULT_STALL_R5F && view->c->frame >= view->p->fault_frame)
    for (;;)                                   // stuck, but still answering Linux's stop request
      if (R5fShutdownRequested()) R5fShutdownAckHalt();
}

void R5f0UpdateControl(const r5f_view_t* view, r5f_io_t* io) {}
void R5f0Cleanup(void) {}
