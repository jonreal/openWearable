/* test-ads1299 R5F hooks -- main_r5fss0 drives one ADS1299 board via the ads1299
 * device driver: SPI on McSPI7, chip-select and the START / RESET / DRDY lines on
 * GPIO, all in firmware. R5f0Init resets and configures the part and starts it;
 * R5f0UpdateState reads a sample whenever DRDY says one is waiting and writes it
 * to r5f_state, which PRU0 snapshots into the log ring.
 *
 * The ADC free-runs at its own data rate. Run this loop at least as fast (the
 * defaults are a 1 kHz loop and 500 SPS), so every sample is read once; a tick
 * with no new sample leaves the previous values in place and `nsample` unchanged.
 *
 * CLK is NOT generated here: the J721E EHRPWM TBCLK is a Linux-owned clock the
 * R5F cannot enable, so the A72 generates the 2.049 MHz clock on EHRPWM2_A
 * (P9.14) in PruLoadParams (uiloop.c). See README.md.
=============================================================================*/
#include "r5floop.h"
#include "mcspi_j721e.h"
#include "gpio_j721e.h"
#include "ads1299.h"

// main_gpio0 lines of the three control pins (header pin = pad = GPIO line)
#define LINE_START  45u      // P9.12
#define LINE_RESET  46u      // P9.27
#define LINE_DRDY   47u      // P9.15

static const ads1299_cfg_t adc_cfg = {
  .spi_base = MCSPI7_BASE,     // pru0_0 bus = McSPI7 (P9.29/30/31)
  .sclk_div = 24u,             // 50 MHz / 25 = 2 MHz SCLK: a 216-bit frame takes 108 us
  .cs    = { GPIO1_BASE, (1u << 11), 0x0011C230u },                                       // P9.28
  .start = { GPIO_BANK(GPIO0_BASE, LINE_START), GPIO_BIT(LINE_START), 0x0011C0B8u },
  .reset = { GPIO_BANK(GPIO0_BASE, LINE_RESET), GPIO_BIT(LINE_RESET), 0x0011C0BCu },
  .drdy  = { GPIO_BANK(GPIO0_BASE, LINE_DRDY),  GPIO_BIT(LINE_DRDY),  0x0011C0C0u },
};

void R5f0Init(pru_mem_t* mem) {
  const ads1299_settings_t set = {
    .rate = (ads1299_rate_t)mem->p->adc_rate,
    .gain = (ads1299_gain_t)mem->p->adc_gain,
    .mux  = (ads1299_mux_t)mem->p->adc_mux,
    .srb1 = (uint8_t)mem->p->adc_srb1,
    .bias = 1u,
  };
  mem->s->r5f_state.hlrev = mcspiHlRev(MCSPI7_BASE);   // McSPI7 reach self-check
  mem->s->r5f_state.id = Ads1299Init(&adc_cfg);        // 0x1E in the low 5 bits expected
  Ads1299Configure(&set);
  Ads1299Start();
}

void R5f0UpdateState(const r5f_view_t* view, r5f_io_t* io) {
  io->s->r5fvar++;
  if (!Ads1299DataReady())
    return;

  ads1299_sample_t smp;
  Ads1299Read(&smp, 1u);
  for (int i = 0; i < 8; i++)
    io->s->adc[i] = smp.ch[i];
  io->s->status = smp.status;
  io->s->nsample++;
  if (!Ads1299StatusOk(smp.status))
    io->s->nbad++;
}

void R5f0UpdateControl(const r5f_view_t* view, r5f_io_t* io) {}

// Not called by r5f0_main today (the core is halted through the mailbox); kept so
// the part is stopped properly if the framework starts calling it.
void R5f0Cleanup(void) {
  Ads1299Stop();
}
