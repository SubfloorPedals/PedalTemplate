# Writing an effect

This guide shows how to turn the template into your own pedal: a settings
struct, the audio processing, the pin assignment, controls, an optional
display, and how presets use your settings. The framework does the rest:
- startup;
- true bypass;
- storage;
- USB;
- updates.

The reference is the passthrough effect in
[`effects/passthrough/`](../../effects/passthrough/). The API lives in
[`core/include/pedal/effect.h`](../../core/include/pedal/effect.h) and
[`hardware.h`](../../core/include/pedal/hardware.h); the design behind it is
D8 in `openspec/changes/add-pedal-firmware-template/design.md`.

## The shape of an effect

One build holds exactly one effect. An effect is a class that:
- derives from `pedal::Effect<Settings>`;
- declares its hardware and a device ID as `static constexpr` members;
- is registered once with `PEDAL_REGISTER_EFFECT`.

```cpp
// effects/tremolo/tremolo_effect.h
#pragma once

#include <pedal/effect.h>
#include <pedal/hardware.h>

struct TremoloSettings {
    static constexpr unsigned schema = 1;  // raise it when the members change

    float depth = 0.5F;
    float rateHz = 4.0F;
};

class TremoloEffect final : public pedal::Effect<TremoloSettings> {
public:
    static constexpr std::string_view kName = "tremolo";   // optional, shown to the app
    static constexpr std::string_view kVersion = "1.0.0";  // optional

    static constexpr pedal::Hardware kHardware{
        .relay = pedal::Gpio{.number = 17},
        .footswitch = pedal::Gpio{.number = 5},
        .statusLed = pedal::Gpio{.number = 22},
        .controls = {pedal::EncoderControl("rate", "Rate", pedal::Gpio{.number = 6},
                                           pedal::Gpio{.number = 12},
                                           {.minimum = 0.5F, .maximum = 10.0F, .step = 0.1F},
                                           4.0F)},
        .adc = {},
        .display = {},
    };
    static constexpr pedal::DeviceId kDeviceId{.vendor = 0x00000000, .deviceType = 0x00000002};
    static constexpr std::size_t kRate = pedal::ControlIndex(kHardware, "rate");

    void Process(pedal::AudioBlock& block, const pedal::ControlValues& controls) noexcept override;

private:
    float m_Phase = 0.0F;
};
```

```cpp
// effects/tremolo/registration.cpp
#include <pedal/effect_registration.h>

#include "tremolo_effect.h"

PEDAL_REGISTER_EFFECT(TremoloEffect);
```

Build it with `make app EFFECT=tremolo` and `make image EFFECT=tremolo`.

To start, copy `effects/passthrough/` to `effects/<name>/`, then:
1. Rename the classes.
2. Pick a device ID.
3. Adapt the pins.
4. Replace the settings and `Process`.

Source file names must be unique across `framework/`, `core/src/` and your
effect directory, because all objects land in one build directory. The build
fails with a message when two collide.

## Where your code runs

| Hook | Core | When | Rules |
|---|---|---|---|
| `Init(settings, context)` | 0 | Once, after the stored settings were handed over, before audio starts | May allocate. Return false to keep the pedal in bypass |
| `OnSettings(settings)` | 1 | At a block boundary, when new settings arrived | Real time |
| `Process(block, controls)` | 1 | Once per block (64 frames at 48 kHz, about 1.3 ms) | Real time |
| `Render(canvas, controls)` | 2 | At the display's frame rate, only with a declared display, after `Init` | No allocation, no I/O of its own |
| `Migrate(fromSchema, json)` | 0 | At startup, for stored settings with an older schema | May allocate |

**Real time** means no heap allocation, no locks, no I/O, no logging and no
blocking. The framework enforces none of this. If `Process` misses its
deadline, the result is a dropout, and a stalled core 1 drops the relay to
bypass. Prepare buffers in `Init` or as members (`std::array`), and keep state
that other cores read in `std::atomic`s.

Firmware code is built without exceptions and RTTI. Report errors through
return values: `bool`, `std::optional`, `std::expected` or an `enum class`
([development guidelines](development_guidelines.md)).

## Audio

```cpp
void TremoloEffect::Process(pedal::AudioBlock& block,
                            const pedal::ControlValues& controls) noexcept {
    const float depth = LiveSettings().depth;
    const float rate = controls.Value(kRate);
    for (std::size_t frame = 0; frame < block.frames; ++frame) {
        // Sine and NextPhase are the effect's own helpers.
        const float gain = 1.0F - depth * 0.5F * (1.0F + Sine(m_Phase));
        m_Phase = NextPhase(m_Phase, rate);
        for (std::size_t channel = 0; channel < block.in.size(); ++channel) {
            block.out.at(channel)[frame] = block.in.at(channel)[frame] * gain;
        }
    }
}
```

