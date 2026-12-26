/* Copyright 2017 Jonathan Realmuto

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

#include <stdlib.h>
#include <stdint.h>
#include <pru_cfg.h>
#include <pru_ctrl.h>
#include <pru_iep.h>
#include <pru_intc.h>
#include "rsc_table_pru1.h"
#include "mem_types.h"
#include "hw_types.h"
#include "pruloop.h"
#include "edgecap.h"
#include "error.h"

// Globals (pru_io) -----------------------------------------------------------
volatile register uint32_t __R30;
volatile register uint32_t __R31;
volatile uint32_t* debug_buff;

// Deadline for the PRU<->PRU seq barrier (see pru0_main.c).
static const uint32_t PEER_WAIT_BUDGET = 2000000u;

// Prototypes ----------------------------------------------------------------
void initialize(pru_mem_t* mem);
void cleanup(void);
void memInit(pru_mem_t* mem);
void updateCounters(pru_count_t* c);
void debugPinHigh(void);
void debugPinLow(void);

#if AM335x
  volatile far pruIntc CT_INTC
    __attribute__((cregister("PRU_INTC", far), peripheral));
  volatile pruCfg CT_CFG
    __attribute__((cregister("PRU_CFG", near), peripheral));
  volatile far pruIep CT_IEP
    __attribute__((cregister("PRU_IEP", near), peripheral));
  volatile __far ctrl CT_PRU0_CTRL
    __attribute__((cregister("PRU0_CTRL", near), peripheral));
#else
  volatile far intc CT_INTC
    __attribute__((cregister("PRU_INTC", far), peripheral));
  volatile cfg CT_CFG
    __attribute__((cregister("PRU_CFG", near), peripheral));
  volatile far iep CT_IEP0
    __attribute__((cregister("PRU_IEP0", near), peripheral));
#endif

// Main ----------------------------------------------------------------------
int main(void) {
  pru_count_t counter = {0, 0};
  pru_mem_t mem = {NULL, NULL, NULL};

  initialize(&mem);

  // fault reporting: bind THIS core's id + the shared fault record + tick counter
  // so ErrorRaise() can fail-stop from deep in the drivers.
  ErrorInit(ERR_CORE_PRU1, &mem.s->fault, &counter.frame);

  // Hook handles: a const view (read-only) + a mutable io surface. The stable
  // pointers are set once here; io.s is repointed to the current slot each tick.
  pru_view_t view = { &counter, mem.p, mem.l };
  pru_io_t   io   = { NULL, &mem.s->arm, &mem.s->pru1 };

  // publish readiness, wait for the A72's enable (arm RUN)
  mem.s->pru1_seq = 0;
  mem.s->pru1 = PRU_READY;
  while (!(mem.s->arm & ARM_RUN));
  debugPinLow();

  uint32_t n = 0;

  // Control Loop
  while ((mem.s->arm & ARM_RUN) && !mem.s->fault.raised) {

    // Wait for PRU0 to start the next tick. PRU0 owns the IEP timer and clears
    // its flag at once, so PRU1 follows PRU0's tick word instead of polling the
    // same flag: the two cores can then never disagree about which tick it is.
    // (This is the clock wait: it ends when RUN drops or a fault is raised.)
    while ((mem.s->pru0_tick == n)
           && (mem.s->arm & ARM_RUN) && !mem.s->fault.raised)
      EdgeCapPoll();                              // watch a trigger input, if one is set up
    if (!(mem.s->arm & ARM_RUN) || mem.s->fault.raised)
      break;

    // Pre bookkeeping
    debugPinHigh();
    n = mem.s->pru0_tick;
    io.s = &mem.s->state[counter.index];          // this tick's slot

    // Estimate
    Pru1UpdateState(&view, &io);

    // Barrier: wait for pru0 state-done (bounded -- wedged peer -> fail-stop).
    debugPinLow();
    uint32_t bw = 0;
    while (((int32_t)(mem.s->pru0_seq - n) < 0)
           && (mem.s->arm & ARM_RUN) && !mem.s->fault.raised) {
      EdgeCapPoll();
      if (++bw > PEER_WAIT_BUDGET) {
        ErrorRaise(ERR_PRU_PEER_TIMEOUT, n);
        break;
      }
    }
    debugPinHigh();
    if (!(mem.s->arm & ARM_RUN) || mem.s->fault.raised)
      break;

    // Control
    Pru1UpdateControl(&view, &io);

    // Post bookkeeping (publish control-done seq)
    mem.s->pru1_seq = n;
    updateCounters(&counter);
    debugPinLow();
  }
  debugPinLow();

  // (owned-words handshake is single-writer; nothing to unwind)

  cleanup();
  __halt();
  return 0;
}

// ----------------------------------------------------------------------------
void initialize(pru_mem_t* mem) {
  // Clear SYSCFG[STANDBY_INIT] to enable OCP master port
  //CT_CFG.SYSCFG_bit.STANDBY_INIT = 0;

  // Route PRU1 R30/R31 to the GPO/GPI pads (general-purpose mode) so valve
  // outputs on PRG0_PRU1_GPOx are driven by __R30. PRU0 sets the analogous
  // gpcfg0 in pru0_main.c; without this __R30 never reaches the header pads.
  CT_CFG.gpcfg1_reg_bit.pr1_pru1_gp_mux_sel = 0;

  // Memory
  memInit(mem);

  // clear gpio
  __R30 = 0x0;
  __R31 = 0x0;

  // user defined inits
  Pru1Init(mem);
}

void cleanup(void) {

  // clear gpio
  __R30 = 0x0;
  __R31 = 0x0;

  Pru1Cleanup();
}

void updateCounters(pru_count_t* c) {
  (c->frame)++;
  (c->index)++;
  (c->index) %= STATE_BUFF_LEN;
}

void debugPinHigh(void) {
  __R30 |= (1 << PRU1_DEBUG_PIN);
}

void debugPinLow(void) {
  __R30 &= ~(1 << PRU1_DEBUG_PIN);
}

void memInit(pru_mem_t* mem) {
  mem->s = (shared_mem_t*) sharedram_base;
  mem->p = (param_mem_t*) (sharedram_base + param_ram_offset);
  mem->l = (lut_mem_t*) (sharedram_base + lut_ram_offset);
  debug_buff = &(mem->p->debug_buff[0]);
}

