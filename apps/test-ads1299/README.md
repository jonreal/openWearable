# test-ads1299 — 8-channel, 24-bit biopotential ADC over SPI

The R5F reads all 8 channels of a TI **ADS1299** (`hardware/pcb/ads1299`) over
McSPI7 each time the ADC has a new sample; the A72 logs them as raw signed 24-bit
codes. Bring-up/test app — no control loop.

## Wiring

Host connector J6 of the ADS1299 board to the BeagleBone AI-64 headers:

| J6 pin | Signal | Header | Pad          | Function              |
|--------|--------|--------|--------------|-----------------------|
| 1      | MOSI   | **P9.29** | `0x0011C23C` | 6 = SPI7_D1        |
| 2      | MISO   | **P9.30** | `0x0011C238` | 6 = SPI7_D0        |
| 3      | +3.3 V | P9.3 / P9.4 | —          | —                  |
| 4      | RESET  | **P9.27** | `0x0011C0BC` | GPIO0_46, output   |
| 5      | CLK    | **P9.14** | `0x0011C178` | 6 = EHRPWM2_A      |
| 6      | START  | **P9.12** | `0x0011C0B8` | GPIO0_45, output   |
| 7      | CS     | **P9.28** | `0x0011C230` | GPIO1_11, output   |
| 8      | SCLK   | **P9.31** | `0x0011C234` | 6 = SPI7_CLK       |
| 9      | DRDY   | **P9.15** | `0x0011C0C0` | GPIO0_47, input    |
| 10     | GND    | P9.1 / P9.2 | —          | —                  |

SPI: mode 1, 2 MHz. Commands are 8-bit; a sample is nine 24-bit words (status +
8 channels) with CS held low. The firmware muxes the four GPIO pads itself.

## Clock

The ADS1299 board has no oscillator: the **A72 generates CLK** (2.049 MHz) on
EHRPWM2_A (P9.14) in `PruLoadParams`, so no setup is required. `enable-pwm.sh`
does the same standalone (e.g. to scope P9.14 without running the app). Data
rates scale with the clock: "500 SPS" is 500.3 SPS.

## Settings

Defaults are in the `ow_config[]` table (`format.c`): 500 SPS, gain 24, and the
**internal test signal** on every channel — a square wave of about 1.9 mV at
about 1 Hz, so the board can be checked with no electrodes attached. Other settings
come from a file in `config/`, passed with `-c <name>`:

| Setting | Values | Default |
|---|---|---|
| `adc_sample_rate_sps` | 250, 500, 1000, 2000, 4000, 8000, 16000 | 500 |
| `adc_gain` | 1, 2, 4, 6, 8, 12, 24 | 24 |
| `adc_input_test_signal` | 1 = internal test signal | 1 |
| `adc_input_shorted` | 1 = inputs shorted (offset and noise check) | 0 |
| `adc_single_ended_srb1` | 1 = every channel against SRB1 | 0 |

With both `adc_input_*` settings at 0 the channels read the electrodes: `-c electrodes`.
`-c shorted_inputs` is the noise check.

## Build & run

```sh
cd library && make
cd apps/test-ads1299 && make
apps/bin/test-ads1299            # -v for per-record debug rows
apps/bin/test-ads1299 -c electrodes -u <host>   # electrodes, live in the web console
```

`r` prints one sample, `w` watches live. A healthy link shows an `id` whose low
five bits are `0x1E` (the upper three are the silicon revision), `n` climbing at
the data rate and `bad=0`. One count is
4.5 V / gain / 2^23 at the input (22 nV at gain 24).