`AudioBlock` (`audio_block.h`) has these fields:
- `in` and `out`: two channels each (0 = left, 1 = right), 32-bit float in
  −1.0 to 1.0;
- `frames`: the number of frames in the block.

The output starts silent. The Codec Zero's AUX input is stereo; a mono guitar
signal arrives on whichever channels the jack connects.

The sample rate, block size and queue depth are build-time settings in
[`audio_config.h`](../../core/include/pedal/audio_config.h). `Init` gets them
in `EffectContext`.

The framework wraps your output in a 5 ms fade for the bypass switch. Don't
add one of your own.

## Settings

The settings struct is your effect's persistent state: what the companion
app edits and what a preset stores.

```cpp
struct TremoloSettings {
    static constexpr unsigned schema = 1;
    float depth = 0.5F;
    float rateHz = 4.0F;
    std::array<float, 2> pan{0.5F, 0.5F};
};
```

- **Serialization.** Glaze reflects the struct: every member becomes a JSON
  key with the member's name, and you write no serialization code. Use
  `glz::meta` only to rename keys or describe enums.
- **Linkage.** Glaze reflects only types with linkage. Keep the struct out of
  the unnamed namespace.
- **Fixed size.** Prefer numbers, enums and `std::array`. Applying settings
  then never allocates on the audio core. A `std::string` or `std::vector`
  member works, but its copy may allocate on core 1.
- **Defaults** come from the member initializers. Reading is tolerant: a
  missing key keeps its default, and an unknown key is ignored.
- **`schema`** is your settings version. It is stored with every effect
  section. Raise it whenever you change the members.

```mermaid
flowchart TB
    SD[(settings on the SD card)] -->|startup, Migrate| C0[Core 0]
    APP[Companion app / preset selection] -->|USB| C0
    C0 -->|"publish (triple buffer)"| TB[Settings slots]
    TB -->|next block| C1["Core 1: OnSettings, Process (LiveSettings)"]
    C0 -->|coalesced save| SD
```

How settings reach the effect:
- **`Init`** gets the settings loaded from the SD card, or the defaults.
- **Later changes** come from the companion app or a preset selection. Core 0
  reads them into a free slot of a triple buffer. Core 1 picks them up at the
  next block and calls `OnSettings`; `Process` reads them with
  `LiveSettings()`. Nothing is locked or copied on the audio core.

### Changing the settings type

Stored documents outlive firmware versions: settings on the card and in every
preset. When you change the struct:

1. Raise `schema`.
2. If an older section cannot simply be read tolerantly (a renamed key, a
   changed unit), override `Migrate`:

```cpp
// Schema 1 called the depth "amount".
bool Migrate(unsigned fromSchema, std::string& effectJson) override {
    if (fromSchema == 1) {
        if (const auto at = effectJson.find("\"amount\""); at != std::string::npos) {
            effectJson.replace(at, 8, "\"depth\"");
        }
        return true;
    }
    return fromSchema == Settings::schema;
}
```

How migration runs:
- **What runs.** `Migrate` runs at startup, on core 0, for the live section
  and for every preset whose schema is older.
- **On success** the framework stamps the new schema and saves the document.
- **On refusal** (`false`) the section stays as it was and is read
  tolerantly.
- **Newer sections** (after a rollback to older firmware) are never touched.

During the trial after a firmware update, migrated settings are not saved
until the new firmware has confirmed itself. A rollback therefore finds the
card as the old firmware left it.

## Pin assignment

`kHardware` is the complete pin assignment of the pedal. The framework reads
it before any of your code runs; the relay pin is driven low as the very
first startup step.

| Field | Meaning |
|---|---|
| `relay` | Drives the bypass relay; high = effect engaged. Must be GPIO 9–27 (pull-down at reset) |
| `footswitch` | Momentary switch to ground |
| `statusLed` | Optional LED, high = on |
| `controls` | Up to 16 controls (below) |
| `adc` | Optional MCP3008 on SPI0: `pedal::Mcp3008Bus{.chipSelect = pedal::kSpi0Ce0, .clockHz = pedal::kMcp3008DefaultClockHz}` |
| `display` | Optional display (below) |

