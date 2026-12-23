# Accessible Talking & Audio Graphing Calculator

A high-contrast, large-print talking graphing calculator designed for blind and visually impaired users. This project serves as a **web-based living prototype and logical blueprint** for a future physical handheld device driven by an ESP32-S3 microcontroller.

---

## 1. Project Overview & Mission Statement

Modern STEM education remains significantly inaccessible to blind and visually impaired (BVI) students due to a lack of affordable, real-time visual, textual, and auditory mathematical tools. This gap was historically filled by the **Orion TI-84 Plus** expansion, which has been discontinued, leaving educators and students without a dedicated hardware solution.

The mission of this project is to:
* **Restore Access:** Provide a low-cost, open-source talking and audio graphing calculator alternative.
* **Deliver Multi-Modal Feedback:** Combine high-contrast, large-print visual layouts, high-fidelity real-time speech feedback, and intuitive sonification (audio graphing) of mathematical curves.
* **Provide an Embedded Blueprint:** Ensure the application's core logic is completely decoupled from the web runtime, serving as a strict structural guide for porting to bare-metal C++ firmware on the ESP32-S3.

---

## 2. The Golden Rule of Decoupling (UI vs. Core Engine)

To preserve the portability of the calculator's logic, the codebase strictly enforces a **unidirectional boundary** between the user interface and the mathematical/sonification engines. 

```mermaid
graph TD
    subgraph Web_Only_View_Layer [Web View & UI Layer]
        DOM[HTML DOM & Event Listeners]
        Style[Vanilla CSS Layouts]
        WebCanvas[HTML5 Canvas Context]
        WebAudio[AudioTraceEngine - Web Audio API]
        WebTTS[SpeechManager - Web Speech API]
    end

    subgraph Hardware_Portable_Logic_Core [Hardware-Portable Logic Core]
        GraphEng[GraphEngine - Coord Translators]
        CalcEng[CalcEngine - Numerical Solvers]
        StatEng[StatEngine - List Stats]
        SonMath[SonificationMath - Mapping Logic]
    end

    DOM -->|User Input / Commands| Hardware_Portable_Logic_Core
    Hardware_Portable_Logic_Core -->|Calculated Coordinates / Sanitized Speech Strings| Web_Only_View_Layer
```

### The View/UI Layer (Web Only)
* **Scope:** HTML forms, CSS grid/flexbox layouts, DOM event listeners (keyboard navigation), HTML5 Canvas 2D context drawing, and browser-specific audio/speech APIs.
* **Hardware Transition:** This layer will be **entirely discarded** when porting to C++. The DOM and CSS will be replaced by physical button interrupts and keyboard matrix scanning. The HTML5 Canvas drawing calls will be ported to an embedded graphics library, such as **LovyanGFX** or **LVGL**.

### The Logic Core (Hardware Portable)
* **Scope:** Coordinate translation math, numerical solvers (roots, derivatives, integrals), list statistics algorithms, and raw sonification frequency/panning calculations.
* **Constraints:** Must consist of **pure, framework-free JavaScript** relying exclusively on standard arrays and primitive data types. It must have **zero knowledge of the DOM**, window objects, or web-specific variables.
* **Key Core Components** (separate portable modules):
  * **[`GraphEngine.js`](GraphEngine.js):** Handles math-to-pixel and pixel-to-math translation, and generates data point vectors without interacting with canvas contexts.
  * **[`CalcEngine.js`](CalcEngine.js):** Houses pure mathematical algorithms for finding roots, minimums, maximums, derivatives, and integrals. `evaluateAt` always returns a coerced real number (or `NaN`).
  * **[`StatEngine.js`](StatEngine.js):** Performs descriptive 1-variable and 2-variable statistics, linear regressions, and statistical distribution computations.
  * **[`SonificationMath.js`](SonificationMath.js):** Executes raw frequency mapping, stereo panning ratios, and angle-mode-aware critical-point detection.
* **Expression parsing (web only):** The browser blueprint still uses **math.js 11.8.0** for compile/evaluate. On ESP32-S3 this will be replaced by **TinyExpr** (or a custom Shunting-Yard parser); the engine APIs above are the behavioral ground truth for that swap.

---

## 3. ESP32-S3 Target Constraints & Hardware Mapping

