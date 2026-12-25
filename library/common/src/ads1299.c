/* Copyright 2026 Jonathan Realmuto -- Apache-2.0
 *
 * ADS1299 device driver -- see ads1299.h. Orchestrates the memmap primitives
 * (mcspi_j721e SPI, gpio_j721e pins) and owns the chip protocol (byte commands,
 * RREG/WREG, the 9-word data frame). Pure memmap C; here linked into the R5F
 * firmware. Command codes, register addresses and the start-up order follow the
 * ADS1299 data sheet (SBAS499C: Table 10, section 9.6 and Figure 67).
 */

#include "ads1299.h"
#include "mcspi_j721e.h"
#include "gpio_j721e.h"

#define HWREG(a) (*((volatile uint32_t *)(uintptr_t)(a)))

#define SPIMODE   1u                 /* SPI mode 1 (CPOL=0, CPHA=1)            */

/* Commands (Table 10) */
#define CMD_RESET   0x06u
#define CMD_START   0x08u
#define CMD_STOP    0x0Au
#define CMD_RDATAC  0x10u            /* continuous read: the power-up mode     */
#define CMD_SDATAC  0x11u            /* stop it, so registers can be accessed  */
#define CMD_RREG    0x20u            /* | address, then (count - 1)            */
#define CMD_WREG    0x40u

/* Registers (section 9.6) */
#define REG_ID       0x00u
#define REG_CONFIG1  0x01u
#define REG_CONFIG2  0x02u
#define REG_CONFIG3  0x03u
#define REG_CH1SET   0x05u           /* CH1SET .. CH8SET = 0x05 .. 0x0C        */
#define REG_MISC1    0x15u

#define CONFIG1_BASE    0x90u        /* reserved bits; daisy-chain mode        */
#define CONFIG2_BASE    0xC0u        /* reserved bits; test signal off         */
#define CONFIG2_INTCAL  0x10u        /* test signal generated internally       */
#define CONFIG3_BASE    0xE0u        /* reserved bits + internal reference on  */
#define CONFIG3_PDBIAS  0x04u        /* bias amplifier on (BIASREF from the pin) */
#define MISC1_SRB1      0x20u

/* Delays are busy-wait loop counts, not calibrated times: each is chosen to be
 * far longer than the data sheet minimum on any plausible core speed. The clock
 * period tCLK is about 0.5 us. */
#define T_BYTE    4000u              /* > 4 tCLK between bytes, CS setup/hold  */
#define T_RESET   200000u            /* > 18 tCLK after a reset                */
#define T_SETTLE  4000000u           /* internal reference start-up            */

static ads1299_cfg_t s_cfg;

static void spin(volatile uint32_t n) { while (n) { --n; } }

static int32_t sext24(uint32_t v)
{
  v &= 0x00FFFFFFu;
  return (v & 0x00800000u) ? (int32_t)(v | 0xFF000000u) : (int32_t)v;
}

static void pin_output(const ads1299_pin_t* p)   /* idles high */
{
  if (p->pad) HWREG(p->pad) = 0x00050007u;       /* pad -> GPIO, as ads131 does for CS */
  gpioInitOutput(p->base, p->bit);
}

static void pin_input(const ads1299_pin_t* p)
{
  if (p->pad) HWREG(p->pad) = 0x00050007u;       /* GPIO, receiver on, no pull */
  gpioInitInput(p->base, p->bit);
}

static void cs_low(void)  { gpioClr(s_cfg.cs.base, s_cfg.cs.bit); spin(T_BYTE); }
static void cs_high(void) { spin(T_BYTE); gpioSet(s_cfg.cs.base, s_cfg.cs.bit); spin(T_BYTE); }

/* SPI word length: 8 bits for commands and registers, 24 bits for data. */
static void spi_words(uint8_t bits)
{
  mcspiInit(s_cfg.spi_base, bits, s_cfg.sclk_div, SPIMODE);
}

static uint8_t byte(uint8_t tx)
{
  uint8_t rx = (uint8_t)mcspiXfer(s_cfg.spi_base, tx);
  spin(T_BYTE);
  return rx;
}

static void command(uint8_t cmd)
{
  cs_low();
  byte(cmd);
  cs_high();
}

