# Developer Architecture & AI Agent Guidelines: MchooseG75-OpenRGB

This document details the USB HID lighting control architecture, protocol mechanics, codebase structure, and documentation/release standards for **MchooseG75-OpenRGB**.

---

## 1. Technical Protocol Mechanics

The MCHOSE G75 / G75 Pro keyboard uses a **Planar RGB** framebuffer across 126 LED channels (378 bytes total):
- **Red Plane (`0x00`..`0x7D`):** 126 bytes
- **Green Plane (`0x7E`..`0xFB`):** 126 bytes
- **Blue Plane (`0xFC`..`0x179`):** 126 bytes

### Wired USB Type-C Mode
- **VID/PID:** `0x258A` / `0x010C`, Interface 1 (`Col06`, UsagePage `0xFF00`)
- **Live packet:** 520-byte HID Feature Report (`0x06`), command `0x08`, header `06 08 00 00 01 00 7A 01`, followed by 378 interleaved RGB bytes and 134 zero-padding bytes. Select Custom/Per-Key effect ID 21 once during connection setup; any config write gets the firmware's 400 ms repaint settle before streaming.
- **Linux selection:** VID/PID `0x258A:0x010C`, interface 1, Usage Page `0xFF00`; all collections share a hidraw node.

### Wireless 2.4G Receiver Mode
- **VID/PID:** `0x41E4` / `0x2001`, Interface 1 (`Col01`, UsagePage `0xFF02`)
- **Packet:** 27 streamed 20-byte HID Output Reports (`0x13`), header `13 02 1B <chunk_idx> 0E`, 14-byte payload, 8-bit checksum (`sum(bytes[0..18]) & 0xFF`), 1 ms inter-chunk delay.
- **Linux selection:** Interface 1 Usage Pages `0xFF02` (output) and `0xFF04` (feature) share one hidraw node; RGB output uses 20-byte `0x13` reports via `hid_write`.

---

## 2. Matrix Mapping Architecture

See [`openrgb/MchoseG75Matrix.h`](openrgb/MchoseG75Matrix.h) for the authoritative `6×16` `g75_matrix_map` and `g75_led_names` definitions. Never modify hardware LED indices without physical hardware verification.

---

## 3. Codebase Structure

- `openrgb/` — Native OpenRGB C++ controller (`MchoseG75Controller`, `MchoseG75Matrix`, `RGBController_MchoseG75`, `MchoseG75Detect`).
- `plugin/` — Standalone dynamic plugin targets (`OpenRGBMchoseG75WiredPlugin`, `OpenRGBMchoseG75WirelessPlugin`, `MchoseG75PluginCommon`).
- `.github/workflows/build.yml` — Multi-platform CI (Linux Qt 6, Linux Qt 5, Windows MSVC) and automated tag release pipeline.

---

## 4. Documentation & Release Standards

### `README.md` Structure
All updates to `README.md` must preserve the unified section order:
1. Title, badges (`Version`, `License`, `Platform`, `Language`), and one-line summary
2. `## Overview`
3. `## Features`
4. `## Installation` (Prebuilt Releases + Building from Source)
5. `## Usage`
6. `## Project Structure`
7. `## License`

Every documented feature, matrix mapping, protocol byte, and file path must match the actual codebase.

### Version Sync Checklist
When bumping version `X.Y.Z`, update all of the following atomically:
- `CMakeLists.txt` (`project(... VERSION X.Y.Z ...)`)
- `plugin/MchoseG75PluginCommon.cpp` (`MCHOSE_G75_PLUGIN_VERSION`)
- `plugin/MchoseG75WiredPlugin.cpp` & `plugin/MchoseG75WiredPlugin.json`
- `plugin/MchoseG75WirelessPlugin.cpp` & `plugin/MchoseG75WirelessPlugin.json`
- `README.md` (Version badge)
- `CHANGELOG.md`

### Release Format & Workflow
- **Tag:** `vX.Y.Z`
- **Release Title:** `MchooseG75-OpenRGB vX.Y.Z`
- **Release Notes Structure:**
  - `### Highlights`
  - `### Bug Fixes`
  - `### Documentation & Cleanup`
  - `**Full Changelog**: https://github.com/Qyzom/MchooseG75-OpenRGB/compare/v<prev>...vX.Y.Z`
- Pushing a `v*` tag triggers `.github/workflows/build.yml`, which builds Linux Qt 6 `.so`, Linux Qt 5 `.so`, and Windows `.dll` assets and publishes the GitHub Release.
