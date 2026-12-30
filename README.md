# RP2040 PS3 AutoHEN

Firmware for an RP2040 board (e.g. RP2040 Zero) that enables PS3HEN automatically when the PS3 starts, and refreshes webMAN MOD at the press of a button.

For PS3 consoles with PS3HEN installed.

## Setup

1. Hold the BOOT button while connecting the board to a PC, then copy `RP2040_PS3_AutoHEN.uf2` to the drive that appears.
2. Connect the board to the **right-hand USB port** of the PS3. No other USB drive may take the first slot (`/dev_usb000`).
3. Start the PS3.

## Features

### Automatic PS3HEN
Enables HEN when the XMB has loaded. Don't press other buttons while the LED is blue.

### Refresh button
Press BOOT to run **Refresh XML + Reload XMB** in webMAN MOD. May not work while a DualShock 3 is connected.

## LED indicators

| Color | Meaning |
|-------|---------|
| 🟡 Yellow | Waiting for the XMB |
| 🔵 Blue | XMB found or BOOT pressed: connecting and sending the buttons |
| 🟢 Green | Done (shown for 3 seconds) |
| 🔴 Red | Error: the PS3 did not accept the controller |
| ⚫ Off | Idle |

## Troubleshooting

Connect the board to a PC and copy `BOOTLOG.BIN` from the drive that appears. It holds a log of the last 16 starts.

## Building

Install the Raspberry Pi Pico extension for VS Code (Pico SDK 2.2.0), then run `build.bat`. The UF2 file is placed in the `output` folder.