uint8_t Ads1299ReadReg(uint8_t addr)
{
  uint8_t val;
  cs_low();
  byte((uint8_t)(CMD_RREG | (addr & 0x1Fu)));
  byte(0x00u);                       /* one register */
  val = byte(0x00u);
  cs_high();
  return val;
}

void Ads1299WriteReg(uint8_t addr, uint8_t val)
{
  cs_low();
  byte((uint8_t)(CMD_WREG | (addr & 0x1Fu)));
  byte(0x00u);                       /* one register */
  byte(val);
  cs_high();
}

uint8_t Ads1299Init(const ads1299_cfg_t* cfg)
{
  s_cfg = *cfg;

  pin_output(&s_cfg.cs);                               /* CS idle high         */
  pin_output(&s_cfg.reset);                            /* RESET idle high      */
  pin_output(&s_cfg.start);
  gpioClr(s_cfg.start.base, s_cfg.start.bit);          /* START low: stopped   */
  pin_input(&s_cfg.drdy);
  spi_words(8u);

  gpioClr(s_cfg.reset.base, s_cfg.reset.bit);          /* reset pulse          */
  spin(T_RESET);
  gpioSet(s_cfg.reset.base, s_cfg.reset.bit);
  spin(T_RESET);

  command(CMD_SDATAC);                                 /* wakes in RDATAC      */
  return Ads1299ReadReg(REG_ID);
}

void Ads1299Configure(const ads1299_settings_t* set)
{
  uint8_t test  = (set->mux == ADS1299_MUX_TEST) ? CONFIG2_INTCAL : 0u;
  uint8_t chset = (uint8_t)((((uint8_t)set->gain & 0x7u) << 4) | ((uint8_t)set->mux & 0x7u));

  Ads1299WriteReg(REG_CONFIG3, (uint8_t)(CONFIG3_BASE | (set->bias ? CONFIG3_PDBIAS : 0u)));
  spin(T_SETTLE);
  Ads1299WriteReg(REG_CONFIG1, (uint8_t)(CONFIG1_BASE | ((uint8_t)set->rate & 0x7u)));
  Ads1299WriteReg(REG_CONFIG2, (uint8_t)(CONFIG2_BASE | test));
  for (uint8_t i = 0u; i < ADS1299_NCH; ++i)
    Ads1299WriteReg((uint8_t)(REG_CH1SET + i), chset);
  Ads1299WriteReg(REG_MISC1, set->srb1 ? MISC1_SRB1 : 0u);
}

void Ads1299ConfigureChannel(uint32_t channel, ads1299_gain_t gain, ads1299_mux_t mux)
{
  if (channel < ADS1299_NCH)
    Ads1299WriteReg((uint8_t)(REG_CH1SET + channel),
                    (uint8_t)((((uint8_t)gain & 0x7u) << 4) | ((uint8_t)mux & 0x7u)));
}

void Ads1299Start(void)
{
  gpioSet(s_cfg.start.base, s_cfg.start.bit);          /* conversions run      */
  command(CMD_RDATAC);
  spi_words(24u);
}

void Ads1299Stop(void)
{
  spi_words(8u);
  command(CMD_SDATAC);
  gpioClr(s_cfg.start.base, s_cfg.start.bit);
}

uint32_t Ads1299DataReady(void)
{
  return gpioRead(s_cfg.drdy.base, s_cfg.drdy.bit) ? 0u : 1u;
}

void Ads1299Read(ads1299_sample_t* dev, uint32_t ndev)
{
  gpioClr(s_cfg.cs.base, s_cfg.cs.bit);
  spin(4u);
  for (uint32_t d = 0u; d < ndev; ++d) {
    dev[d].status = mcspiXfer(s_cfg.spi_base, 0u) & 0x00FFFFFFu;
    for (uint32_t i = 0u; i < ADS1299_NCH; ++i)
      dev[d].ch[i] = sext24(mcspiXfer(s_cfg.spi_base, 0u));
  }
  spin(T_BYTE);
  gpioSet(s_cfg.cs.base, s_cfg.cs.bit);
}

uint32_t Ads1299StatusOk(uint32_t status)
{
  return ((status & 0x00F00000u) == 0x00C00000u) ? 1u : 0u;
}