Developers must write code under the assumption that it will execute on an ESP32-S3 microcontroller with a fixed screen and limited hardware resources.

| Constraint Area | Web Implementation Details | Embedded Hardware Target & Porting Roadmap |
| :--- | :--- | :--- |
| **SRAM & Memory** | Dynamic JavaScript arrays and garbage collection. | **Strict Static Bounds:** ESP32-S3 has limited SRAM (~512KB). Stats List Editor columns `L1`–`L3` are capped at `MAX_LIST_SIZE = 100` in the web blueprint to match the embedded memory model. |
| **Screen Resolution** | Scale-to-fit responsive HTML5 Canvas. | **Fixed Buffer Mapping:** Visual layouts and grid systems must be decoupled from the browser canvas size. Core coordinate math must adapt to a fixed 320x240 (or 480x320) LCD display. |
| **Expression Parsing** | Dependency on `math.js` 11.8.0 parser in the browser (CDN + npm for tests). | **Lightweight Math Parser:** The heavy `math.js` parser will be replaced by a lean C/C++ mathematical evaluator, such as **TinyExpr**, or a custom Shunting-Yard parser. |
| **Processing Limits** | High-performance CPU cores. | **Lightweight Numerical Algorithms Only:** Complex Computer Algebra Systems (CAS) or $O(N^2)$ iterative sweeps are strictly forbidden. All mathematical tools must run in $O(N)$ linear time or better. |

### Preserving Performance in Math Routines
To accommodate the ESP32-S3 processor, all calculus and solver routines in `CalcEngine` must utilize lightweight, direct numerical approximations:
* **Root Finding:** Use the bisection method (`findRoot`) with a bounded number of iterations instead of complex multi-dimensional solvers.
* **Derivatives:** Compute $dy/dx$ via Central Finite Differences:
  $$\frac{dy}{dx} \approx \frac{f(x + h) - f(x - h)}{2h}$$
* **Definite Integrals:** Compute $\int_{a}^{b} f(x)dx$ via the Trapezoidal Rule over a fixed number of segments:
  $$\int_{a}^{b} f(x) dx \approx \frac{h}{2} \left[ f(a) + 2\sum_{i=1}^{N-1}f(a + ih) + f(b) \right]$$

---

## 4. Audio & Sonification Core Requirements

Sonification represents a curve's visual shape using sound. As the cursor traces from left to right along a function $Y = f(X)$, the pitch corresponds to the $Y$-value, and the stereo panning corresponds to the $X$-value.

### Web to Embedded Audio Roadmap
* **Web Audio API (`AudioTraceEngine`):** Employs oscillators, stereo panners, and linear gain ramps to play sound in the browser.
* **Embedded Sonification:** The sound output maps to an external **I2S DAC** (e.g., MAX98357A) driven by a Direct Digital Synthesis (DDS) sine wave lookup table or an embedded library such as **Mozzi**.

### Sound Parameter Mapping
1. **Pitch (Y-axis):** Map mathematical $Y$-values exponentially to frequency to match human logarithmic pitch perception.
   $$f(y) = f_{\text{min}} \cdot \left( \frac{f_{\text{max}}}{f_{\text{min}}} \right)^{y_{\text{norm}}}$$
   *Default: $y_{\text{norm}}$ is mapped from $[Y_{\text{min}}, Y_{\text{max}}]$ to $[200\text{ Hz}, 1000\text{ Hz}]$.*
2. **Panning (X-axis):** Map mathematical $X$-values linearly to stereo panning coefficients.
   $$p(x) = -1.0 + 2.0 \cdot \left( \frac{x - X_{\text{min}}}{X_{\text{max}} - X_{\text{min}}} \right)$$
   *In hardware, this translates directly to left and right channel I2S volume scaling ratios.*

### The Non-Finite Value Gate Rule

> [!IMPORTANT]
> **Crash Protection:** In an embedded environment, attempting to generate or feed undefined (`NaN`), infinite (`Infinity`), or out-of-bounds values to the DAC buffer will cause audio pops, hardware exceptions, or watchdog timer resets.

All audio frequency and panning variables **must** pass through validation gates before reaching any driver output:

```javascript
// Strict validation gate in application logic
if (isNaN(yVal) || !isFinite(yVal)) {
    // Gracefully fade volume to 0 to prevent clicking and hardware exception
    this.rampDownVolume();
} else {
    // Proceed with sonification updates
    this.updatePitchAndPan(yVal, xVal);
}
```

