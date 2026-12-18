<p align="center">
  <img src="assets/icon.png" width="128" height="128" alt="OpenRGB Zuoya GMK67 Plugin Icon">
</p>

# OpenRGB Zuoya GMK67 Plugin (Linux)

Native Linux **OpenRGB 1.1+ (Plugin API v5, Qt6)** plugin for the **Zuoya GMK67** 65% mechanical keyboard (`05AC:024F`, `hfd.cn`) running **stock firmware** — no risky QMK flash required, Bluetooth stays intact, and per-key animations stream at **~62.5 FPS** over wired USB.

## Features

- **Per-key Direct mode (~62.5 FPS full-board):** Uses a 2-fd ping-pong `hidraw` EP0 pipeline to eliminate the Linux/xHCI 1 ms missed-SOF penalty between synchronous control transfers, bringing all 66 keys (5 × 64-byte data pages) from ~5–41 FPS up to **~62.5 FPS (16 ms/frame)** in volatile RAM without wearing out flash.
- **Full 5×15 (66-key) matrix map:** Verified layout for OpenRGB Effects Plugin and Visual Map Plugin.
- **19 built-in hardware effects + Off + Manual Save to flash** (`Save to Device`).
- **Live White Balance & Gamma Calibration:** Real-time Red/Green/Blue gain and perceptual gamma sliders under **Information → GMK67**, persisted to `~/.config/OpenRGB/plugins/settings/ZuoyaGMK67.json`.
- **Safe device matching:** Verifies VID:PID `05AC:024F` **and** the HFD 64-byte Feature Report HID descriptor (`95 40 75 08 b1 02`) so real Apple keyboards (`05AC:024F`) are never opened. Auto-reconnects on unplug/replug.

## Requirements

- Linux with `/dev/hidraw*` support
- **OpenRGB 1.1+** (Qt6, Plugin API v5)
- CMake ≥ 3.21, C++17 compiler, Qt6 (`Core`, `Gui`, `Widgets`)
- Zuoya GMK67 connected via **wired USB** (switch in wired position)

## Important: Disable the Conflicting Keychron Detector

The GMK67 spoofs Apple's VID:PID (`05AC:024F`) on Interface 0, which collides with OpenRGB's built-in `Keychron Gaming Keyboard 1` detector. That detector sends `04 19`, which HFD stock firmware interprets as a macro write.

Before running this plugin, disable `Keychron Gaming Keyboard 1` in OpenRGB:
1. Open **Settings → Supported Devices** in OpenRGB, uncheck **Keychron Gaming Keyboard 1**, and click **Save** (or set `"Keychron Gaming Keyboard 1": false` under `Detectors.detectors` in `~/.config/OpenRGB/OpenRGB.json`).
2. Restart OpenRGB.

## udev Rule (Non-Root Permissions)

If your user does not already have read/write access to the keyboard's `/dev/hidraw*` node, install the included udev rule:

```bash
sudo cp udev/60-zuoya-gmk67.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

## Build & Install

Clone the OpenRGB headers matching your installed OpenRGB version (Plugin API v5 / Qt6):

```bash
git clone https://github.com/ZiadAbdelati/openrgb-gmk67-plugin.git
cd openrgb-gmk67-plugin

# Fetch OpenRGB headers (matching your installed OpenRGB 1.1+ build)
git clone --depth 1 https://gitlab.com/CalcProgrammer1/OpenRGB.git

cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

mkdir -p ~/.config/OpenRGB/plugins
cp build/libOpenRGBGMK67Plugin.so ~/.config/OpenRGB/plugins/
```

Restart OpenRGB and verify **Zuoya GMK67** appears under **Devices**, **Information**, and **Settings → Plugins**.

## Configuration

Settings are automatically created and saved at `~/.config/OpenRGB/plugins/settings/ZuoyaGMK67.json`:

```json
{
    "frame_interval_ms": 0,
    "live_pages": 5,
    "pipeline_stagger_us": 1100,
    "gamma": 2.0,
    "gain_r": 1.0,
    "gain_g": 0.95,
    "gain_b": 0.38
}
```

- `frame_interval_ms`: Optional minimum frame interval cap (`0` = uncapped ~62.5 FPS).
- `live_pages`: Number of 64-byte data pages per live frame (`5` covers all 66 keys; increase to `8` if you ever see trailing keys missed).
- `pipeline_stagger_us`: Inter-URB submission stagger in microseconds (`1100` µs default; tuned for 2.0 ms/transfer EP0 pipelining with >99% hardware ACK rate).
- `gamma`, `gain_r`, `gain_g`, `gain_b`: Color calibration controlled live from **Information → GMK67**.

## Protocol Safety

This plugin **only** sends verified lighting commands (`04 02`, `04 20`, `04 18`, `04 23`, `04 13`, `04 F0`). It **never** sends keymap (`04 11`, `04 27`) or macro (`04 19`, `04 15`) write commands.

## Credits

- HFD801KJC HID protocol reverse-engineering informed by [aloran-dev/gmk67-rgb](https://github.com/aloran-dev/gmk67-rgb) and [yasasgit/gmk67-openrgb](https://github.com/yasasgit/gmk67-openrgb).

## License

GPL-2.0-or-later — see [LICENSE](LICENSE).
