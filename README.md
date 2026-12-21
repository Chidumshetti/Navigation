# ESP32-C3 Indoor Room Navigation System

This project is an ESP32-C3 indoor navigation prototype that combines:

- Optical room beacon detection with a photodiode
- A configurable floor, room, and route table
- A single physical button for browsing and locking a destination
- PCM voice playback for rooms
- PWM tone playback for left, right, straight, and arrival navigation
- Serial diagnostics over USB at 115200 baud

The room identity comes from the blinking frequency of an optical beacon. The selected destination is locked by the button. When the receiver detects the current room, it looks up a configured route and announces the room plus navigation instructions.

> **Scope of the current implementation**
>
> - Floor and route data are compile-time constants in `include/room_config.h`.
> - There is no Wi-Fi setup page, SD-card configuration, database, or mobile application.
> - `CURRENT_FLOOR_ID` selects which configured floor is active.
> - Room names are PCM audio arrays; the system does not perform text-to-speech.
> - Navigation directions are currently audible PWM tone patterns. The text in `NavigationInstruction::text` is used for logs and is not synthesized into speech.
> - The route is not calculated dynamically. It must have an entry for the detected current-room ID and selected destination-room ID.

---

## Table of contents

1. [System overview](#system-overview)
2. [Architecture](#architecture)
3. [Hardware](#hardware)
4. [Boot and runtime flow](#boot-and-runtime-flow)
5. [Room beacon detection](#room-beacon-detection)
6. [Button behavior](#button-behavior)
7. [Navigation state machine](#navigation-state-machine)
8. [Direction and room audio](#direction-and-room-audio)
9. [Configuration](#configuration)
10. [Source layout](#source-layout)
11. [Build and flash](#build-and-flash)
12. [Serial diagnostics](#serial-diagnostics)
13. [Test environments](#test-environments)
14. [Limitations and safety](#limitations-and-safety)
15. [Known implementation details](#known-implementation-details)

---

## System overview

The system has two main signaling roles:

1. **The optical beacon identifies the current room.**
2. **The ESP32 identifies a destination and gives navigation directions.**

A beacon blinks or modulates light at a room-specific frequency. The photodiode converts the received light into a voltage. The ESP32 continuously samples that voltage with its ADC and uses a 4096-point FFT to find the strongest frequency.

If a measured frequency is close enough to a configured room frequency, the firmware confirms it over two consecutive measurements. The firmware then:

- stores the detected room as the current room;
- announces the room in Browse mode; or
- announces the current room and plays the route directions in Locked mode.

A normal push-button is pulled up and considered pressed when it reads logic low. Short presses cycle destinations or repeat navigation. Long presses select/lock or unlock a destination.

---

## Architecture

```text
                +-------------------+
                |  Room beacon LED  |
                |  modulated light  |
                +---------+---------+
                          |
                          | Frequency-modulated light
                          v
       +------------------+------------------+
       | Reverse-biased photodiode circuit  |
       | GPIO 3: 50 kS/s analog input      |
       +------------------+------------------+
                          |
                          v
       +------------------+------------------+
       | adc_continuous 50 kHz capture     |
       | 4096 samples, Hann window         |
       | FFT, peak search, SNR calculation |
       +------------------+------------------+
                          |
                          v
       +------------------+------------------+
       | Room matching                     |
       | +/-25 percent target-frequency    |
       | Two-confirmation debounce         |
       +----------+-------------+-----------+
                  |             |
                  |             +---------------------------+
                  v                                         v
       +----------+-------------+             +-------------+----------+
       | Browse mode            |             | Locked mode            |
       | Short: next room       |             | Short: repeat route    |
       | Long: first preview,   |             | Long: unlock           |
       |       then lock room   |             |                        |
       +----------+-------------+             +-------------+----------+
                  |                                         |
                  v                                         v
       +------------------------+             +-------------+----------+
       | Room PCM on GPIO 5     |             | Current/target route   |
       | speaker playback       |             | lookup                 |
       +------------------------+             +-------------+----------+
                                                          |
                                                          v
                                             +------------+-----------+
                                             | Direction tone output |
                                             | left / right / straight|
                                             | / arrival             |
                                             +------------------------+
```

### Component responsibilities

| Component | Responsibility |
|---|---|
| `main.cpp` | Main loop, button classification, browse/locked state, beacon confirmation, repeat handling |
| `photodiode_adc.cpp` | ADC setup, continuous capture, FFT, frequency and SNR calculation |
| `room_detection.cpp` | Match measured frequency against configured rooms |
| `room_config.h` | Floors, rooms, routes, directions, active floor |
| `project_config.h` | GPIO pins and timing, ADC/FFT, room tolerance, PWM constants |
| `speaker_output.cpp` | Room PCM playback and navigation-tone playback |
| `clock_output.cpp` | 10 kHz GPIO 4 clock output |
| `room_audio.h` | Embedded 8 kHz unsigned PCM arrays for rooms |
| `optical_result.h` | ADC/FFT result data passed between components |

---

## Hardware

### ESP32-C3 pins

| Signal | ESP32-C3 pin | Configuration |
|---|---:|---|
| Photodiode ADC input | GPIO 3 | ADC channel, 50 kHz continuous conversion |
| Test/clock output | GPIO 4 | 10 kHz 50% PWM |
| Speaker/output | GPIO 5 | 62.5 kHz PWM carrier |
| Navigation button | GPIO 6 | Input, internal pull-up |

`GPIO_NUM_3`, `GPIO_NUM_4`, `GPIO_NUM_5`, and `GPIO_NUM_6` are centralized in `include/project_config.h`.

### Photodiode connection

The receiver is reverse-biased through a 56 kOhm resistor. The junction of the photodiode and resistor is connected to GPIO 3.

```text
+3.3 V
   |
   | cathode
  [Photodiode]
   | anode
   +---------------- GPIO 3
   |
  56 kOhm resistor
   |
  GND
```

Actual polarity and detailed circuit diagnosis are covered in `PHOTODIODE_SPEAKER_GUIDE.html`.

Important points:

- Do not connect GPIO 3 directly to 3.3 V.
- Do not forward-bias the photodiode.
- Keep the GPIO 3, diode, resistor, and GND connections short where possible.
- If a 56 kOhm resistor causes saturation, tune the circuit and thresholds experimentally.

### Speaker connection

The firmware sends PCM voice and navigation tones through the LEDC PWM peripheral on GPIO 5.

The carrier is 62.5 kHz, while the speaker code updates sample duty approximately every 125 microseconds for the 8 kHz room PCM arrays.

#### Speaker circuit using only a resistor and capacitor

For a low-volume passive 8 Ohm speaker, GPIO 5 can be tested through a series resistor and DC-blocking capacitor:

```text
GPIO 5
  |
 [120 Ohm, 1/4 W]          +----------------+
  +------------------------| + 100 uF      | Speaker
                           | DC-blocking   | 8 Ohm
                           | capacitor     |
                           +-----+----------+
                                 |
                                GND
```

The equivalent connection is:

```text
ESP32-C3 GPIO 5 ---- 120 Ohm ---- (+) 100 uF (-) ---- (+) speaker (-) ---- GND
```

For the capacitor:

- use a non-polarized capacitor when possible;
- if using an electrolytic capacitor, connect its positive lead toward GPIO 5 through the resistor;
- use a capacitor voltage rating of at least 10 V;
- a value between 47 uF and 220 uF is suitable for initial testing.

The 120 Ohm resistor limits GPIO current, and the capacitor prevents a DC component from being applied to the speaker coil. This is a direct passive test circuit, not a high-volume driver:

- do not connect an 8 Ohm speaker directly between GPIO 5 and GND;
- do not connect GPIO 5 to 3.3 V;
- do not run the GPIO continuously at full duty for long periods;
- if the speaker is weak or quiet, reduce the resistor value only for testing while monitoring the current and GPIO condition;
- use an external transistor, MOSFET, or audio amplifier for a normal loudspeaker level.

The speaker-only test firmware uses the same 120 Ohm series resistor and 100 uF capacitor idea. The PWM carrier in that test environment is 156.25 kHz.
The speaker-test environment applies `2.0×` software gain at playback time. The gain constants are
`SPEAKER_PCM_GAIN_NUM = 20` and `SPEAKER_PCM_GAIN_DEN = 10` in `tests/speaker_test.cpp`.

#### Increasing the speaker volume

The passive resistor/capacitor circuit is suitable only for a quiet test. For normal audible volume, use a small audio amplifier such as a PAM8403, PAM8302, LM386, or a DAC/I2S amplifier module.

Do not remove the 120 Ohm resistor and connect an 8 Ohm speaker directly to GPIO 5. The ESP32-C3 GPIO can be damaged if the speaker draws too much current.

One simple connection for a PAM8403 or PAM8302 class-D module is:

```text
ESP32-C3 GPIO 5 ---- 1 kOhm ----+---- PAM8403/PAM8302 input +
                                 |
                              10 nF ceramic
                                 |
                                GND

PAM8403/PAM8302 input - ---- GND
PAM8403/PAM8302 GND      ---- ESP32-C3 GND
PAM8403/PAM8302 VCC      ---- 5 V
PAM8403/PAM8302 speaker  ---- 4-8 Ohm speaker
```

Notes:

- Share GND between the ESP32-C3 and amplifier.
- The module can draw current from a 5 V supply, but its audio input must remain within its logic and voltage limits. Use GPIO 5 through the 1 kOhm resistor and do not connect GPIO 5 directly to 5 V.
- Use a separate 5 V supply if the module is rated for 5 V and the USB 5 V supply does not have enough current for the speaker.
- The 10 nF capacitor and 1 kOhm resistor form a passive low-pass/input filtering network, but output quality is limited for voice PCM.
- Set the amplifier gain switch or potentiometer low initially, then increase it gradually.
- For the clearest voice output, use an I2S DAC/amplifier module and update `speaker_output.cpp` to output I2S audio instead of PWM duty-cycle audio.

Software volume is already effectively full-scale in the room PCM playback:

- `SPEAKER_PCM_GAIN` in `include/project_config.h` applies centered software gain to room PCM;
- the normalized MP3 room arrays use 1.0x gain and are clamped to the 0 to 255 PWM range;
- PCM playback fades only the first and last 32 to 128 duty steps;
- navigation tones use a 50% duty cycle on GPIO 5;
- lowering or removing the series resistor alone is not a safe way to make the passive speaker much louder.

### Navigation button

The normal circuit uses the ESP32-C3 internal pull-up and no external pull-up resistor:

```text
GPIO 6 ----[button]---- GND
```

GPIO 6 is configured with `GPIO_PULLUP_ENABLE`. This means:

- released: GPIO 6 reads high;
- pressed: GPIO 6 reads low;
- a normally-open push-button is suitable.

To reduce electrical noise or accidental double detection, an optional 100 nF capacitor can be placed close to the button:

```text
3.3 V
  |
  +---------------- GPIO 6
                    |
                  [Button]
                    |
                   GND

GPIO 6 ----[100 nF ceramic capacitor]---- GND
```

The internal pull-up is already enabled, so a 100 nF capacitor is optional and no 10 kOhm pull-up resistor is required. If GPIO 6 is noisy after the button is wired, add the capacitor across the GPIO and GND as shown. Keep the button lead and capacitor close to the ESP32-C3.

For a button on a different pin, change `NAV_BUTTON_GPIO`.

---

## Boot and runtime flow

### Initialization

The normal firmware entry point is `app_main()` in `src/main.cpp`.

Startup executes in this order:

1. Initialize the 10 kHz GPIO 4 clock.
2. Initialize the GPIO 5 PWM speaker timer and channel.
3. Initialize the continuous ADC and ADC calibration.
4. Initialize GPIO 6 as a pulled-up button input.
5. Precalculate Hann-window and FFT cosine/sine tables.
6. Enter the endless navigation loop.

The 10 kHz clock is initialized even though it is not used by the ESP32 receiver as the room beacon. It can drive an external beacon test LED or a test signal.

### Main loop

Each loop iteration does the following:

1. Read the navigation button.
2. Detect a press/release and classify it as short or long.
3. Capture a 4096-sample ADC frame.
4. Convert samples and run the FFT.
5. Check whether the strongest in-band frequency has enough SNR.
6. Match the frequency to a room.
7. Require two repeated room matches.
8. Store the detected room as current.
9. Announce it or announce the locked-route directions.

The loop does not use a separate RTOS task for navigation. `app_main()` is the main task, and blocking delays are used in capture, button handling, and playback.

---

## Room beacon detection

### Sampling

The ADC runs in continuous mode with these values:

| Parameter | Value |
|---|---:|
| ADC sample frequency | 50 kHz |
| ADC frame storage | 4096 bytes |
| Frame bytes read per request | 1024 bytes |
| FFT size | 4096 |
| Capture length | 4096 samples |
| Capture duration | 81.92 ms |
| ADC width | 12-bit |

The theoretical FFT bin width is:

```text
50,000 Hz / 4096 = 12.207 Hz/bin
```

The receiver searches the frequency range 1500 Hz to 12500 Hz.

### Windowing

Before the FFT, every ADC sample is:

1. Subtracted from the frame average.
2. Multiplied by a Hann window.

Windowing reduces spectral leakage before the 4096-point in-place FFT.

### FFT and peak detection

The FFT produces complex real/imaginary values. Bin power is calculated as:

```text
power = real^2 + imaginary^2
```

The strongest bin within the configured frequency range is the initial peak.

Quadratic interpolation then estimates the fractional frequency peak using the bin below, the peak bin, and the bin above. This improves resolution beyond the 12.207 Hz FFT bin spacing.

### SNR

The firmware:

1. Finds the power of the peak bin.
2. Estimates noise as the median power in the searched bins.
3. Computes:

```text
SNR(dB) = 10 * log10(peak power / median noise power)
```

A frequency is only accepted when `snr_db >= 15 dB`.

### Room matching

Each room has a target frequency. The measured frequency is considered a match if its relative error is no greater than 25 percent:

```text
error = (measured - target) / target
absolute(error) <= 0.25
```

For example, a room at 6800 Hz accepts approximately:

```text
5100 Hz <= measured <= 8500 Hz
```

The smallest matching relative error wins. Adjacent target frequencies are therefore potentially ambiguous if their bands overlap.

### Confirmation and deactivation

The room detector uses two confirmations:

```text
REQUIRED_CONFIRMATIONS = 2
```

- A repeated matching room increments the pending confirmation count.
- A different room resets the count to one.
- An unmatched or noisy reading resets the pending room and count.
- No beacon resets the active room to `-1`.

This means:

- two consecutive valid room matches are required to become active;
- a weak/noisy measurement is ignored;
- the active room is forgotten immediately if no beacon is found.

### Repeat announcements

Once a room is active:

- a newly detected room is announced immediately;
- the same room is re-announced after `REPEAT_ANNOUNCE_US`, set to 4 seconds;
- no announcement is sent repeatedly at the ADC loop speed unless the four-second interval elapsed.

When playing room PCM or route tones, the ADC is stopped and the ADC pool is flushed, then restarted after playback.

---

## Button behavior

The navigation button is configured as active-low.

### Timing

| Classification | Duration |
|---|---:|
| Short press | At least 50 ms and less than 2 seconds |
| Long press | At least 2 seconds |

Anything shorter than 50 ms is ignored.

The button is classified on release, not while it is held. It is not interrupt-based.

### Browse mode

The firmware starts in Browse mode.

The browse destination is initialized to the first room with `floor_id == CURRENT_FLOOR_ID`.

| Action | Result |
|---|---|
| Short press | Announce the next room on the selected floor, wrapping to the first room |
| First long press | Enter target selection and announce the first room |
| Second long press | Lock that browse-room as the destination |
| Long press with no rooms | Log a warning; no destination is locked |

The two-stage long-press behavior exists because `browse_started` tracks whether
the selected room has already been announced before it is locked.

### Locked mode

| Action | Result |
|---|---|
| Short press | Re-announce the current room and repeat the configured route |
| Long press | Unlock navigation and reset browsing to the first room |

A long press in Locked mode never locks another destination directly. It returns to Browse mode.

### Example user flow

```text
Power on
  -> Browse mode
  -> browse_room = first room on the active floor

Short press
  -> next room
  -> room PCM

Hold 2 seconds
  -> enter target selection
  -> announce Room 1

Short press
  -> announce Room 2

Short press
  -> announce Room 3
  -> continue through all rooms

Hold 2 seconds again
  -> lock the selected destination
  -> announce the detected current room
  -> announce the selected destination
  -> play the configured direction route

Short press while locked
  -> repeat current position and route

Walk and beacon
  -> current room updates
  -> route announces

Long press while locked
  -> unlock
  -> browse mode
```

---

## Navigation state machine

The implementation uses `NavigationState::Browse` and `NavigationState::Locked`.

```text
+----------+
|  BROWSE  |
+----+-----+
     |
     | short press
     v
+------------------+
| Next current floor |
| destination; play  |
| room PCM           |
+----------+---------+
           |
           | first long press
           v
      preview room
           |
           | second long press
           v
+----------+
|  LOCKED  |
+----+-----+
     |
     | detected beacon
     v
+----------------------+
| Find current -> target|
| route; play route tones|
+----------+-----------+
           |
           | short press
           v
     repeat route
           |
           | long press
           v
+----------+
|  BROWSE  |
+----------+
```

The transition back to Browse also clears:

- `locked_room`
- `current_room`
- browse preview state
- and resets `browse_room` to the first configured room on the active floor

---

## Direction and room audio

### Room PCM

`RoomConfig` contains:

```cpp
int id;
int floor_id;
const char *name;
double target_hz;
const uint8_t *audio_pcm;
size_t audio_len;
```

Each room points to an array in `room_audio.h`.

`room_audio.h` contains unsigned 8-bit PCM data:

- sample rate: 8000 Hz
- sample center: 128
- sample value range: 0 to 255

The room audio arrays were generated from these source files:

- `audio/room1.mp3`
- `audio/room2.mp3`
- `audio/room3.mp3`
- `audio/Room4.mp3`

Each MP3 was decoded as mono, resampled to 8000 Hz, normalized, and converted to
unsigned 8-bit midpoint PCM.

Playback:

1. Stop the ADC to prevent PWM/speaker load from interfering with detection.
2. Fade the PWM duty from 0 to 128.
3. Write every PCM sample at the 8 kHz sample period.
4. Fade duty back to zero.
5. Restart the ADC.

The name text such as `"Room 1"` is used for serial logs only. It is not converted into spoken words.

### Navigation tone patterns

`speaker_announce_direction()` plays audible PWM tone patterns. The `text` argument is logged but not spoken.

| Direction | Frequency | Pulses | Pulse length |
|---|---:|---:|---:|
| Left | 700 Hz | 2 | 160 ms |
| Right | 1100 Hz | 2 | 160 ms |
| Straight | 900 Hz | 3 | 120 ms |
| Arrive | 1300 Hz | 2 | 260 ms |

After each pulse, the firmware leaves the speaker silent for 100 ms.

When navigation is locked, the system first plays the current room PCM, then each route instruction tone in sequence.

For blind or low-vision use, these tones need to be learned or paired with separate recorded speech. The current direction text is not currently audible words.

---

## Configuration

All current configuration is compile-time configuration. Rebuild and reflash after changing it.

### Change the active floor

In `include/room_config.h`:

```cpp
static constexpr int CURRENT_FLOOR_ID = 1;
```

Set this to the floor ID used in `ROOMS`, `FLOORS`, and `NAVIGATION_ROUTES`.

### Add or change a floor

Add a `FloorConfig`:

```cpp
static constexpr FloorConfig FLOORS[] = {
    {1, "Ground Floor"},
    {2, "First Floor"},
};
```

Changing `FLOORS` does not automatically switch the active floor. Set `CURRENT_FLOOR_ID` separately.

### Add or change a room

Add or update an entry in `ROOMS`:

```cpp
{5, 2, "Room 5", 7200.0, ROOM5_PCM, ROOM5_PCM_LEN},
```

Fields:

| Field | Meaning |
|---|---|
| `id` | Unique room identifier used in routes |
| `floor_id` | Floor that contains the room |
| `name` | Name used in logs |
| `target_hz` | Beacon frequency in Hz |
| `audio_pcm` | PCM array for the room |
| `audio_len` | Size of the PCM array in bytes |

Before adding a new room:

1. Create an `ROOMx_PCM` array and `ROOMx_PCM_LEN`.
2. Add the room to `ROOMS`.
3. Define routes that reference its ID.
4. Measure the actual beacon frequency with the firmware or a spectrum tool.
5. Verify that no room-frequency bands overlap enough to cause ambiguity.

### Add a route

Routes are directed pairs:

```cpp
static constexpr NavigationInstruction ROUTE_1_TO_2[] = {
    {NavigationDirection::Straight, "Go straight"},
    {NavigationDirection::Left, "Turn left"},
    {NavigationDirection::Arrive, "Destination ahead"},
};

static constexpr NavigationRoute NAVIGATION_ROUTES[] = {
    {1, 1, 2, 3, ROUTE_1_TO_2},
};
```

The fields are:

| Field | Meaning |
|---|---|
| `floor_id` | Floor containing the route |
| `from_room_id` | Detected/current room |
| `to_room_id` | Locked destination room |
| `instruction_count` | Number of route instructions |
| `instructions` | Pointer to instruction array |

A separate entry is required for each direction if both directions differ:

```cpp
{1, 1, 2, 3, ROUTE_1_TO_2},
{1, 2, 1, 3, ROUTE_2_TO_1},
```

If no route exists, the firmware logs that no route is configured and falls back to a straight tone pattern.

### Customize thresholds

Key values are in `include/project_config.h`:

| Constant | Default | Purpose |
|---|---:|---|
| `NAV_BUTTON_SHORT_PRESS_US` | 50,000 us | Minimum short-press duration |
| `NAV_BUTTON_LONG_PRESS_US` | 2,000,000 us | Minimum long-press duration |
| `ADC_SAMPLE_FREQ_HZ` | 50,000 Hz | ADC sample rate |
| `FFT_N` | 4096 | FFT size |
| `REQUIRED_CONFIRMATIONS` | 2 | Consecutive room detections |
| `MIN_SNR_DB` | 15 dB | Minimum beacon quality |
| `MIN_BEACON_FREQ_HZ` | 1500 Hz | FFT search lower bound |
| `MAX_BEACON_FREQ_HZ` | 12500 Hz | FFT search upper bound |
| `REPEAT_ANNOUNCE_US` | 4,000,000 us | Repeat interval |
| `MAX_FREQ_ERROR_RATIO` | 0.25 | Room matching tolerance |

---

## Source layout

```text
Navigation/
|-- CMakeLists.txt
|-- platformio.ini
|-- partitions_speaker_test.csv
|-- sdkconfig.defaults
|-- PHOTODIODE_SPEAKER_GUIDE.html
|-- include/
|   |-- clock_output.h
|   |-- optical_result.h
|   |-- photodiode_adc.h
|   |-- project_config.h
|   |-- room_audio.h
|   |-- room_config.h
|   `-- speaker_output.h
|-- src/
|   |-- clock_output.cpp
|   |-- main.cpp
|   |-- photodiode_adc.cpp
|   |-- room_detection.cpp
|   `-- speaker_output.cpp
`-- tests/
    |-- sense_sweep.cpp
    |-- speaker_test.cpp
    `-- include/
```

### Important source details

- `main.cpp` is excluded from the normal app build for `SPEAKER_TEST` and `SENSE_SWEEP`.
- `src/CMakeLists.txt` registers `main.cpp`, the implementation files, and both test source files.
- `room_detection.cpp` iterates over `ROOMS` and uses the smallest relative frequency error.
- `speaker_output.cpp` stops the ADC before playback and restarts it afterward.

---

## Build and flash

### Requirements

- Windows
- PlatformIO or VS Code with PlatformIO
- ESP32-C3 board
- USB data cable
- COM port matching `platformio.ini`

The repository currently defines COM3:

```ini
upload_port = COM3
monitor_port = COM3
```

Change these values if the ESP32-C3 appears on another COM port.

### Build

Using the PlatformIO executable:

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e esp32-c3
```

Using a PlatformIO installation that is on `PATH`:

```powershell
pio run -e esp32-c3
```

### Upload

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e esp32-c3 -t upload
```

### Serial monitor

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" device monitor -b 115200 -p COM3
```

The baud is also configured in `platformio.ini`:

```ini
monitor_speed = 115200
```

---

## Serial diagnostics

The log tag is `LIGHT_ROOM_SYS`.

### Startup

```text
Photodiode ADC on GPIO 3 | 10 kHz clock on GPIO 4 | Speaker on GPIO 5
Room tolerance: +/-25%
Floor navigation ready on floor 1
```

### Light measurement

Every second, the firmware logs average voltage, current estimate, peak frequency, ripple, and SNR.

```text
Light: raw 412 | 318 mV | ~5.7 uA DC | noise p-p 6 |
PEAK 6800.2 Hz, ripple 12.4 counts (~0.177 uA p-p), SNR 18.2 dB <- SIGNAL
```

### Beacon matching

```text
Beacon: 6801.2 Hz (ripple=20 counts) -> Room 1
(target 6800 Hz, error +0.0%) [1/2]
```

The `[1/2]` notation is the confirmation counter.

### Navigation

```text
Locked destination: Room 2
Navigation -> Go straight
Navigation -> Turn left
Navigation -> Destination ahead
```

The navigation text only appears in logs; it does not imply that text-to-speech is active.

### Warnings

| Log | Meaning |
|---|---|
| `outside all +/-25% room bands` | Frequency was valid enough but did not match a room band |
| `ADC calibration unavailable` | Approximate mV conversion will be used |
| `GPIO 3 is ~2700 mV ... BACKWARDS` | Sensor may be forward-biased |
| `GPIO 3 is ~0 V` | Sensor may be dark, disconnected, or IR-only |
| `No configured route ...` | A route entry is missing |

---

## Test environments

`platformio.ini` contains four environments:

### Normal firmware

```text
esp32-c3
```

Build and upload:

```powershell
pio run -e esp32-c3 -t upload
```

### Speaker test

```text
speaker-test
```

Build flag:

```text
DSPEAKER_TEST
```

Run:

```powershell
pio run -e speaker-test -t upload -t monitor
```

This environment uses `tests/speaker_test.cpp` and the speaker-only partition file.

### Sense sweep

```text
sense-sweep
```

Build flag:

```text
DSENSE_SWEEP
```

Run:

```powershell
pio run -e sense-sweep -t upload
```

This environment is intended for photodiode sensitivity measurements.

### Button test

```text
button-test
```

Build flag:

```text
DBUTTON_TEST
```

Wiring:

```text
ESP32-C3 GPIO 6 ---- normally-open push button ---- GND
```

Build, flash, and monitor:

```powershell
pio run -e button-test -t upload -t monitor
```

Or use `button_test.bat`. The test shows the GPIO state and reports each press as short,
long, or too short. The configured thresholds are 50 ms for a short press and 2 seconds
for a long press.

---

## Limitations and safety

### No text-to-speech

The firmware is not a speech synthesizer. It plays pre-recorded room PCM files and electronic direction tones.

Before public or accessibility use, add:

- clearly recorded spoken room names;
- recorded spoken left/right/straight instructions;
- an arrival announcement;
- low-battery feedback;
- uncertain-location feedback;
- volume and output-level controls.

### No heading or position tracking

A beacon identifies the current room. It does not know:

- where the person is facing;
- how far they have walked;
- whether they are in a doorway;
- whether they reached the next decision point;
- whether they are walking in the correct corridor direction.

Directions should therefore be validated on the floor by navigation design and route testing.

### Static route model

The implementation has no shortest-path algorithm and no graph. `NAVIGATION_ROUTES` stores explicit directed instructions.

Changing only `ROOMS` does not create route instructions.

### Optical constraints

The beacon can be affected by:

- sunlight;
- fluorescent flicker;
- shadows;
- competing frequencies;
- diode orientation;
- resistor choice;
- room-beacon distance;
- obstruction of the photodiode;
- incorrect target frequency.

### Approximate transmitter distance

After confirming a room beacon, the firmware estimates coarse transmitter distance from
`r.raw_avg`. This is an approximate signal-strength measurement, not a calibrated
ranging sensor. Distance may change with LED brightness, viewing angle, cover, sunlight,
and photodiode orientation.

| Approximate distance | Raw ADC threshold | Speaker indication |
|---|---:|---|
| Very near | `>= 180` | 1.5 kHz, 4 pulses |
| Near | `>= 140` | 1.2 kHz, 3 pulses |
| Medium | `>= 100` | 900 Hz, 2 pulses |
| Far | `< 100` | 700 Hz, 1 pulse |

The initial approximate labels are:

- Very near: less than 25 cm
- Near: 25-50 cm
- Medium: 50-100 cm
- Far: more than 100 cm

For actual room calibration, move the transmitter to each of these distances and record
the stable `Light: raw` values. Update `DISTANCE_VERY_NEAR_RAW`,
`DISTANCE_NEAR_RAW`, and `DISTANCE_MEDIUM_RAW` in `include/project_config.h`.

### ADC and speaker interaction

Speaker playback calls `photodiode_adc_stop()` and `photodiode_adc_start()`. The ADC pool is flushed on stop. This avoids speaker periods corrupting the active capture, but it interrupts detection while audio plays.

### Accessibility

The current tones are not spoken directions. A blind user should not be expected to infer navigation from raw frequency tones or serial logs alone.

Record dedicated audio prompts and add confirmation tones before relying on this system for real wayfinding.

---

## Known implementation details

These details describe the firmware as implemented and should be preserved unless intentionally changed.

1. `find_room_by_id()` exists in `main.cpp` but is not used by the navigation route lookup.
2. The first 2-second Browse long press enters target selection and previews the first room. The next 2-second long press locks the selected room.
3. Short press in Browse mode advances and immediately plays PCM.
4. Short press in Locked mode calls `announce_navigation()`.
5. Locked navigation starts with the current room PCM.
6. If no route is found, the firmware announces a straight tone with a logged fallback.
7. The beacon loop resets `active_room_id` when a beacon disappears.
8. The locked room is not validated against `CURRENT_FLOOR_ID` when set by the browse list; browse rooms are already floor-filtered.
9. The route lookup uses exact room IDs and exact `floor_id`.
10. The room-detection bandwidth is fixed at +/-25 percent of target frequencies.
11. `NavigationInstruction::text` has no speech output and exists for logging and future text-to-speech.
12. The 10 kHz clock is an actual 50% PWM output on GPIO 4.
13. The speaker uses a 62.5 kHz carrier with 8-bit duty resolution.

