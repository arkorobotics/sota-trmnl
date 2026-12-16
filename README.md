# SOTA spots on a TRMNL

Live [Summits On The Air](https://sota.org.uk) spots on a TRMNL e-ink display,
based on [schrockwell/trmnl-sota](https://github.com/schrockwell/trmnl-sota).

![Screen](docs/screen.png)

There are two ways to run it:

| | [`firmware/`](firmware/) (recommended) | [`server/`](server/README.md) |
|---|---|---|
| What runs where | Custom firmware on the TRMNL. Nothing else needed. | A small server on your network. The TRMNL keeps stock firmware. |
| Updates | Checks every 30 s (configurable). Redraws only when the spots change. | Device wakes every 30 s and asks the server. |
| Filters | Settings page on the device + 5 presets you cycle with the button | Environment variables |
| Model | TRMNL OG (ESP32-C3, default build) or OG gen 2 (ESP32-C5: `-e trmnl_gen2`) | Any TRMNL |

The rest of this README covers the firmware.

---

## What it does

- Checks the SOTA API's tiny `epoch` endpoint every 30 s on USB power, or every minute from deep sleep on
  battery (see [Power](#power)). It downloads spots only when the epoch has changed.
- Redraws only when the rows on screen would change. Most updates use a quick partial refresh.
  Every 10th update, or after an hour, it does a full refresh to clear ghosting.
- Shows up to 12 rows with these columns: UTC, activator, MHz, mode, summit, name, points, and **note**
  (the spot comment). Notes are tidied up:
  - App signatures such as `[sotl.as]` are removed.
  - RBNHole reports are shortened to an `RBN` tag plus `JE2YCR 22wpm 24dB`.
- A bottom bar shows the **UTC and local time** of the last update. Set the time zone on the settings page.
  While it's sleeping between checks, wakes line up with the start of each minute, so the screen redraws once a minute
  (a quick partial refresh, with a full refresh about every 30 minutes).
- Draws **new spots** white on black until the next update. Activations that went
  QRT get a `QRT` tag (or can be hidden).

### Filtering by band and mode

Filters are organised as **5 presets**. Out of the box they are *All spots*, *HF CW*,
*HF Phone*, *VHF/UHF* and *QTH* (40/20/15/10m, 2m and 70cm on CW, SSB, FM and AM).

- One preset is the **default** (★ on the settings page; *All spots* out of the box). It's what the TRMNL shows
  after power-on or a restart.
- **Press the button** on the back to move to the next preset. The header shows the
  preset's name, and dots show which of the presets is active.
- **Edit presets from your phone** at **http://sota-trmnl.local/**. Each preset has:
  - band chips (160m … 23cm, plus *Other*), with All / None / HF / VHF+ shortcuts
  - mode chips: CW, SSB, FM, AM, *Data* (FT8/FT4/PSK/RTTY…) and *Other*
  - optional callsign or summit prefixes, e.g. `W7, VE7, HB9`
- Display-wide options apply to every preset:
  - one row per activation
  - highlight new spots
  - hide RBNHole spots
  - hide activations that went QRT
  - look-back window
  - check interval

The settings page also shows a live copy of the screen.

## Flashing (one time, over USB)

### The easy way: from your web browser

You don't need to install anything. You need:
- a computer with **Chrome or Edge**. Safari and Firefox can't talk to USB devices.
- a **USB-C data cable**. Some cables only charge. If the TRMNL never shows up in step 4, try another cable.

1. **Download the firmware file** for your model from the Releases page:
   - Original TRMNL OG (ESP32-C3): `sota-trmnl-og-v….bin`
   - TRMNL OG gen 2 (ESP32-C5): `sota-trmnl-gen2-v….bin`

   Not sure which one you have? Do steps 2–4 first. The log in step 4 names the chip.
2. **Put the TRMNL into flashing mode.** Switch it off and connect it to your computer.
   Hold the **BOOT** button, switch it on, then release BOOT. If your unit has a different
   procedure, see TRMNL's guide
   [Put your TRMNL in flashing mode](https://help.trmnl.com/en/articles/11936721-put-your-trmnl-in-flashing-mode).
3. Open Espressif's web flasher at **https://espressif.github.io/esptool-js/**.
4. Under **Program**, set *Baudrate* to `460800` and click **Connect**. In the pop-up, pick the
   device (usually called *USB JTAG/serial debug unit*) and click *Connect*. The log should show `Chip is ESP32-C3`
   (or `ESP32-C5`).
5. Click **Erase Flash** and wait until it's finished (up to a minute).
6. Set *Flash Address* to **`0x0`**, choose the `.bin` file you downloaded, and click **Program**.
   Wait for the progress bar to finish.
7. **Switch the TRMNL off and on again** without holding BOOT. Continue with [First boot: Wi-Fi setup](#first-boot-wi-fi-setup).

Erasing wipes the stock TRMNL firmware. You can put it back at any time with TRMNL's own flasher
(see [Going back to stock](#going-back-to-stock-trmnl-firmware)).

### With the flash script (macOS / Linux)

`firmware/tools/flash.sh` walks you through it. It finds esptool, waits for the TRMNL to appear in
flashing mode, offers to back up the stock firmware to `backup/`, then erases the chip and writes everything.
Afterwards it tells you to power-cycle the TRMNL.

```sh
cd firmware
tools/flash.sh                                  # build from source and install (OG / ESP32-C3)
tools/flash.sh --gen2                           # the same for the gen 2 (ESP32-C5)
tools/flash.sh ~/Downloads/sota-trmnl-og-v1.6.1.bin   # install a release image, no build needed
tools/flash.sh --update                         # later updates: keeps Wi-Fi and presets
```

Building from source needs PlatformIO. To install a release image you only need esptool
(`pip install esptool`) if you don't have PlatformIO. `--update` checks the device first. If it still has the stock
firmware, which would leave it booting TRMNL's app and unable to save Wi-Fi, the script refuses and
asks for a clean install instead. Run `tools/flash.sh --help` for all options.

### With PlatformIO (for developers)

You need [PlatformIO](https://platformio.org/install/cli) (the CLI or the VS Code extension)
and a USB-C data cable.

**Getting `pio` on your PATH.** The VS Code extension installs PlatformIO in its own Python
environment at `~/.platformio/penv` and doesn't add it to your shell. So in an ordinary terminal
you'll see `pio: command not found`. Pick one of these:

```sh
source ~/.platformio/penv/bin/activate     # this terminal only; type `deactivate` to leave
export PATH="$PATH:$HOME/.platformio/penv/bin"   # put this in ~/.zshrc or ~/.bash_profile to keep it
```

Or, in VS Code, open the PlatformIO sidebar and choose *Quick Access → Miscellaneous → New Terminal*.
That terminal already has `pio`. Run every `pio` command from the `firmware/` folder, which holds `platformio.ini`.

```sh
cd firmware
pio run                       # build only; original OG (ESP32-C3). Add -e trmnl_gen2 for the gen 2 (ESP32-C5)
```

1. **Put the TRMNL into flashing mode.** Switch it off and connect it to your computer.
   Hold the **BOOT** button, switch it on, then release BOOT. If your unit has a different
   procedure, see TRMNL's guide
   [Put your TRMNL in flashing mode](https://help.trmnl.com/en/articles/11936721-put-your-trmnl-in-flashing-mode).
2. **Back up the stock firmware** (optional but recommended):
   ```sh
   pio pkg exec -p tool-esptoolpy -- esptool.py read_flash 0 0x400000 trmnl-stock-backup.bin   # 0x800000 on gen 2
   ```
3. **Erase and flash:**
   ```sh
   pio run -t erase
   pio run -t upload
   ```
   `upload` writes the bootloader, partition table, boot selector (`boot_app0.bin` at `0xe000`)
   and the app (`0x10000`).
4. **Switch the TRMNL off and on again** (without holding BOOT). After a USB upload it often stays in
   download mode until you do. Watch the logs with `pio device monitor`.

> **Don't skip the erase on a TRMNL that still runs stock firmware.** If you write only the app
> (the `…-update.bin`, or the app at `0x10000`), two things go wrong:
>
> - **It keeps showing the TRMNL screen.** The ESP32 has two app slots, and a small boot record
>   (`otadata`, at `0xe000`) says which one to start. A factory-fresh TRMNL has usually updated itself
>   over the air, so its boot record points at the *second* slot, not the first one where sota-trmnl goes.
> - **Wi-Fi setup comes back after every restart.** The stock firmware's data fills the settings
>   area (NVS), so sota-trmnl can't save your Wi-Fi password.
>
> The fix for both is a clean install: Erase Flash plus the full image at `0x0` in the browser, or
> `pio run -t erase` then `pio run -t upload`.

### First boot: Wi-Fi setup

![Setup screen](docs/setup.png)

The screen tells you to join the **SOTA-TRMNL** Wi-Fi network from your phone. A setup page
opens (if it doesn't, browse to http://192.168.4.1). Pick your network, enter the password,
and the device restarts and starts showing spots.

To change Wi-Fi later, **hold the button for 5 seconds**, or use *Forget Wi-Fi* on the settings page.

### Later updates

Updates are installed **over USB only**. The firmware has no over-the-air update listener and no
firmware upload page. To update from the browser, download the `…-update.bin` file for your model and repeat the steps, but
**skip Erase Flash** and use Flash Address **`0x10000`**. That keeps your Wi-Fi and presets. (The full image
at `0x0` also works, but it resets them.) With the script, run `tools/flash.sh --update` (add `--gen2` for the gen 2). With PlatformIO, run `pio run -t upload` again (`-e trmnl_gen2` for the gen 2).
If it doesn't start afterwards, switch it off and on.

The `…-update.bin` file is only for a device that **already runs sota-trmnl**. On a TRMNL still running
stock firmware, use the full image at `0x0` after Erase Flash. Otherwise it keeps booting the stock firmware (see the note above).

### Making a release

`firmware/tools/make_release.sh` builds both models and writes `firmware/release/sota-trmnl-og-v<version>.bin`
and `sota-trmnl-gen2-v<version>.bin`. Each one is a single image (bootloader, partition table and app) that
gets flashed at `0x0`. It also writes an app-only `…-update.bin` for each model, which gets flashed at `0x10000`.
Attach all four files to a GitHub release.

### Going back to stock TRMNL firmware

Use TRMNL's browser flasher at https://trmnl.com/flash, or restore your backup:

```sh
pio pkg exec -p tool-esptoolpy -- esptool.py write_flash 0 trmnl-stock-backup.bin
```

## Power

The **Power** setting on the settings page picks how the device runs.

**Original OG (ESP32-C3):** the board can't tell whether USB power is connected, so it defaults to
**sleeping between checks**: it wakes every minute, on battery or USB. If it lives on a charger,
switch it to **Always on** for 30-second checks and a settings page that's always reachable. The
battery level comes from the battery voltage. It's approximate, and reads 100% while charging.

**OG gen 2 (ESP32-C5):** the default is **Automatic**, which uses the charger chip to switch modes:

| | On USB power | On battery |
|---|---|---|
| How it runs | Always on: stays on Wi-Fi and checks every 30 s | Deep-sleeps and wakes **every minute** to check |
| Settings page | Always reachable | Reachable for 3 minutes after a button press (or after power-on) |
| Button | Next preset, instantly | Wakes it, switches to the next preset, stays awake for 3 min |
| Battery life | (charging) | Roughly 1–2 weeks at 1 min, about 2 months at 5 min |

The battery-life figure is an estimate, not a measurement. Most of the energy goes into joining Wi‑Fi
on each wake, so a longer interval helps a lot. A wake where nothing changed doesn't touch the display.
The current screen and the "new spot" tracking are kept in memory that survives deep sleep.
To save time on each wake, it also remembers which access point it joined last.

The other modes are **Always on** and **Always sleep between checks**.

When it's sleeping, the device also handles these cases:
- **Low battery (≤3%):** it shows *Battery low* and checks only once an hour until you plug it in.
- **Wi‑Fi setup hotspot:** on battery it gives up after 10 minutes to save power. Press the button to start it again.
- **Settings page left open:** the page's background refresh doesn't keep the device awake. Only using the page does
  (loading it, tapping, typing or saving), so a forgotten browser tab lets it go back to sleep within 2 minutes.

**Diagnostics.** The *Recent events* section of the settings page lists boots, button presses and errors. It also has:
- **Every wake**, roughly the last 2 hours: the time, cause, battery voltage, time awake, and whether it redrew or downloaded.
  This lives in memory that survives deep sleep but not a flat battery.
- **Battery every 15 min**, the last 12 hours, plus a "last seen alive" record. These are stored in flash, so after the
  battery runs flat and you plug it back in, the page still shows when it stopped and at what voltage.

The header shows the battery's **state of charge** (e.g. `67%` and a battery icon). On the gen 2 it comes from the
fuel gauge, with a ⚡ when it's on USB power. On the original OG it's estimated from the battery voltage.

## Developing

The drawing code is plain C++ with no Arduino dependencies:
- `canvas` is the 1-bit framebuffer and font renderer.
- `layout` builds the screens.
- `spots` does the filtering.

That means you can preview changes on your computer without flashing:

```sh
firmware/tools/preview.sh                       # downloads live spots, writes firmware/preview.png
NEW=2 BANDS=HF MODES=CW firmware/tools/preview.sh
SCREEN=setup firmware/tools/preview.sh
```

Fonts are Barlow Semi Condensed (SIL OFL), converted to 1-bit bitmaps by `firmware/tools/bake_fonts.py`.
Each glyph is drawn anti-aliased and then thresholded, and number columns get fixed-width digits. Run it
again after changing sizes.

| File | Purpose |
|---|---|
| `src/main.cpp` | Wi-Fi, setup portal, polling, redraw logic, button, web routes (no OTA) |
| `src/epd.cpp` | Display driver glue ([bb_epaper](https://github.com/bitbank2/bb_epaper), same as the official firmware) |
| `src/board.h` | Pin maps for the OG and gen 2, taken from the official firmware's board table |
| `src/web_page.h` | The settings page |
| `src/settings.cpp` | Presets and options, stored in flash (NVS) |
