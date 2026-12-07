# Raspberry Pi Codec Zero: bring-up notes

Working notes for task group 2 of the OpenSpec change `add-pedal-firmware-template` (the spike) and the change `hardware-tests` (running it on hardware). The spike app lives in [spikes/codec-zero/](../../spikes/codec-zero/). Register constants and the PLL calculation are in [core/include/pedal/da7212.h](../../core/include/pedal/da7212.h), which the framework's sound controller reuses.

Status: the register sequence below is derived from the datasheet. The hardware results (section "Results") are still open. The framework's sound controller (`framework/audio/da7212_controller.cpp`, data in `core/include/pedal/da7212.h`) uses the same sequence provisionally; correct both when the results differ.

## Hardware facts

- **Codec: Dialog (now Renesas) DA7212**, not the DA7213 that earlier planning documents named. Raspberry Pi's product brief and its configuration files name the DA7212. Linux drives both chips with its `da7213` driver.
- **I2C address 0x1A** on I2C1 (GPIO 2/3). The WM8960 also uses 0x1A, so Circle's I2S device must not probe for a controller (it would try the WM8960 there).
- **No chip ID register.** The DA7212 is identified by reading register defaults after a soft reset (`kResetSignature` in `da7212.h`).
- **MCLK: onboard 11.2896 MHz oscillator.** Every DA7212 clock mode, slave modes included, needs MCLK. `PLL_STATUS.PLL_MCLK_STATUS` (bit 2) reports it.
- **AUX IN** (3.5 mm, stereo line in) enters at the codec's AUX_L/AUX_R inputs.
- **AUX OUT** (3.5 mm, stereo line out) is driven by the headphone amplifiers HP_L/HP_R, which run from the codec's charge pump (`CP_CTRL.CP_EN`). The LINE output is the mono speaker amplifier and is not used.

## Pin usage

| GPIO | Use on the Codec Zero |
|---|---|
| 0, 1 | HAT ID EEPROM (ID_SD/ID_SC) |
| 2, 3 | I2C1 SDA/SCL, codec control |
| 18 | I2S BCLK |
| 19 | I2S LRCLK (frame clock) |
| 20 | I2S data into the Pi (codec ADC) |
| 21 | I2S data out of the Pi (codec DAC) |
| 23 | Green LED |
| 24 | Red LED |
| 27 | Push button |

The pedal keeps GPIO 14/15 (PL011 UART) free for the log. Free for the pedal: 4–13, 16, 17, 22, 25, 26.

## Clocking

The DA7212 needs a 12.288 MHz system clock for 48 kHz (256 × fs) or 11.2896 MHz for 44.1 kHz. With the 11.2896 MHz MCLK, 48 kHz needs the PLL.

PLL arithmetic (datasheet section on PLL configuration):

