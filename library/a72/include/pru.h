#ifndef _PRU_H_
#define _PRU_H_

#include "mem_types.h"

#define HZ_TO_TICKS(hz) ((uint32_t)((float)PRU_CLK/hz))
// The control loop is timed by the ICSSG IEP counter, which on the J721E counts
// at 250 MHz (iepclk-mux in the kernel's clock summary). The AM335x value was
// 200 MHz; with that here a 1 kHz request ran at 1.25 kHz.
#define PRU_CLK           250000000

#define PRU_SHARED_RAM_BASE 0x30010000
#define PRU_SHARED_RAM_SIZE 0x00010000

// Board-specific values, defined per SoC in board.c: the two PRU remoteproc
// node paths and the firmware-image prefix. pru.c builds "<path>/firmware" and
// "<path>/state" from the node paths and names firmware
// "<pru_fw_prefix>-pru{0,1}-<app>-fw". These are the only board differences vs
// the am335x backend (which points rp_pru0/1 at /dev/remoteproc/pruss-core{0,1}
// with prefix "am335x").
extern const char* const rp_pru0;
extern const char* const rp_pru1;
extern const char* const pru_fw_prefix;
extern const char* const pru_fw_ext;   // ".ow" -- openWearable firmware marker
extern const char* const rp_c66[2];    // C66x DSP remoteproc nodes (dsp.c)

int PruMemMap(pru_mem_t* pru_mem);
int PruInit(char* suffix);
int PruWriteFirmware(char* suffix);
int PruRestart(void);
int PruCleanup(void);
void PruCtlReset(shared_mem_t* s);
void PruReportLeftover(void);   // report a previous app that died without stopping its cores
void PruArmSet(shared_mem_t* s, uint32_t mask);     // set / clear bits of the arm word;
void PruArmClear(shared_mem_t* s, uint32_t mask);   // the only way the A72 writes it
void PruSprintMalloc(const pru_mem_t* pru_mem, char* buff);
void PruEnable(int en, shared_mem_t* s);
int PruWaitReady(const shared_mem_t* s);
void PruPrintDebugBuffer(const volatile uint32_t* db);
int PruLoadLut(char* file, lut_mem_t* l);


extern int PruLoadParams(const char* file, param_mem_t* param);
//extern int PruSaveParams(const char* file, param_mem_t* param);


#endif /* _PRU_H_ */
