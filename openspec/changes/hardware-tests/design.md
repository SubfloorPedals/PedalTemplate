## Context

`add-pedal-firmware-template` task group 2 produced:

- `spikes/codec-zero/`: a throwaway Circle app, built with `make spike`, that identifies the DA7212, powers it up, configures the PLL and the digital audio interface for 48 kHz, routes AUX IN to AUX OUT and starts Circle's I2S device without controller probing. `cmdline.txt` selects `clock=codec-master|pi-master` and `test=probe|codec-loopback|tone|pi-loopback`.
- `core/include/pedal/da7212.h`: register map, reset signature and PLL divider calculation, host-tested against the datasheet's Table 36.
- `docs/dev/codec-zero.md`: hardware facts, the register sequence, how to run the spike and an empty results table.

None of it has run on hardware. The register sequence comes from the DA7212 datasheet. Raspberry Pi's Linux support runs the board with the codec as I2S clock master, which contradicts the template design's first assumption (Pi as master). The framework's `CDA7212SoundController` (template task group 14) is built only after this change settles the sequence.

## Goals / Non-Goals

**Goals:**
- Run the spike on a Pi Zero 2 WH with a Codec Zero in both clock modes and check the results against `specs/hardware-tests/spec.md`.
- Fix the spike and `da7212.h` where a run shows a step fails.
- Record the final sequence, clock mode and findings in `docs/dev/codec-zero.md`.

**Non-Goals:**
- Writing the framework's sound controller, volume, mute or click suppression.
- Other sample rates, the microphone input, the LINE output, audio quality measurements.

## Decisions

### D1. A separate change instead of open tasks in the template change

The hardware runs depend on bench time and equipment, not on the template's software work. In a separate change they no longer block the template change's progress, and they have their own completion criteria (the `hardware-tests` spec). The template change keeps a dependency: its task group 14 starts only after this change is complete.

- *Alternative: leave tasks 2.4–2.7 in the template change.* Rejected: the template change could not be archived before the bench runs happen, although nothing else in it needs them.

### D2. Test order: identification, then codec-internal path, then I2S

Each step adds one unknown, so a failure points at one cause.

```mermaid
flowchart TD
    P[probe: signature + MCLK] -->|match| CL[codec-loopback, codec-master]
    P -->|no ACK or mismatch| FIX1[check wiring, I2C, signature values]
    CL -->|heard| TC[tone, codec-master]
    CL -->|silent| FIX2[check routing and power-up registers in dump]
    TC -->|clean| TP[tone + pi-loopback, pi-master]
    TC -->|silent or distorted| FIX3[check PLL lock, DAI format, Pi slave mode]
    TP --> REC[record results and final sequence]
    FIX1 --> P
    FIX2 --> CL
    FIX3 --> TC
```

`codec-loopback` exercises the analog path, the ADC and the DAC without I2S data, so a silent result there cannot be an I2S problem. The `tone` test then adds the clock and data path.

### D3. Codec-master is tried first; both modes are recorded

Raspberry Pi's own driver runs the codec as clock master from the 11.2896 MHz MCLK, so that mode is most likely to work. The pi-master mode is still tried, because it would let the Pi's clock define the sample rate exactly. The framework uses the mode that works; if both work, codec-master is preferred, since it matches the reference configuration and the codec PLL runs in its documented normal mode.

### D4. Pass criteria are by ear or with a scope

The spec asks for observable results (tone heard or measured, passthrough at about input level, PLL lock bits) rather than numbers that need an audio analyzer. Quality measurements are a non-goal of this change.

### D5. Fixes flow into the shared header

Wrong register values are corrected in `core/include/pedal/da7212.h`, with `tests/test_da7212.cpp` updated in the same step, not only in the spike. The framework's controller reuses the header, so the verified values carry over without copying.

## Risks / Trade-offs

- [Spike is throwaway code] → Only the header and the documented sequence carry over; the spike is not lint-checked with clang-tidy (no Circle compile database) and is not reused.
- [Subjective listening] → The register dumps and PLL status lines are recorded with every result, so a later reader can check what the codec was actually set to.
- [The datasheet's register defaults may differ from the silicon on the board] → A signature mismatch is logged but does not stop the run (spec: Signature mismatch); the observed defaults are recorded.
- [Charge pump or headphone amplifier start-up clicks] → Out of scope here; the gain ramp bits are set, and click suppression belongs to the template's true-bypass work.
- [No equipment for pi-master verification] → The spec requires at least one working mode; a pi-master result of "not tested" is recorded as such.

## Trade-offs

- Splitting the change costs one more set of planning artifacts and a cross-change dependency, in return for a template change that can complete without bench time.
- Testing both clock modes takes extra runs, but the framework design no longer rests on an unchecked assumption about clock roles.
- Pass criteria by ear keep the bench setup minimal at the cost of precision; precise measurements can follow in a later change if audio quality becomes a requirement.

## Security considerations

- The spike runs bare metal on a bench setup with no network, no USB link and no persistent storage writes; it reads only `cmdline.txt`.
- The SD card folder contains Raspberry Pi firmware pinned and SHA-256 verified through `tools/toolchain.lock`, Circle's `config64.txt` and the spike's `kernel8.img`; no third-party binaries are added.
- Nothing is copied from the GPL-2.0 Linux `da7213` driver or the unlicensed Pi-Codec repository; they serve as references for clock roles and comparison values only, as recorded in `docs/dev/codec-zero.md`.
- Hardware safety: the codec's digital I/O level is set to 2.5–3.6 V to match the Pi's 3.3 V, and the LDO stays off, so the spike does not change the board's supply configuration.

## Migration Plan

1. Remove tasks 2.4–2.7 from `add-pedal-firmware-template`, note the move under its task group 2, and make its task 14.1 and design D7 refer to this change.
2. Run the hardware tests in the order of D2 and record results as they come in.
3. When the spec's requirements are met, archive this change; template task group 14 can start.

Rollback: none needed; the change touches only the spike, the shared header and documentation.

## Open Questions

- Which equipment is available for the runs (scope, USB-to-UART adapter, HDMI display)? This decides whether results are by ear or measured, and whether the log comes over UART or HDMI.
