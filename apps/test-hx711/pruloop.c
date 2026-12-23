/* test-hx711 -- one HX711 24-bit bridge ADC, bit-banged on PRU1 (PRG0_PRU1 pads).
 * PRU1 clocks the chip with a GPO and reads DOUT on a GPI; each tick it takes a
 * new conversion if one is ready (the chip runs at 10 or 80 SPS), otherwise it
 * holds the last value. PRU0 is idle. Logs raw counts + a conversion counter.
=============================================================================*/
#include "pruloop.h"
#include "hx711.h"


// ---- hardware config (must match the device-tree pin group) ----------------
#define HX_CLK_PIN    6               // PD_SCK <- R30.6 <- PRG0_PRU1_GPO6 (P8.39)
#define HX_DOUT_PIN   7               // DOUT   -> R31.7 -> PRG0_PRU1_GPI7 (P8.40)
#define HX_GAIN       HX711_GAIN_64   // channel A, gain 64 (128 once the bridge offset is known to fit)

hx711_t* hx;

// ---------------------------------------------------------------------------
// PRU0 -- idle
// ---------------------------------------------------------------------------
void Pru0Init(pru_mem_t* mem) {}
void Pru0UpdateState(const pru_view_t* view, pru_io_t* io) {}
void Pru0UpdateControl(const pru_view_t* view, pru_io_t* io) {}
void Pru0Cleanup(void) {}

// ---------------------------------------------------------------------------
// PRU1 -- HX711
// ---------------------------------------------------------------------------
void Pru1Init(pru_mem_t* mem) {
  hx = Hx711InitLoadCell(HX_CLK_PIN, HX_DOUT_PIN, HX_GAIN);
}

void Pru1UpdateState(const pru_view_t* view, pru_io_t* io) {
  io->s->hx_raw   = Hx711Sample(hx);
  io->s->hx_count = hx->count;
}

void Pru1UpdateControl(const pru_view_t* view, pru_io_t* io) {}

void Pru1Cleanup(void) {
  Hx711Free(hx);
}
