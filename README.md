# RP2040 PS3 AutoHEN

Firmware for an RP2040 board (e.g. RP2040 Zero) that enables PS3HEN automatically when the PS3 starts, and refreshes webMAN MOD at the press of a button.

For PS3 consoles with PS3HEN installed.

## Setup

1. Hold the BOOT button while connecting the board to a PC, then copy `RP2040_PS3_AutoHEN.uf2` to the drive that appears.
2. Connect the board to the **right-hand USB port** of the PS3. No other USB drive may take the first slot (`/dev_usb000`).
3. Start the PS3.

To use the refresh button together with a DualShock 3, install [webMAN MOD 1.47.50](https://github.com/aldostools/webMAN-MOD/releases/tag/1.47.50) from 30 December 2026 or later.

## Features

### Automatic PS3HEN
The Game menu that PS3HEN installs looks for a file named `external.xml` on the first USB drive. The board uses that to detect when the XMB is loading:

1. It starts as a tiny read-only USB stick with an empty `external.xml`.
2. When the PS3 reads that file, the board switches to a wired controller.
3. It sends Left, Left, X to select **Enable HEN**, then disconnects.

Don't press other buttons while the LED is blue.

### Refresh button
Pressing BOOT connects the board as a wired controller, sends **SELECT + L3 + L1 + R1** (**Refresh XML + Reload XMB** in webMAN MOD), then disconnects.

## LED indicators

| Color | Meaning |
|-------|---------|
| 🟡 Yellow | Waiting for the XMB |
| 🔵 Blue | XMB found or BOOT pressed: connecting and sending the buttons |
| 🟢 Green | Done (shown for 3 seconds) |
| 🔴 Red | Error: the PS3 did not accept the controller |
| ⚫ Off | Idle |

## Troubleshooting

The board keeps a log of its last 16 starts:

1. Connect the board to a PC and copy `BOOTLOG.BIN` from the drive that appears.
2. Open the [boot log viewer](https://ntmpowers.github.io/RP2040_PS3_AutoHEN/) and drop the copy on the page.

The viewer shows when the XMB was found and which buttons were sent. It reads the file in your browser, without uploading it.

## Building

Install the Raspberry Pi Pico extension for VS Code (Pico SDK 2.2.0), then run `build.bat`. The UF2 file is placed in the `output` folder.
