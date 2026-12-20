# Board Specification: Lite 25-LED Linear Bar Display

**EDA Target:** KiCad 10.0 (MCP / Agent-Driven Workflow)
**Form Factor:** Ultra-slim single-line bar, all-SMD assembly (MCU & support on PCB back)

---

## 1. Key Active Components & BOM Targets

| Subsystem | Component / MPN | Package / Notes |
| :--- | :--- | :--- |
| **MCU** | **RP2354A** | QFN-60 (dual-core Arm/RISC-V, **integrated 2MB QSPI flash**, PIO LED driver) |
| **LED Strip** | **25 × XINGLIGHT XL-2020RGBC-WS2812B** | `2.0 × 2.0 mm` addressable RGB LED (`1 × 25` linear row) |
| **USB Connector** | Standard **Side-Facing USB-C 2.0** | Right-angle SMD, 16-pin (USB 2.0 + CC1/CC2 + Shield) |
| **Status LED** | **EVERLIGHT 19-22/R6G6C-A01/2T** | 1610 (`1.6 × 1.0 mm`) 4-SMD dual LED (`2V` Red `626nm` = **PWR**, `2V` Yellow-Green `572nm` = **RX**) |
| **Level Shifter** | **74AHCT1G125** (or `SN74LVC1T45`) | SOT-23-5 / SC-70-5 (`3.3V` RP2354A GPIO → `5.0V` DIN) |
| **3.3V Regulator** | **AP2112K-3.3** (or LDO, ≥600mA) | SOT-23-5, fed from `VBUS` |
| **Crystal** | **12 MHz** fundamental | SMD `2016` or `3225` + matching load caps |

> **Note:** Using the **RP2354A** eliminates the external QSPI flash IC, keeping the back side of this slim bar very clean and compact.

---

## 2. Display & Logical Overlay Architecture

* **Physical Array:** `25 × 1` linear row (`25` LEDs total, `XL-2020RGBC-WS2812B`).
* **Visual Mode (Fill + Overlay Dot):**
  * Each metric is rendered as a **bar fill** for core/compute utilization with a **single contrasting marker dot** overlaid at the corresponding memory-usage index.
  * **CPU + RAM:** CPU core usage = solid color fill; **RAM usage** = single contrasting dot overlaid on top.
  * **GPU 1 + VRAM 1:** GPU 1 core usage = solid color fill (distinct color); **VRAM 1** = single dot overlay.
  * **GPU 2 + VRAM 2:** GPU 2 core usage = solid color fill (distinct color); **VRAM 2** = single dot overlay.
* **Wiring Topology:** Single daisy-chained PIO data lane (`LED 0 → LED 24`, left-to-right).

---

## 3. Electrical & Power Design Rules

* **Power Budget:**
  * 25 LEDs at worst-case full white (~`15–20 mA/ch` or ~`500–750 mA` peak) runs comfortably on any standard USB 2.0/3.0 port; firmware brightness cap (`15–30%`) keeps typical draw under **`150 mA`**.
* **USB-C Configuration:**
  * Independent **$5.1\text{ k}\Omega$** pull-down resistors on `CC1` and `CC2`.
  * **$27\Omega$** series resistors on `D+` and `D-`, routed as a **$90\Omega$ differential pair**.
  * **PTC Polyfuse** (`0.75A–1.0A` hold) + **bulk capacitance** (`100–220 µF`) at `VBUS` entry.
* **Logic Level Requirement:**
  * Drive `DIN` of `LED 0` through the `5V`-powered **74AHCT1G125** buffer with a **$220\text{–}330\Omega$** series damping resistor to guarantee $V_{IH} \ge 0.7 \times V_{DD} = 3.5\text{V}$.
* **Status Indicator (`19-22/R6G6C-A01/2T`):**
  * **Red (PWR, $V_F \approx 2.0\text{V}$):** Connected to `3.3V` rail via **$330\Omega\text{–}470\Omega$** resistor (~2.7–4 mA).
  * **Yellow-Green (RX, $V_F \approx 2.0\text{V}$):** Driven by an RP2354A GPIO via **$330\Omega\text{–}470\Omega$** resistor (~2.7–4 mA).
* **Decoupling:**
  * `100nF` (`0402`) decoupling on every RP2354A power pin and level shifter.
  * `1 × 100nF` (`0402`) per `1–2` `XL-2020RGBC-WS2812B` LEDs along the `+5V` rail (placed neatly on the bottom layer directly beneath the LED pads).
* **Bring-Up / Flashing:**
  * Tactile SMD **`BOOTSEL`** button (`QSPI_SS` to GND via $1\text{k}\Omega$) and **`RUN`** (Reset) button or accessible test pads.

---

## 4. PCB Stackup & Layout Constraints

* **Layers:** **2-Layer PCB** is sufficient for 25 LEDs (`4-Layer` optional for extra GND shielding if desired):
  * **L1 (Top):** Clean optical face with the `25 × XL-2020RGBC-WS2812B` row evenly spaced (keep silkscreen/vias away from LED lenses if using a diffuser).
  * **L2 (Bottom):** RP2354A, side-facing USB-C edge connector, crystal, level shifter, LDO, status LED (edge-visible or rear-facing), passives, and `GND` pour.
* **DFM / Assembly:**
  * All-SMD BOM (`0402` or `0603` passives).
  * Add 2× small **M2 mounting holes** (one at each end) or leave clean top/bottom margins for adhesive strip mounting under a monitor bezel.