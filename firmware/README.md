# ESP32-S3 Firmware (ESP-IDF)

Numerical talking / audio graphing calculator firmware.

**This tree is independent of the website** in the repository root (`index.html`, `app.js`, etc.). The web app continues to ship on GitHub Pages; firmware does not replace it.

## Policy: No CAS

This product is a **numerical** graphing calculator (like a classic TI-84 style device), **not** a Computer Algebra System. There is no symbolic simplify/factor/expand. Expression evaluation uses **TinyExpr** plus the numerical solvers ported from the JS blueprint.

## Hardware (locked for v1)

| Role | Part |
|---|---|
| MCU | ESP32-S3 board **with PSRAM** and 4 MB+ flash. Recommended: a DevKitC-1 style board marked **N16R8** |
| Display | ST7789V 240×320 SPI TFT (landscape 320×240) |
| Audio | MAX98357A I2S + 3W 8Ω mono speaker (amp VIN from the shield's 5V) |
| Speech | Built in: PicoTTS (US English) on the ESP32-S3, through the same speaker |
| Input | Wired 19-key USB number pad (TechGarden, with a 00 key) + USB-A female breakout board |
| Power | Single-18650 "Battery Shield V3" (diymore): micro-USB charging, built-in 5V boost |

Pin map: [`boards/board.h`](boards/board.h). If you wire something differently, change it there.

## Wiring

Every module's GND must connect to the same ground as the ESP32 and the battery shield.

### Power

Make one shared 5V rail and one shared ground rail.

| From | To |
|---|---|
| Shield 5V | 5V rail |
| 5V rail | ESP32 board **5V** (or VIN) pin |
| 5V rail | MAX98357A VIN |
| 5V rail | USB-A breakout VBUS (number pad's red wire) |
| Shield GND | ESP32 GND, and the common ground for all modules |
| ESP32 3V3 | Display VCC |
| Shield 3V | Leave unconnected |

- **Never put 5V on the ESP32 3V3 pin or any GPIO.** Do not join the shield's 3V output to the ESP32's 3V3 pin; that ties two regulators together.
- **Use one 5V source at a time.** Disconnect the shield's 5V wire from the rail before plugging the ESP32 into a computer. On most boards the computer then powers the rail through the ESP32's 5V pin.
- **Do not plug the number pad into the shield's USB-A socket.** That socket supplies power only; the pad must
  reach the ESP32's data pins through its own USB-A breakout.
- **Off switch:** the shield's slide switch is documented only as controlling its USB-A socket. With the switch
  off, measure the 5V pads. If they still read 5V, add a switch in the 5V wire.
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
| USB-A breakout D- (white wire) | 19 |
| USB-A breakout D+ (green wire) | 20 |

Keep the two USB data wires short (under about 10 cm) and side by side. If the pad is not detected, check that D-
and D+ are not swapped.

GPIO 19/20 are also the board's own **USB** port, so leave that port empty. Flash and read logs through the other
port, labelled **UART** or **COM** (GPIO 43/44).

Only if you use the optional Gravity module: C/R (sometimes C/T) to GPIO 41, D/T to GPIO 42, VCC to 3V3, switch
set to UART.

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
| `keypad` | USB number pad host + key decoding |
| `audio_i2s` | Mixes speech, graph tone and clicks to the MAX98357A |
| `speech` | Built-in PicoTTS or Gravity UART + text sanitization |
| `ui` | Graph / Equation / Trace key commands, spoken feedback |

## Number pad commands

**Num Lock is the "2nd" key.** Tap it, hear "Second", then press one more key. Nothing has to be held down.
Every key press is spoken, and a new press interrupts the old speech.

### Everywhere

| Press | Does |
|---|---|
| 2nd, 1 | Trace: move along the graph with a tone |
| 2nd, 2 | Hear graph: sweep left to right (any key stops it) |
| 2nd, 3 | Mute or sound on |
| 2nd, 0 | Switch degrees / radians |
| 2nd, . | Read back the equation or the current point |
| 2nd, + or - | Volume up or down |
| 2nd, Enter | Next mode: graph, equation, trace |
| 2nd, 2nd | Cancel |

### Entering an equation

| Press | Types |
|---|---|
| Digits, . + - * / | As printed |
| **00** | **x** |
| 2nd, 4 and 2nd, 6 | ( and ), matching the left and right arrows |
| 2nd, 5 | x (same as 00; use it if a pad has no 00 key) |
| 2nd, 7 / 8 / 9 | sin( / cos( / tan( |
| 2nd, * | Power, ^ |
| 2nd, / | Square root |
| 2nd, 00 | pi |
| Backspace | Delete the last item and say it |
| 2nd, Backspace | Clear all |
| Enter | Graph it |

`2x` means 2 times x, and missing closing parentheses are added automatically.

### Graph and trace

| Press | Does |
|---|---|
| 4 / 6 (left and right arrows) | Move along the graph |
| 7 (Home) / 1 (End) | Jump to the left / right edge |
| 5 | Say the current point |
| + / - | Zoom in / out |
| Backspace | Standard window, -10 to 10 |
| Enter | Edit the equation |
