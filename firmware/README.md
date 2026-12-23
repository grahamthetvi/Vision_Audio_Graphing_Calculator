# ESP32-S3 Firmware (ESP-IDF)

Numerical talking / audio graphing calculator firmware.

**This tree is independent of the website** in the repository root (`index.html`, `app.js`, etc.). The web app continues to ship on GitHub Pages; firmware does not replace it.

## Policy: No CAS

This product is a **numerical** graphing calculator (like a classic TI-84 style device), **not** a Computer Algebra System. There is no symbolic simplify/factor/expand. Expression evaluation uses **TinyExpr** plus the numerical solvers ported from the JS blueprint.

## Hardware (locked for v1)

| Role | Part |
|---|---|
| MCU | ESP32-S3 (PSRAM recommended) |
| Display | ST7789V 240×320 SPI TFT (landscape 320×240) |
| Audio | MAX98357A I2S + 3W 8Ω mono speaker (amp VIN from the shield's 5V) |
| TTS | DFRobot Gravity UART (primary) |
| Input | Number pad matrix + optional Trace/Hear/Mute/Mode buttons |
| Power | Single-18650 "Battery Shield V3" (diymore): micro-USB charging, built-in 5V boost |

Pin map: [`boards/board.h`](boards/board.h). If you wire something differently, change it there.

## Wiring

Every module's GND must connect to the same ground as the ESP32 and the battery shield.

### Power

| From | To |
|---|---|
| Shield 5V | ESP32 board **5V** (or VIN) pin |
| Shield 5V | MAX98357A VIN |
| Shield GND | ESP32 GND, and the common ground for all modules |
| ESP32 3V3 | Display VCC, Gravity TTS VCC |
| Shield 3V | Leave unconnected |

- **Never put 5V on the ESP32 3V3 pin or any GPIO.** Do not join the shield's 3V output to the ESP32's 3V3 pin; that ties two regulators together.
- Power the TTS module from 3V3 so its data pin cannot exceed what the ESP32 accepts.
- **Use one 5V source at a time.** Disconnect the shield's 5V wire before plugging the ESP32 into a computer.
- **Off switch:** the shield's slide switch is documented only as controlling the USB-A socket. With the switch off, measure the 5V pads. If they still read 5V, add a switch in the 5V wire or take power from the USB-A socket.
- **Battery polarity:** assume there is no reverse protection. Match + and - to the marks on the shield, and confirm with a meter at the holder contacts. A backwards cell can destroy the board and overheat. Use a protected cell from a known brand that fits the holder.
- If there is no output after inserting a cell, plug in the micro-USB charger briefly to wake the protection circuit.

### Signals

| Module pin | ESP32-S3 GPIO |
|---|---|
| Display SDA / MOSI | 11 |
| Display SCL / SCLK | 12 |
| Display CS | 10 |
| Display DC / RS | 13 |
| Display RST | 14 |
| Display BL / LED | 21 (module must have its own backlight transistor or resistor) |
| MAX98357A BCLK | 17 |
| MAX98357A LRC | 18 |
| MAX98357A DIN | 16 |
| MAX98357A SD, GAIN | Leave unconnected on common breakout boards |
| Speaker | Amp + and - only; **never** connect either speaker wire to GND |
| Gravity TTS C/R, sometimes printed C/T (module RX) | 41 |
| Gravity TTS D/T (module TX) | 42 |
| Gravity TTS selector switch | Set to **UART** |
| Keypad rows 1-4 | 1, 2, 3, 4 |
| Keypad columns 1-4 | 5, 6, 7, 8 |
| Trace button | 9 to GND |
| Hear button | 15 to GND |
| Mute button | 38 to GND |
| Mode button | 39 to GND |

GPIO 43/44 are deliberately unused: they are the USB flashing and log port.
At startup the log warns if the TTS module does not answer, which usually means the switch or the two data wires are wrong.

### Cheaper TTS alternatives (documentation)

- XFS5152CE / SYN6288-class UART modules (lower cost; English often weaker)
- DFPlayer Mini + pre-recorded clips (not true TTS)
- On-device software TTS (CPU/RAM cost; usually worse quality)

Firmware abstracts speech behind `speech_*` so backends can swap; Gravity is implemented first.

## Build (ESP-IDF)

Requires [ESP-IDF v5.x](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/get-started/) with the Espressif VS Code extension or `idf.py` on your PATH.

```bash
cd firmware
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor   # adjust port
```

## Host golden tests (no hardware / no IDF)

Validates C++ engines against the same numerical expectations as the JS `tests/`:

```bash
make -C firmware/host_tests test
```

## Components

| Component | Role |
|---|---|
| `expr` | TinyExpr adapter, rad/deg wrappers |
| `stat_engine` | erf, normalcdf, invNorm, 1/2-var, LinReg |
| `calc_engine` | root / extremum / derivative / integral / inflection |
| `graph_engine` | window transforms + fixed-N curve sampling |
| `sonification_math` | pitch/pan maps + critical points |
| `display` | ST7789 via ESP-IDF `esp_lcd` (grid, Y1, cursor) |
| `keypad` | Number-pad matrix scan + 2nd-layer remap |
| `audio_i2s` | DDS sine → MAX98357A with NaN mute gate |
| `speech` | Gravity UART + text sanitization |
| `ui` | Graph / Equation / Trace / Window state machine |

## Keymap (v1 number pad)

Primary: digits; `A` Enter; `B` 2nd; `C` decimal; `D` backspace; `*` left; `#` right.

In equation mode with 2nd: insert `sin(x)` / `cos(x)` / `tan(x)` / operators (see `ui.cpp`).

Discrete buttons (if wired): Trace, Hear Graph, Mute, Mode cycle.
