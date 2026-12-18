<p align="center">
  <img src="assets/icon.png" width="128" height="128" alt="OpenRGB Zuoya GMK67 Plugin Icon">
</p>

# OpenRGB Zuoya GMK67 Plugin (Linux)

This is a Linux plugin for OpenRGB 1.1+ (Plugin API v5, Qt6) that adds per-key lighting support for the Zuoya GMK67 65% mechanical keyboard (`05AC:024F`, `hfd.cn`) on its stock firmware. Because it talks to the factory firmware over wired USB, you do not need to flash QMK, and wireless Bluetooth mode keeps working.

## Features

- Per-key Direct mode streams all 66 keys (5 x 64-byte data pages) to volatile RAM at ~62.5 FPS (16 ms per frame) without writing to flash. It uses a 2-fd ping-pong `hidraw` pipeline on USB EP0 to avoid the 1 ms missed-SOF gap between synchronous control transfers.
- Includes a 5x15 (66-key) matrix map that works with the OpenRGB Effects Plugin and Visual Map Plugin.
- Supports the 19 built-in hardware effects, an Off mode, and manual save to onboard flash (`Save to Device`).
- Provides live white balance and gamma calibration sliders inside OpenRGB under the Information tab.
- Tracks the kernel Caps Lock LED state so Direct mode matches the firmware's white Caps Lock indicator instead of flickering against it, then restores the OpenRGB color when Caps Lock turns off.
- Checks both VID:PID `05AC:024F` and the HFD 64-byte Feature Report descriptor (`95 40 75 08 b1 02`) so real Apple keyboards sharing `05AC:024F` are ignored. The plugin reconnects automatically if the keyboard is unplugged and plugged back in.

## Requirements

- Linux with `/dev/hidraw*` support
- OpenRGB 1.1+ (Qt6, Plugin API v5)
- CMake >= 3.21, a C++17 compiler, and Qt6 (`Core`, `Gui`, `Widgets`)
- Zuoya GMK67 connected over wired USB with the rear switch set to wired mode

## Disable the Keychron detector

The GMK67 reuses Apple's VID:PID (`05AC:024F`) on Interface 0, which collides with OpenRGB's built-in `Keychron Gaming Keyboard 1` detector. That detector sends `04 19`, and the GMK67's HFD firmware treats `04 19` as a macro write.

Disable `Keychron Gaming Keyboard 1` before using this plugin:

1. Open Settings > Supported Devices in OpenRGB, uncheck `Keychron Gaming Keyboard 1`, and click Save. You can also set `"Keychron Gaming Keyboard 1": false` under `Detectors.detectors` in `~/.config/OpenRGB/OpenRGB.json`.
2. Restart OpenRGB.

## udev rule

If your user account does not already have read/write access to the keyboard's `/dev/hidraw*` device, install the included udev rule:

```bash
sudo cp udev/60-zuoya-gmk67.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

## Build and install

Clone the OpenRGB source tree matching your installed OpenRGB 1.1+ build so CMake can find the plugin API headers:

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

Restart OpenRGB. `Zuoya GMK67` should appear under Devices and Information, and the plugin entry should appear under Settings > Plugins.

## Configuration

### Information tab UI

Open Information > GMK67 in OpenRGB to see the current connection status and `/dev/hidraw*` path and adjust color calibration live. The page has four sliders: Red Gain (0% to 100%), Green Gain (0% to 100%), Blue Gain (0% to 100%), and Gamma (1.0 to 2.8). There are also two preset buttons, Neutral White Default and Raw (No Correction). Moving any slider updates the keyboard immediately and writes the new values to `~/.config/OpenRGB/plugins/settings/ZuoyaGMK67.json`.

### JSON settings file

The plugin creates `~/.config/OpenRGB/plugins/settings/ZuoyaGMK67.json` on first launch:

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

The four color keys (`gamma`, `gain_r`, `gain_g`, `gain_b`) match the sliders in the Information tab. The three streaming keys are JSON-only and take effect after restarting OpenRGB:

- `frame_interval_ms`: Optional minimum time between live frames in milliseconds. `0` leaves streaming uncapped at ~62.5 FPS.
- `live_pages`: Number of 64-byte data pages sent per live frame. `5` covers all 66 keys; raise it to `8` if trailing keys ever drop updates.
- `pipeline_stagger_us`: Delay in microseconds between pipelined USB control submissions. The default (`1100`) keeps two URBs in flight on EP0 for 2.0 ms per transfer with >99% hardware ACK rate.

## Protocol safety

This plugin only sends verified lighting commands (`04 02`, `04 20`, `04 18`, `04 23`, `04 13`, `04 F0`). It never sends keymap writes (`04 11`, `04 27`) or macro writes (`04 19`, `04 15`).

## Credits

The HFD801KJC HID protocol details draw on [aloran-dev/gmk67-rgb](https://github.com/aloran-dev/gmk67-rgb) and [yasasgit/gmk67-openrgb](https://github.com/yasasgit/gmk67-openrgb).

## License

Licensed under GPL-2.0-or-later. See [LICENSE](LICENSE).
