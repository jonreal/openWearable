# test-hx711 — HX711 bridge ADC on PRU1

PRU1 bit-bangs one HX711 and logs the raw 24-bit counts (`hx_raw`) plus a conversion
counter (`hx_count`, advances at the chip's 10 or 80 SPS).

## Wiring

| HX711  | Header     | Pad (`main_pmx0`) | Mux                  | PRU1 register |
|--------|------------|-------------------|----------------------|---------------|
| PD_SCK | **P8.39**  | `0x118`           | 0 = PRG0_PRU1_GPO6   | `R30.6` (out) |
| DOUT   | **P8.40**  | `0x11c`           | 1 = PRG0_PRU1_GPI7, pull-up | `R31.7` (in)  |
| VCC    | P9.3 / P9.4 (3.3 V) | —        | —                    | —             |
| GND    | P9.1 / P9.2 | —                | —                    | —             |

Power the HX711 from **3.3 V**, not 5 V — the header pads are 3.3 V and DOUT swings to
the chip's supply.

## Build & run

```sh
cd library && make
cd apps/test-hx711 && make
apps/bin/test-hx711
```

Menu: `r` print the current reading, `w` watch it live (Enter to stop), `s` start log, `d` stop log, `e` exit.
