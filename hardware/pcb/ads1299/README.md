# ads1299

Eight-channel biopotential front end (EMG, EEG, ECG) built on the TI ADS1299, for the
BeagleBone AI-64. The analog side is galvanically isolated from the host and runs from its own
single-cell LiPo. Boards are identical and daisy-chain without jumpers: the board that has a
host plugged into J6 drives the bus, the others follow it.

Status: v0.1. Passes KiCad ERC and DRC (0 violations, 0 unconnected, board matches schematic).
Not yet fabricated or tested.

## Files

| File | Content |
|---|---|
| `ads1299.kicad_sch`, `ads1299-schematic.pdf` | Schematic (KiCad 10) |
| `ads1299.kicad_pcb`, `ads1299-board.pdf` | Board: 78 x 56 mm, four layers (signal, ground, power, signal) |
| `ads1299.kicad_pro` | Project file: design rules and net classes |

## Circuit

- **ADC:** ADS1299, bipolar supply (+2.5 V / -2.5 V analog, +2.5 V digital), internal reference,
  external clock. Differential or single-ended inputs are chosen in software (SRB1 register bit).
- **Inputs:** each electrode line has an ESD array, 4.99 kOhm in series and 4.7 nF across the pair.
- **Supply:** 1S LiPo on J1, slide switch, ideal diode, 3.08 V under-voltage cutoff, two 2.5 V
  regulators and an inverting charge pump for -2.5 V. There is no charger on the board.
- **Isolation:** two ISO7761 digital isolators. No copper crosses the 7.7 mm gap on any layer;
  the isolator pads are 7.25 mm apart.
- **Clock:** supplied by the host on J6 (1.5 to 2.25 MHz), so sampling is locked to the host.

## Connectors

All signal connectors are JST GH, 10-pin, 1.25 mm. Pin 1 is marked on the silkscreen.

**J6, host (3.3 V logic, powers only the host side of the isolators)**

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 1 | MOSI | 6 | START |
| 2 | MISO | 7 | CS (active low) |
| 3 | +3.3 V | 8 | SCLK |
| 4 | RESET (active low) | 9 | DRDY (active low) |
| 5 | CLK | 10 | GND |

**J4 (toward the host) and J5 (toward the next board)**, joined by a straight 10-wire cable

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 1 | VBAT | 6 | DIN |
| 2 | GND | 7 | CS |
| 3 | CLK | 8 | START |
| 4 | GND | 9 | RESET |
| 5 | SCLK | 10 | J4: DOUT, J5: DAISY_IN |

**J3, electrodes, channels 5 to 8**

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 1 | Shield (GND) | 6 | IN7P |
| 2 | BIAS | 7 | IN6N |
| 3 | IN8N | 8 | IN6P |
| 4 | IN8P | 9 | IN5N |
| 5 | IN7N | 10 | IN5P |

**J2, electrodes, channels 1 to 4**

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 1 | IN4N | 6 | IN2P |
| 2 | IN4P | 7 | IN1N |
| 3 | IN3N | 8 | IN1P |
| 4 | IN3P | 9 | SRB1 |
| 5 | IN2N | 10 | SRB2 |

**J1, battery:** JST PH, 2-pin. The positive pin is marked `+`. LiPo packs are not wired to one
convention: check the polarity of the pack before connecting it.

## Chaining

- Plug the host into J6 of one board; connect its J5 to J4 of the next board.
- One battery, on any board, powers the chain. The battery inputs are diode-isolated.
- All boards share clock, START and RESET, so they sample together. They also share DIN, so
  every board receives the same register settings.
- Connect a bias electrode to the first board only.
- Keep the chain cable short.

## Indicators and test points

| Label | Meaning |
|---|---|
| `ON` | Isolated +2.5 V logic rail is up |
| `PWR` | Host side is powered |
| `CS`, `DRDY` (host side) | Lit while the line is low |
| `GND`, `VBAT`, `+2V5`, `-2V5`, `+2V5D`, `VREF`, `BIAS`, `CLK`, `DRDY` | Test points, isolated side |

## Assembly

- Design rules are JLCPCB's four-layer limits (0.2 mm track and gap, 0.3 mm via drill).
- All parts are on the top side. The ADS1299 (TQFP-64, 0.5 mm pitch) is intended to be fitted by
  hand; the rest can be machine-placed.
- Mounting holes are M2.5. Two of them are on the host side of the isolation gap: use plastic
  standoffs, or an enclosure that does not connect the two sides.

## Safety

This is a research front end. The isolation and the battery supply limit the fault current that
can reach a participant, but the board is not a certified medical device and has not been tested
to IEC 60601. Never connect a charger or any mains-powered equipment to the isolated side while
electrodes are attached to a person.
