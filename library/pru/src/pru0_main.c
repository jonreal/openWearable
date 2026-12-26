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
#include "rsc_table_pru0.h"
#include "mem_types.h"
#include "hw_types.h"
#include "adcdriver.h"
#include "i2cdriver.h"
#include "spidriver.h"
#include "pruloop.h"
#include "edgecap.h"
#include "error.h"

// Globals (pru_io) -----------------------------------------------------------
volatile register uint32_t __R30;
volatile register uint32_t __R31;
volatile uint32_t* debug_buff;

// Deadline for the PRU<->PRU seq barrier: if the peer stops advancing its seq (a
// wedge the per-driver bounds didn't catch, or an unanticipated one), fail-stop
// instead of spinning forever. Tens of ms of spins -- far above any legitimate
// one-tick wait (hundreds of us), so it never false-trips.
static const uint32_t PEER_WAIT_BUDGET = 2000000u;

// Prototypes -----------------------------------------------------------------
void initialize(pru_mem_t* mem);
void cleanup(void);
void memInit(pru_mem_t* mem);
void updateCounters(pru_count_t* c);
void debugPinHigh(void);
void debugPinLow(void);
void iepTimerInit(uint32_t freq_counts);
void iepInterruptInit(void);
void startTimer(void);
void clearTimerFlag(void);
void clearIepInterrupt(void);

volatile far intc CT_INTC
  __attribute__((cregister("PRU_INTC", far), peripheral));
volatile cfg CT_CFG
  __attribute__((cregister("PRU_CFG", near), peripheral));
volatile far iep CT_IEP0
  __attribute__((cregister("PRU_IEP0", near), peripheral));