---

## 5. Speech Wrapper Protocol

The calculator provides textual information to the user through spoken audio. To ensure speech hardware portability, the application abstracts all speech actions behind a `SpeechManager` wrapper.

### The Speech Manager Workflow
1. **Clean Input Delivery:** The core logic must never send rich markdown or complex symbols. Only clean, sanitized alphanumeric text strings are permitted.
2. **Text Sanitization:** The manager replaces mathematical shorthands with fully spoken words (e.g., translating `sin` to `"sine"`, `NaN` to `"undefined"`, and `-` to `"negative"`).
3. **Hardware Mapping:** While the web utilizes the browser's `window.speechSynthesis` API, the ESP32-S3 maps this class to **PicoTTS**, a speech engine running on the chip itself and played through the I2S amplifier.

```mermaid
sequenceDiagram
    participant Core as Core Logic
    participant SM as SpeechManager (Wrapper)
    participant WebTTS as Web Speech API (Web)
    participant Pico as PicoTTS engine (ESP32)

    Core->>SM: speak("y1 = sin(x)")
    Note over SM: Translates string to:<br/>"Y 1 equals sine of X"
    
    rect rgb(30, 30, 40)
        Note over SM, WebTTS: Web Flow
        SM->>WebTTS: SpeechSynthesisUtterance("Y 1 equals sine of X")
    end
    
    rect rgb(40, 30, 30)
        Note over SM, Pico: ESP32 Hardware Flow
        SM->>Pico: speech_speak("Y 1 equals sine of X")
    end
```

---

## 6. Guidelines for Future Features (Developer Checklist)

Before adding any mathematical, statistical, or calculus-oriented feature to this codebase, you must review and satisfy the following checklist:

- [ ] **Decoupled from DOM:** The feature logic resides in a pure JavaScript module (`StatEngine.js`, `CalcEngine.js`, `GraphEngine.js`, `SonificationMath.js`, or a new domain-specific core file) and does not reference `document`, `window`, CSS styles, or DOM elements.
- [ ] **No Dynamic Memory Leaks:** The algorithm utilizes fixed or bounded arrays (e.g. lists capped at `MAX_LIST_SIZE`). Avoid heavy string manipulation loops, unbounded nesting, or excessive object allocations.
- [ ] **No Heavy External Dependencies:** The implementation must rely on native JS math primitives (`Math.sin`, `Math.sqrt`, etc.) or simple logic blocks. Do not introduce new third-party npm packages or CDNs in the logic core. Expression parsing may use the existing math.js blueprint only; ESP will replace it with TinyExpr later.
- [ ] **Lightweight Complexity ($O(N)$ or better):** Avoid algorithms that require nested iterative scans over coordinate arrays. If computing values at grid points, ensure a single linear pass.
- [ ] **Enforced Non-Finite Value Gates:** All variables fed into the coordinate generators or audio sonification layers are explicitly checked with `isNaN()` and `isFinite()`. Use `CalcEngine.evaluateAt` (coerced real) for angle-mode-aware evaluation.
- [ ] **Unit-Testable Core:** The logic is fully testable in a headless environment (Node.js) via `npm test`. Add or extend tests under `tests/` without requiring a browser.

---

## 7. ESP32-S3 Firmware (separate from the website)

The **website is not discontinued**. Embedded work lives only under [`firmware/`](firmware/) (ESP-IDF). See [`firmware/README.md`](firmware/README.md) for build steps, BOM, pin map, and host golden tests.

**Product policy:** numerical graphing calculator only — **no CAS**.

| Locked hardware | Choice |
|---|---|
| Display | ST7789V 240×320 SPI (landscape 320×240) |
| Audio | MAX98357A I2S + 3W 8Ω mono |
| TTS | Built in (PicoTTS, needs a board with PSRAM); no speech module |
| Keypad | 19-key USB number pad; Num Lock is the "2nd" key (commands in `firmware/README.md`) |
| Power | Single-18650 Battery Shield V3 (built-in charger and 5V boost); wiring in `firmware/README.md` |

```bash
# Host math tests (no IDF / no hardware)
make -C firmware/host_tests test

# Device build (requires ESP-IDF v5.x)
cd firmware && idf.py set-target esp32s3 build
```