- MCLK 10–20 MHz selects `PLL_INDIV` = 01, which divides MCLK by 4: Fref = 2.8224 MHz.
- The VCO runs at 8 × system clock = 98.304 MHz.
- Feedback divider = VCO / Fref = 34.82993…, written as 7.13 fixed point and truncated, not rounded (this reproduces the datasheet's Table 36): `PLL_INTEGER` = 0x22, `PLL_FRAC_TOP` = 0x1A, `PLL_FRAC_BOT` = 0x8E.
- `PLL_CTRL` = 0x84 (PLL on, `PLL_INDIV` = 01) in normal mode, 0xC4 with sample-rate matching (SRM).

`pedal::da7212::ComputePll` computes these values at compile time; the host tests check them against Table 36.

Clock arrangements the spike tries:

| `clock=` | I2S clock master | Codec PLL | Pi's PCM block | Notes |
|---|---|---|---|---|
| `codec-master` (default) | DA7212 | normal mode, from MCLK | slave (`bSlave = TRUE`) | How Raspberry Pi's Linux driver runs the board (bit and frame clock master on the codec, I2S, normal polarity) |
| `pi-master` | Pi (PLLD) | SRM, follows the Pi's LRCLK | master | What design D7 first assumed; the codec PLL still needs MCLK |

Both use 64 BCLK per frame: two 32-bit slots carrying 24-bit samples. That matches Circle's I2S device (`SoundFormatSigned24_32`) and `DAI_CLK_MODE.DAI_BCLKS_PER_WCLK` = 01.

## Registers used

Values are what the spike writes. "Default" is the value after reset, listed where the reset signature checks it.

| Reg | Name | Default | Written | Purpose |
|---|---|---|---|---|
| 0xFD | SYSTEM_ACTIVE | | 0x01 | Leave standby; first access after power-up |
| 0x1D | CIF_CTRL | | 0x80 | Soft reset (also clears SYSTEM_ACTIVE) |
| 0x91 | IO_CTRL | | 0x01 | Digital I/O level 2.5–3.6 V (Pi is 3.3 V) |
| 0x23 | REFERENCES | 0x80 | 0x88 | `BIAS_EN`; then wait 40 ms for VMID |
| 0x22 | SR | 0x0A | 0x0B | 48 kHz (0x0A = 44.1 kHz) |
| 0x29 | DAI_CTRL | 0x08 | 0xC8 | DAI on, DATOUT driven, 24 bit, I2S |
| 0x24–0x26 | PLL_FRAC_TOP/BOT, PLL_INTEGER | –/–/0x20 | 0x1A/0x8E/0x22 | PLL divider for 11.2896 → 12.288 MHz |
| 0x27 | PLL_CTRL | 0x0C | 0x84 or 0xC4 | PLL normal or SRM |
| 0x28 | DAI_CLK_MODE | 0x01 | 0x81 or 0x01 | Codec master or slave, 64 BCLK/frame |
| 0x30/0x31 | AUX_L/R_GAIN | 0x35 (L) | 0x35 | 0 dB |
| 0x60/0x61 | AUX_L/R_CTRL | | 0xA0 | Amp on, gain ramp |
| 0x32/0x33 | MIXIN_L/R_SELECT | | 0x01 | Input mixer takes AUX |
| 0x34/0x35 | MIXIN_L/R_GAIN | | 0x03 | 0 dB |
| 0x65/0x66 | MIXIN_L/R_CTRL | | 0x88 | Amp on, mixer on |
| 0x36/0x37 | ADC_L/R_GAIN | | 0x6F | 0 dB |
| 0x67/0x68 | ADC_L/R_CTRL | | 0xA0 | ADC on, ramp |
| 0x21 | DIG_ROUTING_DAI | 0x10 | (default) | DAI transmits ADC left/right |
| 0x2A | DIG_ROUTING_DAC | 0x32 | 0x32 or 0x10 | DAC from DAI, or from the ADC (codec loopback) |
| 0x45/0x46 | DAC_L/R_GAIN | | 0x6F | 0 dB |
| 0x69/0x6A | DAC_L/R_CTRL | | 0xA0 | DAC on, ramp |
| 0x4B/0x4C | MIXOUT_L/R_SELECT | | 0x08 | Output mixer takes the DAC |
| 0x6E/0x6F | MIXOUT_L/R_CTRL | | 0x88 | Amp on, mixer on |
| 0x47 | CP_CTRL | | set bit 7 | Charge pump on (read-modify-write) |
| 0x48/0x49 | HP_L/R_GAIN | 0x39 (L) | 0x39 | 0 dB |
| 0x6B/0x6C | HP_L/R_CTRL | | 0xA8 | Amp on, ramp, output enabled |
| 0x03 | PLL_STATUS | | (read) | bit 0 PLL lock, bit 1 SRM lock, bit 2 MCLK present, bit 3 bypass |

The LDO (`LDO_CTRL`) stays off; the spike does not change the board's digital supply.

For comparison, Raspberry Pi's ALSA profile for AUX in and AUX out ([raspberrypi/Pi-Codec](https://github.com/raspberrypi/Pi-Codec)) sets AUX 53 (0x35, 0 dB), ADC and DAC 112 (0x70, +0.75 dB) and headphone 49 (0x31, −8 dB), and disables the microphone and LINE paths.

## Bring-up sequence

As implemented in [spikes/codec-zero/kernel.cpp](../../spikes/codec-zero/kernel.cpp):

1. **Probe (task 2.2).** Write SYSTEM_ACTIVE = 1, retrying once after 10 ms if it is not acknowledged. Soft reset through CIF_CTRL, wait 10 ms, write SYSTEM_ACTIVE = 1 again. Read the reset signature and log mismatches; log PLL_STATUS (the MCLK bit should be set).
2. **Power-up and DAI (task 2.3).** IO_CTRL, REFERENCES with `BIAS_EN`, wait 40 ms, SR = 48 kHz, DAI_CTRL.
3. **Clocks (task 2.4).** PLL divider registers. For `codec-master`, also PLL_CTRL = 0x84, wait up to 100 ms for PLL lock and set DAI_CLK_MODE = 0x81. For `pi-master`, set DAI_CLK_MODE = 0x01; SRM is switched on in step 6.
4. **Routing (task 2.5).** AUX → input mixer → ADC; DAC source; DAC → output mixer → headphone amplifier; charge pump on before the headphone amplifiers.
5. **I2S (task 2.6).** Circle's `CI2SSoundBaseDevice` at 48 kHz with `pI2CMaster = nullptr`, so no controller is probed. Pi slave for `codec-master`, master for `pi-master`. TX only, or TX+RX for `pi-loopback`.
6. **SRM (pi-master only).** PLL_CTRL = 0xC4 once the Pi's clocks run, then wait up to 1 s for SRM lock.
7. Dump all registers listed above, light the green LED on success or the red LED on failure, then log PLL_STATUS once per second.

## Running the spike

```sh
make spike                                         # codec-master, 1 kHz tone
make spike SPIKE_CLOCK=pi-master SPIKE_TEST=pi-loopback
```

Copy the contents of `build/spike-codec-zero/sdcard/` to a FAT32-formatted SD card. The log goes to the UART on GPIO 14 (TX) / 15 (RX) at 115200 baud; `SPIKE_LOGDEV=tty1` sends it to HDMI instead. The options end up in `cmdline.txt` and can be edited on the card.

| `test=` | What to check |
|---|---|
| `probe` | "reset signature: 10 of 10 registers match"; `mclk=1` |
| `codec-loopback` | Signal on AUX IN appears on AUX OUT (path inside the codec, no I2S data) |
| `tone` | Continuous 1 kHz sine at −12 dBFS on both AUX OUT channels |
| `pi-loopback` | AUX IN on AUX OUT through the Pi; `dropped=0` in the status line |

Suggested order: `probe`, then `codec-loopback`, then `tone` with `codec-master`, then `tone` and `pi-loopback` with `pi-master`.

## Proposed default pins for the passthrough effect (template task 2.7)

From the pins the Codec Zero leaves free, keeping the UART and SPI0 available:

| Function | GPIO | Reason |
|---|---|---|
| Bypass relay driver | 17 | In 9–27 (pull-down at reset), so the relay stays off and the pedal stays in bypass until the firmware drives it |
| Footswitch (to ground) | 5 | Pull-up at reset suits a switch to ground |
| Status LED | 22 | Pull-down at reset: LED off while booting |
| MCP3008 chip select | 8 (SPI0 CE0) | Pull-up at reset keeps the ADC deselected; SPI0 MISO 9, MOSI 10, SCLK 11 |

Encoders and further switches can use 4, 6, 7, 12, 13, 16, 25 and 26. This is a proposal pending review (design, open question 1).

## Results

To be filled in from the hardware runs of the change `hardware-tests` (pass criteria: its `hardware-tests` spec).

| Test | `codec-master` | `pi-master` |
|---|---|---|
| Probe: signature, MCLK | | |
| PLL / SRM lock at 48 kHz | | |
| Codec loopback | | |
| 1 kHz tone | | |
| Pi loopback | | |

Final register sequence and clock mode: (open)

Findings: (open)

## Sources

- DA7212 datasheet, revision 3.6 (Dialog Semiconductor, now Renesas): register map, clocking and PLL, I2C protocol, power-up.
- [Raspberry Pi Codec Zero documentation](https://www.raspberrypi.com/documentation/accessories/audio.html#raspberry-pi-codec-zero) and product brief: codec type, connectors, GPIO use.
- [raspberrypi/Pi-Codec](https://github.com/raspberrypi/Pi-Codec): ALSA mixer profiles (reference values only; the repository declares no license, so nothing is copied).
- Raspberry Pi's Linux machine driver for the Codec Zero: clock master role, MCLK frequency. GPL-2.0, used as a reference only, no code copied.