// Main ----------------------------------------------------------------------
int main(void) {
  pru_count_t counter = {0, 0};
  pru_mem_t mem = {NULL, NULL, NULL};

  initialize(&mem);

  // fault reporting: bind THIS core's id + the shared fault record + tick counter,
  // so drivers running on PRU0 can fail-stop. The PRUs are interchangeable, so
  // both mains bind the same record with their own core id.
  ErrorInit(ERR_CORE_PRU0, &mem.s->fault, &counter.frame);

  // Hook handles: a const view (read-only) + a mutable io surface. The stable
  // pointers are set once here; io.s is repointed to the current slot each tick.
  pru_view_t view = { &counter, mem.p, mem.l };
  pru_io_t   io   = { NULL, &mem.s->arm, &mem.s->pru0 };

  // publish readiness, wait for the A72's enable (arm RUN)
  mem.s->pru0_tick = 0;
  mem.s->pru0_seq = 0;
  mem.s->pru0 = PRU_READY;
  while (!(mem.s->arm & ARM_RUN));
  clearIepInterrupt();

  startTimer();

  uint32_t n = 0;

  // Watchdog (mem_types.h): how many ticks a heartbeat may stand still.
  uint32_t beat_budget = (mem.p->fs_hz * HEARTBEAT_TIMEOUT_MS) / 1000u;
  if (beat_budget < 2u) beat_budget = 2u;
  uint32_t arm_beat = mem.s->arm_beat, arm_quiet = 0;
  uint32_t r5f_beat = mem.s->r5f_beat, r5f_quiet = 0, r5f_watch = 0;
  mem.s->arm_gap = 0;
  mem.s->r5f_gap = 0;

  // Control Loop
  while ((mem.s->arm & ARM_RUN) && !mem.s->fault.raised) {

    // Poll for the IEP timer: PRU0 owns the tick
    while ((CT_IEP0.cmp_status_reg & 0x1) == 0)
      EdgeCapPoll();                              // watch a trigger input, if one is set up

    // Pre bookkeeping
    clearTimerFlag();
    debugPinHigh();
    n++;
    mem.s->pru0_tick = n;                         // PRU1 starts its tick on this
    mem.s->state[counter.index].frame = counter.frame;
    io.s = &mem.s->state[counter.index];          // this tick's slot

    // Watchdog: is the A72 app still alive? and the R5F, once the A72 says it is up?
    if (mem.s->arm_beat != arm_beat) {
      arm_beat = mem.s->arm_beat;
      arm_quiet = 0;
    } else if (++arm_quiet > beat_budget) {
      ErrorRaise(ERR_ARM_TIMEOUT, arm_quiet);
    }
    if (arm_quiet > mem.s->arm_gap) mem.s->arm_gap = arm_quiet;
    // (The R5F is watched from its first beat on: its Init hook, which may take
    //  long to bring up a device, runs before its loop starts beating.)
    if (!(mem.s->arm & ARM_R5F_UP)) {
      r5f_beat = mem.s->r5f_beat;
      r5f_quiet = 0;
      r5f_watch = 0;
    } else if (mem.s->r5f_beat != r5f_beat) {
      r5f_beat = mem.s->r5f_beat;
      r5f_quiet = 0;
      r5f_watch = 1;
    } else if (r5f_watch && ++r5f_quiet > beat_budget) {
      ErrorRaise(ERR_R5F_TIMEOUT, r5f_quiet);
    }
    if (r5f_quiet > mem.s->r5f_gap) mem.s->r5f_gap = r5f_quiet;

    // Estimate
    Pru0UpdateState(&view, &io);

    // Barrier: publish state-done seq, wait for pru1 control-done (bounded --
    // a wedged peer that stops advancing pru1_seq must fail-stop, not hang us).
    mem.s->pru0_seq = n;
    debugPinLow();
    uint32_t bw = 0;
    while (((int32_t)(mem.s->pru1_seq - n) < 0)
           && (mem.s->arm & ARM_RUN) && !mem.s->fault.raised) {
      EdgeCapPoll();
      if (++bw > PEER_WAIT_BUDGET) {
        ErrorRaise(ERR_PRU_PEER_TIMEOUT, n);   // peer wedged -> fail-stop both cores
        break;
      }
    }
    debugPinHigh();
    if (!(mem.s->arm & ARM_RUN) || mem.s->fault.raised)
      break;

    // Control
    Pru0UpdateControl(&view, &io);

    // Copy cpu_state + r5f_state into this tick's ring slot
    mem.s->state[counter.index].cpu_state = mem.s->cpu_state;
    mem.s->state[counter.index].r5f_state = mem.s->r5f_state;

    // Post bookkeeping
    mem.s->cbuff_index = counter.index;
    updateCounters(&counter);
    clearIepInterrupt();
    debugPinLow();

    debug_buff[0]++;
 }
  debugPinLow();

  // (owned-words handshake is single-writer; nothing to unwind)

  cleanup();
  __halt();
  return 0;
}

// ----------------------------------------------------------------------------
void initialize(pru_mem_t* mem) {

  // set PRU0 GP MUX to default (all muxed to PRU)
  CT_CFG.gpcfg0_reg_bit.pr1_pru0_gp_mux_sel = 0;

  // enable IEP OCP clock (needed for timers)
  CT_CFG.iepclk_reg_bit.iep_ocp_clk_en = 1;

  // Release PRU0 from reset
  CT_PRU0_CTRL.CONTROL_bit.SOFT_RST_N = 1;

  // Enable PRU core (PDSP_ENABLE = Processor Enable)
  CT_PRU0_CTRL.CONTROL_bit.PDSP_ENABLE = 1;

  // Optional: Enable cycle counter for performance monitoring
  CT_PRU0_CTRL.CONTROL_bit.COUNTER_ENABLE = 0;

  memInit(mem);

  // Init timer
  iepInterruptInit();
  iepTimerInit(mem->p->fs_ticks);
  clearIepInterrupt();

  // clear gpio
  __R30 = 0x0;
  __R31 = 0x0;

  // drivers
  //AdcInit();
  //spiInit();

  // user defined inits
  Pru0Init(mem);

}

