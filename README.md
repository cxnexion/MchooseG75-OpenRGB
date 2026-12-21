# MchooseG75-OpenRGB

[![Version](https://img.shields.io/badge/Version-v1.0.5-blue.svg)](https://github.com/Qyzom/MchooseG75-OpenRGB/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Platform: Linux & Windows](https://img.shields.io/badge/Platform-Linux%20%7C%20Windows-brightgreen.svg)]()
[![Language: C++17](https://img.shields.io/badge/Language-C%2B%2B17-orange.svg)]()

Native **OpenRGB** dynamic plugin and C++ controller module for the **MCHOSE G75 / G75 Pro** mechanical keyboard. Implements per-key RGB control, 75% matrix mapping, and direct lighting updates over both **Wired (USB Type-C)** and **Wireless (2.4G USB Dongle)** connection modes.

---

## Overview

The official vendor utility (MCHOSE HUB) is Electron-based, Windows-only, and lacks native Linux support. `MchooseG75-OpenRGB` provides lightweight single-file dynamic plugins (`.so` / `.dll`) for OpenRGB, enabling hardware lighting control across Linux and Windows without background CPU overhead or risk of EEPROM key-remap corruption.

---

## Features

- **Dual-Mode Transport (Wired & 2.4G Wireless):**
  - **Wired USB (`VID: 0x258A, PID: 0x010C`):** Live frames use the volatile `0x08` stream command in a 520-byte Feature Report via Interface 1 / Usage Page `0xFF00`; Linux uses the shared hidraw node.
  - **2.4G Wireless (`VID: 0x41E4, PID: 0x2001`):** Streamed 20-byte HID Output Reports (`0x13`, 27 chunks with 8-bit checksum and 1 ms inter-chunk delay) via `Col01`; Linux discovers the shared hidraw node through Usage Page `0xFF02` or `0xFF04`.
- **Per-Key Planar RGB Engine:** Full addressability over all 126 LED channels (126 R + 126 G + 126 B = 378 bytes).
- **Lighting-Only Protocol:** Writes the volatile RGB framebuffer and selects Custom mode through lighting configuration only; never sends keymap or flash-remapping commands.
- **Native OpenRGB Integration:** Integrates with OpenRGB's `ResourceManager` for Direct Mode, Static Mode, custom profiles, and effects plugins.

---

## Installation

### Prebuilt Releases

Dedicated plugins are provided for Wired and 2.4G Wireless connections:

1. Download the plugin for your connection mode and OS from [**Releases**](https://github.com/Qyzom/MchooseG75-OpenRGB/releases/latest):
   - **Wired (USB Type-C):** `OpenRGBMchoseG75WiredPlugin.so` (Linux Qt 6), `OpenRGBMchoseG75WiredPlugin-Qt5.so` (Linux Qt 5), `OpenRGBMchoseG75WiredPlugin.dll` (Windows)
   - **Wireless (2.4G Dongle):** `OpenRGBMchoseG75WirelessPlugin.so` (Linux Qt 6), `OpenRGBMchoseG75WirelessPlugin-Qt5.so` (Linux Qt 5), `OpenRGBMchoseG75WirelessPlugin.dll` (Windows)
2. Open **OpenRGB** → **Settings → Plugins → Install Plugin** (or copy to `~/.config/OpenRGB/plugins/` on Linux, or `~/.var/app/org.openrgb.OpenRGB/config/OpenRGB/plugins/` for Flatpak).

### Building from Source

```bash
git clone --recursive --depth 1 https://github.com/CalcProgrammer1/OpenRGB.git openrgb_src
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j$(nproc)
```

Requires CMake 3.14+, a C++17 compiler, Qt 5 or Qt 6 (`Core`, `Gui`, `Widgets`), and `libhidapi-dev` on Linux.

---

## Usage

> [!IMPORTANT]
> The wired controller selects Custom/Per-Key Lighting (effect ID 21) before sending RGB frames. The keyboard's onboard lighting shortcuts are not needed while OpenRGB is controlling it. If the backlight becomes unresponsive, hold **`Fn + Esc`** for 5 seconds for a hardware factory reset.

### Hardware Protocol & Matrix Layout (6 Rows × 16 Cols)

- **Wired live Feature Report (`0x06`, 520 bytes):** `06 08 00 00 01 00 7A 01` + interleaved RGB(378) + zero padding(134). Custom/Per-Key effect ID 21 is selected once during connection setup; the persistent `0x06` static-colour command is not used for live frames.
- **Wireless Output Report (`0x13`, 20 bytes × 27 chunks):** `13 02 1B <chunk> 0E` + payload(14) + `sum(bytes[0..18]) & 0xFF`.

| Row \ Col | Col 0 | Col 1 | Col 2 | Col 3 | Col 4 | Col 5 | Col 6 | Col 7 | Col 8 | Col 9 | Col 10 | Col 11 | Col 12 | Col 13 | Col 14 | Col 15 |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **Row 0** | Esc (`0`) | F1 (`6`) | F2 (`12`) | F3 (`18`) | F4 (`24`) | F5 (`30`) | F6 (`36`) | F7 (`42`) | F8 (`48`) | F9 (`54`) | F10 (`60`) | F11 (`66`) | F12 (`72`) | PrtSc (`78`) | Del (`90`) | Knob (`102`) |
| **Row 1** | `~` (`1`) | 1 (`7`) | 2 (`13`) | 3 (`19`) | 4 (`25`) | 5 (`31`) | 6 (`37`) | 7 (`43`) | 8 (`49`) | 9 (`55`) | 0 (`61`) | - (`67`) | = (`73`) | Bksp (`79`) | Home (`96`) | PgUp (`108`) |
| **Row 2** | Tab (`2`) | Q (`8`) | W (`14`) | E (`20`) | R (`26`) | T (`32`) | Y (`38`) | U (`44`) | I (`50`) | O (`56`) | P (`62`) | [ (`68`) | ] (`74`) | `\` (`80`) | End (`91`) | PgDn (`97`) |
| **Row 3** | Caps (`3`) | A (`9`) | S (`15`) | D (`21`) | F (`27`) | G (`33`) | H (`39`) | J (`45`) | K (`51`) | L (`57`) | ; (`63`) | ' (`69`) | Enter (`81`) | Enter (`81`) | (`103`) | (`109`) |
| **Row 4** | LShift (`4`) | Z (`10`) | X (`16`) | C (`22`) | V (`28`) | B (`34`) | N (`40`) | M (`46`) | , (`52`) | . (`58`) | / (`64`) | RShift (`82`) | RShift (`82`) | Up (`88`) | (`104`) | (`110`) |
| **Row 5** | LCtrl (`5`) | LWin (`11`) | LAlt (`17`) | Space (`35`) | Space (`35`) | Space (`35`) | Space (`35`) | RAlt (`53`) | Fn (`59`) | RCtrl (`65`) | Left (`83`) | Down (`89`) | Right (`95`) | Right (`95`) | (`105`) | (`111`) |

---

## Project Structure

```text
MchooseG75-OpenRGB/
├── .github/workflows/build.yml        # Automated multi-platform CI & release workflow
├── openrgb/                           # Native OpenRGB C++ controller & matrix definitions
│   ├── MchoseG75Controller.h/.cpp
│   ├── MchoseG75Matrix.h
│   ├── MchoseG75Detect.cpp
│   ├── RGBController_MchoseG75.h/.cpp
│   └── README.md
├── plugin/                            # Standalone OpenRGB dynamic plugin targets
│   ├── LogManagerStub.cpp
│   ├── MchoseG75PluginCommon.h/.cpp
│   ├── MchoseG75WiredPlugin.h/.cpp/.json
│   └── MchoseG75WirelessPlugin.h/.cpp/.json
├── CMakeLists.txt
├── CHANGELOG.md
├── AGENTS.md
├── README.md
└── LICENSE
```

---

## License

MIT License — see [LICENSE](LICENSE) for details.  
OpenRGB controller source files adhere to **GPL-2.0-or-later** matching OpenRGB upstream requirements.
