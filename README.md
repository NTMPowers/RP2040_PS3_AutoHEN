# RP2040 PS3 AutoHEN

Firmware for an RP2040 board (e.g. RP2040 Zero) that enables PS3HEN automatically when the PS3 starts, and refreshes webMAN MOD at the press of a button.

For PS3 consoles with PS3HEN installed.

## Setup

1. Hold the BOOT button while connecting the board to a PC, then copy `RP2040_PS3_AutoHEN.uf2` to the drive that appears.
2. Connect the board to the **right-hand USB port** of the PS3. No other USB drive may take the first slot (`/dev_usb000`).
3. Start the PS3.

## Features

### Automatic PS3HEN
There is no fixed delay. The Game menu that PS3HEN installs looks for a file named `external.xml` on the first USB drive, so the board uses that to see when the XMB is loading:

1. It starts as a tiny read-only USB stick with an empty `external.xml`.
2. When the PS3 reads that file, it switches to a controller.
3. It sends Left, Left, X to select **Enable HEN**, then disconnects, so it takes no controller slot while you play.

If the PS3 checks its disk first, the board waits until that is done. If the file is never read, it presses nothing.

Don't press other buttons while the LED is blue, as that moves the cursor. The board tries once per start.

### Refresh button
Pressing BOOT connects the board as a controller, sends **SELECT + L3 + L1 + R1** (**Refresh XML + Reload XMB** in webMAN MOD), and disconnects again. Presses are ignored while the LED is blue.

**Known limit:** the button is made for a PS3 with only a BD Remote connected. webMAN MOD listens to one controller at a time, the lowest-numbered one that is sending data, so it can miss the button while a DualShock 3 is connected.

## LED indicators

| Color | Meaning |
|-------|---------|
| 🟡 Yellow | Waiting for the XMB |
| 🔵 Blue | XMB found or BOOT pressed: connecting and sending the buttons |
| 🟢 Green | Done (shown for 3 seconds) |
| 🔴 Red | Error: the PS3 did not accept the controller |
| ⚫ Off | Idle |

## Troubleshooting

The board saves what the PS3 did over USB during the last 16 starts. Connect it to a PC and copy `BOOTLOG.BIN` from the drive that appears.

If the USB port keeps its power while the PS3 restarts, reconnect the board so that it starts over.

## Building

Install the Raspberry Pi Pico extension for VS Code (Pico SDK 2.2.0), then run `build.bat`. The UF2 file is placed in the `output` folder.