void cleanup(void) {
  // Clear all interrupts
  clearIepInterrupt();

  // drivers
//  AdcCleanup();

  // clear gpio
  __R30 = 0x0;
  __R31 = 0x0;

  // user defined cleanups
  Pru0Cleanup();
}
void memInit(pru_mem_t* mem) {
  mem->s = (shared_mem_t*) sharedram_base;
  mem->p = (param_mem_t*) (sharedram_base + param_ram_offset);
  mem->l = (lut_mem_t*) (sharedram_base + lut_ram_offset);
  debug_buff = &(mem->p->debug_buff[0]);

  // (signal words are owned: the A72 clears them when it maps the memory, and
  //  each core writes only its own)

  // Zero State
  for (uint32_t i=0; i<STATE_BUFF_LEN; i++) {
    uint8_t *iq = (uint8_t*)&(mem->s->state[i]);
    for (uint32_t j = 0; j < sizeof(state_t); j++) {
      iq[j] = 0;
    }
  }

  // Zero debug buffer
  for (int i=0; i<10; i++){
      debug_buff[i] = 0;
  }

}

void updateCounters(pru_count_t* c) {
  (c->frame)++;
  (c->index)++;
  (c->index) %= STATE_BUFF_LEN;
}

void debugPinHigh(void) {
  __R30 |= (1 << PRU0_DEBUG_PIN);
}

void debugPinLow(void) {
  __R30 &= ~(1 << PRU0_DEBUG_PIN);
}

void iepTimerInit(uint32_t freq_counts) {

  // Disable counter
  CT_IEP0.global_cfg_reg_bit.cnt_enable = 0;

  // Reset Count reg
  CT_IEP0.count_reg0 = 0x0;
  CT_IEP0.count_reg1 = 0x0;

  // Clear overflow status reg
  CT_IEP0.global_status_reg_bit.cnt_ovf = 0;

  // Set compare value
  CT_IEP0.cmp0_reg0 = freq_counts - 1;

  // Clear compare status
  CT_IEP0.cmp_status_reg = 0xFF;

  // Disable compensation
  CT_IEP0.compen_reg_bit.compen_cnt = 0x0;

  // Enable cmp0 and reset on event
  CT_IEP0.cmp_cfg_reg_bit.cmp0_rst_cnt_en = 1;
  CT_IEP0.cmp_cfg_reg_bit.cmp_en = 1;
}

void iepInterruptInit(void) {

  // Map event 7 to channel 1
  //pr0_iep_tim_cap_cmp_pend PRU_ICSSG0 IEP0
  CT_INTC.CH_MAP_REG1_bit.CH_MAP_7 = 1;

  // Map Channel 1 to host 1
  CT_INTC.HINT_MAP_REG0_bit.HINT_MAP_1 = 1;

  // Clear any interrupts
  CT_INTC.ENABLE_CLR_REG0 = 0xFFFFFFFF;

  CT_INTC.STATUS_CLR_INDEX_REG = 7;

  // Enable event 7 and enable clear event 7
  CT_INTC.ENABLE_SET_INDEX_REG = 7;

  // Enable Host interrupt 1
  CT_INTC.HINT_ENABLE_SET_INDEX_REG_bit.HINT_ENABLE_SET_INDEX = 0;

  // Enable
  CT_INTC.GLOBAL_ENABLE_HINT_REG_bit.ENABLE_HINT_ANY = 1;

}

void startTimer(void) {
  CT_IEP0.global_cfg_reg_bit.cnt_enable = 1;
  CT_IEP0.global_cfg_reg_bit.default_inc = 1;
}

void clearTimerFlag(void) {
  CT_IEP0.cmp_status_reg = 0x1;
}

void clearIepInterrupt(void) {
    CT_INTC.ENABLE_CLR_REG0 = 0xFFFFFFFF;
    __R31 = 0x00000000;
}
