# Board Specification: 80×8 Monolithic LED Matrix

**EDA Target:** KiCad 10.0 (MCP / Agent-Driven Workflow)
**Form Factor:** Single-row monolithic panel, all-SMD assembly

---

## 1. Key Active Components & BOM Targets

| Subsystem | Component / MPN | Package / Notes |
| :--- | :--- | :--- |
| **MCU** | **RP2350B** | QFN-80 (dual-core Arm/RISC-V, PIO LED driver) |
| **LED Matrix** | **640 × XINGLIGHT WS2812B-1010** | `1.0 × 1.0 mm` addressable RGB LED (`80 cols × 8 rows`) |
| **USB Connector** | Standard **Side-Facing USB-C 2.0** | Right-angle SMD, 16-pin (USB 2.0 + CC1/CC2 + Shield) |
| **Status LED** | **EVERLIGHT 19-22/R6G6C-A01/2T** | 1610 (`1.6 × 1.0 mm`) 4-SMD dual LED (`2V` Red `626nm` = **PWR**, `2V` Yellow-Green `572nm` = **RX**) |
| **Level Shifter** | **74AHCT1G125** (or `SN74LVC1T45`) | SOT-23-5 / SC-70-5 (`3.3V` RP2350B GPIO → `5.0V` DIN) |
| **3.3V Regulator** | **AP2112K-3.3** (or buck, ≥600mA) | SOT-23-5, fed from `VBUS` |
| **QSPI Flash** | **W25Q32JVSSIQ** (or `W25Q16`) | SOIC-8 (or USON-8 for space savings) |
| **Crystal** | **12 MHz** fundamental | SMD `2016` or `3225` + matching load caps |

---

## 2. Display Architecture

* **Resolution:** `80 × 8` (`640` LEDs total)
* **Logical Layout:**
  * **Left Zone:** `39 px` (`cols 0–38`)
  * **Center Gap:** `2 px` (`cols 39–40`, unlit divider or routing break)
  * **Right Zone:** `39 px` (`cols 41–79`)
* **Wiring Topology:** Serpentine or progressive left-to-right (recommend splitting into **2× 320-LED** or **4× 160-LED** PIO lanes on RP2350B if higher refresh rate or easier routing is desired; single 640-LED lane also works at ~50Hz).

---

## 3. Electrical & Power Design Rules

* **USB-C Configuration:**
  * Independent **$5.1\text{ k}\Omega$** pull-down resistors on `CC1` and `CC2`.
  * **$27\Omega$** series resistors on `D+` and `D-`, routed as a **$90\Omega$ differential pair**.
  * **PTC Polyfuse** ($1.5\text{A}$–$2\text{A}$ hold) + **bulk capacitance** ($470\text{–}1000\mu\text{F}$) at `VBUS` entry.
* **Logic Level Requirement:**
  * WS2812B-1010 powered at $5.0\text{V}$ requires $V_{IH} \ge 0.7 \times V_{DD} = 3.5\text{V}$.
  * Drive `DIN` through the `5V`-powered **74AHCT1G125** buffer with a **$220\text{–}330\Omega$** series damping resistor at the first LED.
* **Status Indicator (`19-22/R6G6C-A01/2T`):**
  * **Red (PWR, $V_F \approx 2.0\text{V}$):** Connected to `3.3V` rail via **$330\Omega\text{–}470\Omega$** resistor (~2.7–4 mA).
  * **Yellow-Green (RX, $V_F \approx 2.0\text{V}$):** Driven by an RP2350B GPIO via **$330\Omega\text{–}470\Omega$** resistor (~2.7–4 mA).
* **Decoupling:**
  * Standard `100nF` (`0402`) decoupling on every MCU/flash/shifter power pin.
  * Minimum `1 × 100nF` (`0402`) per 2–4 WS2812B-1010 LEDs placed close to `+5V`/`GND` vias.
* **Bring-Up / Flashing:**
  * Tactile SMD **`BOOTSEL`** button (`QSPI_SS` to GND via $1\text{k}\Omega$) and **`RUN`** (Reset) button or accessible test pads.

---

## 4. PCB Stackup & Layout Constraints

* **Layers:** **4-Layer PCB** strongly recommended:
  * **L1 (Top):** WS2812B-1010 matrix grid only (clean optical face).
  * **L2:** Solid `GND` plane.
  * **L3:** `+5V` LED power plane (isolated/filtered branch for `3.3V` regulator).
  * **L4 (Bottom):** RP2350B, USB-C (side-facing edge), flash, crystal, level shifter, status LED (or front-edge visible), passives, and decoupling.
* **DFM / Assembly:**
  * All-SMD BOM (`0402` passives for matrix density, `0603` optional where space allows).
  * Minimal soldermask expansion on `WS2812B-1010` pads to prevent bridging/tombstoning.