The default pins (passthrough) are relay 17, footswitch 5, LED 22, and the
MCP3008 on CE0 (GPIO 8). Wiring: [README](../../README.md#wiring).

### Build-time checks

`PEDAL_REGISTER_EFFECT` validates `kHardware` at compile time
(`hardware_check.h`). A mistake fails the build with a message, and the
compiler's note on `pedal::ReportHardware<...>` names the GPIO and both of
its users. Each message below starts with `kHardware:`.

| Message | Cause |
|---|---|
| a GPIO above 27 | Not on the header |
| the relay must be on BCM GPIO 9 to 27 | Those reset to pull-down, so the relay stays off while booting |
| a GPIO the Codec Zero uses | GPIO 0–3, 18–21, 23, 24, 27 |
| a GPIO of the log UART | GPIO 14/15 belong to the framework |
| a GPIO of SPI0 | GPIO 7–11 while an MCP3008 or SPI display is declared |
| a GPIO is used twice | Two users of one pin |
| an SPI chip select must be CE0 (GPIO 8) or CE1 (GPIO 7) | |
| a control without an id / two controls with one id | |
| a control's pins or MCP3008 channel do not fit its type | e.g. an encoder without pin B |
| a potentiometer needs an MCP3008 (.adc) | |
| MCP3008 channels are 0 to 7 / two potentiometers on one MCP3008 channel | |
| a control's range needs minimum < maximum, step >= 0 and the default inside | |
| only an SPI display has a chip select | |
| a display renders at 1 to 30 fps | |
| the framework has no driver for this display | Only an SSD1306 on I2C, 128x64 or 128x32 |

Other mistakes also stop the build:
- **No registration** fails to link: undefined `pedal::kRegisteredEffect`.
- **Two registrations** fail to compile, or to link when they are in two
  sources.
- **A missing `kHardware` or `kDeviceId`** fails with a message that names
  it.

## Controls

Controls are declared in `kHardware.controls` with three builders.

```cpp
.controls = {
    pedal::SwitchControl("boost", "Boost", pedal::Gpio{.number = 13}),
    pedal::SwitchControl("mode", "Mode", pedal::Gpio{.number = 16}, pedal::SwitchMode::Level),
    pedal::EncoderControl("rate", "Rate", pedal::Gpio{.number = 6}, pedal::Gpio{.number = 12},
                          {.minimum = 0.5F, .maximum = 10.0F, .step = 0.1F}, 4.0F),
    pedal::PotentiometerControl("depth", "Depth", 0, {.minimum = 0.0F, .maximum = 1.0F}, 0.5F),
},
```

**Switch** (`SwitchControl(id, name, pin, mode, onByDefault)`): a contact to
ground with a value of 0 or 1. It has two modes:
- `SwitchMode::Toggle` (default): for a momentary push button. Each press
  flips the value; the value is saved and restored at power-on.
- `SwitchMode::Level`: for a latching switch. The value is 1 while the switch
  is closed, and the contact decides at power-on.

**Encoder** (`EncoderControl(id, name, pinA, pinB, range, default,
transitionsPerDetent)`): a rotary encoder with both contacts to ground.
- Each detent moves the value by `step`.
- The value is clamped to the range and saved.
- Use 4 transitions per detent (the default, EC11 type) or 2 for half-step
  encoders.

**Potentiometer** (`PotentiometerControl(id, name, channel, range,
default)`): an MCP3008 channel.
- It is filtered and mapped to the range, so both end stops give exactly the
  minimum and the maximum.
- **Pickup rule.** After power-on or a preset selection, a pot keeps the
  stored value until the knob is actually moved. Selecting a preset never
  jumps to where the knob happens to sit.

**Ranges** (`pedal::ValueRange`) have three fields:
- `minimum` and `maximum`;
- `step`: above 0, values lie on `minimum + k * step`; 0 means continuous.

The maximum always stays reachable.

### Reading and storing controls

- **Ids.** The `id` is the stable key in the settings, in presets and on the
  USB link. Don't rename it once pedals are in use. The `name` is for display.
- **Reading.** `Process` and `Render` read controls through
  `controls.Value(index)`. Get the index at compile time with
  `pedal::ControlIndex(kHardware, "id")`; an unknown id fails the build.
- **Sampling.** Core 0 samples the controls (switches and encoders at 1 kHz,
  pots at 200 Hz) and publishes each value as a lock-free atomic. Values of
  different controls are independent.
- **Storage.** The framework stores control values on its own, in the
  `framework.controls` section of the settings, not in your settings struct.

The difference between a control and a setting:
- **A control** is a knob or switch on the pedal.
- **A setting** is what only the companion app changes.

Both are saved, and both are part of a preset.

## Display

Declare a display and override `Render`:

```cpp
static constexpr pedal::Hardware kHardware{
    // ...
    .display = pedal::DisplayConfig{.maxFps = 20},  // SSD1306, 128x64, I2C 0x3C
};

void Render(pedal::Canvas& canvas, const pedal::ControlValues& controls) override {
    canvas.Clear(pedal::kBlack);
    canvas.Text({.x = 0, .y = 0}, "Rate", pedal::kWhite);
    const int width = static_cast<int>(controls.Value(kRate) / 10.0F * 120.0F);
    canvas.FrameRect({.x = 0, .y = 12, .width = 122, .height = 10}, pedal::kWhite);
    canvas.FillRect({.x = 1, .y = 13, .width = width, .height = 8}, pedal::kWhite);
}
```

`DisplayConfig` takes these fields:
- `model`: `DisplayModel::Ssd1306`;
- `width` and `height`: 128x64 by default, or 128x32;
- `bus`: I2C;
- `i2cAddress`: default 0x3C;
- `maxFps`: 1 to 30.

The SSD1306 is on the HAT's I2C pins, which it shares with the codec. The
framework serializes the bus, so you never touch I2C yourself.

The `Canvas` ([`canvas.h`](../../core/include/pedal/canvas.h)) provides:
- `Dimensions()` and `Format()`;
- `Clear`, `SetPixel` and `Pixel`;
- `Line`, `FrameRect`, `FillRect`;
- `Text`, with a built-in 5x7 font in 6x8 cells (`pedal::TextWidth`
  measures a string).

Colors are RGB565 (`pedal::Rgb(r, g, b)`, `kBlack`, `kWhite`); on the 1-bit
SSD1306 any color but black lights a pixel. Everything clips at the edges.
The canvas keeps its pixels from frame to frame.

**Pushing frames.** After `Render` returns, the framework pushes only the rows
that changed. It does so on core 2, so even a slow display never costs an
audio block.

What `Render` may use:
- **Allowed:** the control values, and state your effect publishes through
  `std::atomic`s (for example a level meter written by `Process`).
- **Not allowed:** `LiveSettings()`. Those belong to core 1.
- **Order:** `Render` is first called after `Init` succeeded.

**Status screens.** The framework takes the display over for its own screens:
- "Updating" with progress during a firmware update;
- "Audio fault / Bypassed" when the audio path failed.

Your frame returns when they end, on a cleared canvas.

**Cost.** The display code is linked into `app.bin` only when `kHardware`
declares a display, so a pedal without one pays nothing. A display that does
not answer at startup is logged, and the pedal runs without it.

## Device ID and name

`kDeviceId` identifies the kind of pedal to the companion app, independently
of USB IDs. It is a 64-bit value: the upper 32 bits are the vendor, the lower
32 bits the device type.
- **Vendor 0** is for development builds.
- **Shipping.** Pick a vendor value of your own, and a distinct device type
  for each pedal model.

The optional `kName` and `kVersion` appear in the device information and as
the USB product name.

## Presets

A preset is a named snapshot of the control values plus your effect's
settings section. The companion app manages presets over USB; the pedal has no
preset UI of its own.

How your settings type is involved:
- **Storage.** Every preset stores its own copy of your settings, as JSON with
  its own `schema`.
- **Selection.** Selecting a preset hands its settings to your effect exactly
  like an edit from the app. `OnSettings` runs at the next block boundary.
  Encoders and toggles jump to the preset's values; pots follow the pickup
  rule.
- **Migration.** Presets go through `Migrate` like the live settings, each
  from its own schema. Raising `schema` and handling old versions in
  `Migrate` keeps every stored preset loadable.
- **Validation.** A preset saved from the app is checked against your
  settings type before it is stored, exactly like a settings write.
- **Size.** The settings document, presets included, is capped at 64 KiB, and
  there are at most 32 presets. A large settings struct leaves less room for
  presets.

## Testing on the host

Effect code that does not touch Circle compiles on the host. The host tests
can include your header as `<tremolo/tremolo_effect.h>`: `effects/` is on the
test include path. Add `tests/test_tremolo.cpp` with doctest cases, in the way
[`tests/test_passthrough.cpp`](../../tests/test_passthrough.cpp) does:
- construct the effect;
- call `Start` with an `EffectContext` that points at a `ControlValues`;
- feed `ProcessAudio` a block, and check the output.

Then run:

```sh
make test      # unit tests, sanitizers, negative compile tests
make lint      # clang-format and clang-tidy
make app EFFECT=tremolo
```

## Checklist

- [ ] Settings struct with `schema`, fixed-size members, outside the unnamed namespace
- [ ] `kHardware` matches the wiring; the build accepts it
- [ ] `kDeviceId` with your vendor value; `kName` and `kVersion`
- [ ] `Process` free of allocation, locks and I/O
- [ ] `schema` raised and `Migrate` written for every change to the settings struct
- [ ] Control ids stable across firmware versions
- [ ] Host tests for the processing
- [ ] Before you ship binaries: [licensing](licensing.md) and your own USB product ID
