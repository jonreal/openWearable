/* Copyright 2026 Jonathan Realmuto -- Apache-2.0
 *
 * TI ADS1299 -- 8-channel, 24-bit biopotential ADC (EMG / EEG / ECG).
 * Self-contained device driver in the style of ads131: Ads1299Init sets up the
 * control pins incl. their pad mux (gpio_j721e + CTRL_MMR) and the SPI channel
 * (mcspi_j721e), resets the part and returns its ID register.
 *
 * The device needs an external master clock (1.5 .. 2.25 MHz) on CLK before
 * Ads1299Init is called; this driver does not generate it.
 *
 * Wire protocol: commands and register access are 8-bit bytes; conversion data is
 * one 24-bit status word followed by eight 24-bit channels (216 bits), clocked
 * out after DRDY falls. CS (GPIO) is held low across each whole transaction.
 * Boards in a daisy chain share CS and DIN, so they all get the same settings;
 * their data arrives back to back, the board nearest the host first.
 */

#ifndef OW_ADS1299_H_
#define OW_ADS1299_H_

#include <stdint.h>

#define ADS1299_NCH  8u

/* Output data rate, CONFIG1.DR[2:0]. Rates are for a 2.048 MHz clock and scale
 * with the clock actually supplied. */
typedef enum {
  ADS1299_16KSPS = 0u, ADS1299_8KSPS, ADS1299_4KSPS, ADS1299_2KSPS,
  ADS1299_1KSPS,       ADS1299_500SPS, ADS1299_250SPS
} ads1299_rate_t;

/* PGA gain, CHnSET.GAIN[2:0]. */
typedef enum {
  ADS1299_GAIN_1 = 0u, ADS1299_GAIN_2, ADS1299_GAIN_4, ADS1299_GAIN_6,
  ADS1299_GAIN_8,      ADS1299_GAIN_12, ADS1299_GAIN_24
} ads1299_gain_t;

/* Channel input, CHnSET.MUX[2:0]. */
typedef enum {
  ADS1299_MUX_ELECTRODE = 0u,   /* normal electrode input                     */
  ADS1299_MUX_SHORT     = 1u,   /* inputs shorted: offset and noise check     */
  ADS1299_MUX_SUPPLY    = 3u,   /* supply measurement                         */
  ADS1299_MUX_TEMP      = 4u,   /* temperature sensor                         */
  ADS1299_MUX_TEST      = 5u    /* internal square-wave test signal           */
} ads1299_mux_t;

/* One GPIO pin: instance base + bit (see GPIO_BANK / GPIO_BIT in gpio_j721e.h)
 * and its CTRL_MMR pad address, which the driver muxes to GPIO (0 = skip). */
typedef struct {
  uint32_t base;
  uint32_t bit;
  uint32_t pad;
} ads1299_pin_t;

/* Board wiring for one ADS1299 (or one chain of them). */
typedef struct {
  uint32_t      spi_base;   /* McSPI controller base (e.g. MCSPI7_BASE)       */
  uint16_t      sclk_div;   /* SPI clock divider (mcspiInit clkdiv)           */
  ads1299_pin_t cs;         /* chip select, output, active low                */
  ads1299_pin_t start;      /* START, output: high = converting               */
  ads1299_pin_t reset;      /* RESET, output, active low                      */
  ads1299_pin_t drdy;       /* DRDY, input: low = a new sample is waiting     */
} ads1299_cfg_t;

/* Settings applied to all eight channels (and to every board in a chain). */
typedef struct {
  ads1299_rate_t rate;
  ads1299_gain_t gain;
  ads1299_mux_t  mux;
  uint8_t        srb1;      /* 1 = all negative inputs to SRB1 (single-ended) */
  uint8_t        bias;      /* 1 = bias drive amplifier on                    */
} ads1299_settings_t;

/* One conversion from one device. */
typedef struct {
  uint32_t status;              /* 24-bit status word: 1100 + lead-off + GPIO  */
  int32_t  ch[ADS1299_NCH];     /* sign-extended 24-bit conversions            */
} ads1299_sample_t;

/* One-time setup: pins (+pads), SPI, reset pulse, stop continuous read.
 * Stores the config so the calls below take no bus args.
 * Returns the ID register: (id & 0x1F) == 0x1E for the 8-channel ADS1299. */
uint8_t Ads1299Init(const ads1299_cfg_t* cfg);

/* Write the settings. Call while stopped (after Init or Stop). */
void Ads1299Configure(const ads1299_settings_t* set);

/* Give one channel (0..7) its own gain and input, after Ads1299Configure and
 * while stopped. For a board whose channels carry different kinds of signal,
 * e.g. EMG at gain 24 next to a strain bridge at a lower gain. */
void Ads1299ConfigureChannel(uint32_t channel, ads1299_gain_t gain, ads1299_mux_t mux);

/* Start converting and put the device in continuous-read mode / stop again. */
void Ads1299Start(void);
void Ads1299Stop(void);

/* 1 when DRDY is low (a sample is waiting to be read). */
uint32_t Ads1299DataReady(void);

/* Read one sample from each of `ndev` chained devices (1 for a single board).
 * Call only when Ads1299DataReady() is 1. */
void Ads1299Read(ads1299_sample_t* dev, uint32_t ndev);

/* 1 when a status word carries the fixed 1100 header: a quick check that the
 * bits on the wire are real data and in step. */
uint32_t Ads1299StatusOk(uint32_t status);

/* Raw register access. Only while stopped. */
uint8_t Ads1299ReadReg(uint8_t addr);
void    Ads1299WriteReg(uint8_t addr, uint8_t val);

#endif /* OW_ADS1299_H_ */
