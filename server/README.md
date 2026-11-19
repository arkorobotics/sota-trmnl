# SOTA spots on TRMNL: self-hosted server (alternative)

> The recommended route is now the standalone firmware in [`../firmware`](../README.md). This server is for TRMNLs that keep the stock firmware.

A small "Bring Your Own Server" (BYOS) for a TRMNL e-ink display. It shows recent
[Summits On The Air](https://sota.org.uk) spots, based on
[schrockwell/trmnl-sota](https://github.com/schrockwell/trmnl-sota). It skips
trmnl.com's 15-minute plugin minimum because your TRMNL talks to this server
directly.

How it works:

- The server polls the SOTA API every 15 s and renders an 800×480 1-bit BMP.
- Each image is named after a hash of the spots on it.
- The TRMNL wakes every 30 s and calls `GET /api/display`. If the filename hasn't
  changed, the firmware skips the redraw, so the screen only flashes when the
  spot list changes.
- Spots that arrived since the previous screen are drawn as inverted (white on black) rows.

## 1. Run the server

You need Python 3.9+ and Pillow, on any machine on the same network as the TRMNL that
stays on (a Raspberry Pi, a NAS or a home server):

```sh
pip install -r requirements.txt
python3 server.py
```

Open http://localhost:2300/ to see a live preview of what the device will show.

Find the machine's LAN IP (macOS: `ipconfig getifaddr en0`, Linux: `hostname -I`),
e.g. `192.168.1.50`. The device will use `http://192.168.1.50:2300`.

### Options (environment variables)

| Variable            | Default | Meaning |
|---------------------|---------|---------|
| `PORT`              | `2300`  | HTTP port |
| `REFRESH_SECONDS`   | `30`    | How often the device wakes and checks |
| `SOTA_POLL_SECONDS` | `15`    | How often the server asks SOTA for spots |
| `VIEW`              | `spots` | `spots` or `alerts` (upcoming activations) |
| `BANDS`             |         | e.g. `40m,20m,2m` (spots only) |
| `MODES`             |         | e.g. `CW,SSB,FM` (spots only) |
| `PREFIXES`          |         | e.g. `W7,HB9`: matches callsigns or summit refs |
| `EXCLUDE_RBN`       | `no`    | `yes` hides automated RBNHole spots |
| `HIGHLIGHT_NEW`     | `yes`   | Invert rows for spots that are new since the last screen |
| `PUBLIC_URL`        |         | Override the base URL used in `image_url` (needed behind a reverse proxy) |
| `FONT_PATH` / `BOLD_FONT_PATH` | auto | TTF fonts; it uses DejaVu or Arial if found |

Example: `BANDS=20m,40m MODES=CW EXCLUDE_RBN=yes python3 server.py`

## 2. Point the TRMNL at it (no flashing needed)

Recent firmware has a custom-server setting built into its Wi-Fi setup portal:

1. Hold the device's button for **5–15 seconds**, then release. This makes it
   forget its Wi-Fi. (Holding for **15 s or more** wipes everything, which also works.)
2. The TRMNL starts a Wi-Fi hotspot called **TRMNL**. Join it from your phone or
   laptop, and the setup page opens.
3. Go to **Advanced Settings → Server → API server** and enter
   `http://192.168.1.50:2300` (your IP). Use `http://` and no trailing slash.
4. Go back, pick your home Wi-Fi network and enter the password.
5. The device calls `/api/setup`, then `/api/display`. You should see lines like
   `setup from …` and `display poll …` in the server's output, and the spots appear.

To return to trmnl.com later, do the same steps and set the server back to
`https://trmnl.app` (or clear it).

### If your firmware has no "Server" option

Update the firmware with the browser-based **Flash Assistant** at https://trmnl.com/flash
(Chrome/Edge, over USB-C). If the browser doesn't detect the device, put it in flashing mode:
switch it off, hold the **BOOT** button, switch it on, then let go. After flashing, go back to step 2.

## 3. Keep it running

- **Power:** waking every 30 s uses roughly 30× more battery than a 15-minute refresh.
  Expect the battery to last days, not months, so keep the TRMNL on USB power.
- **Run the server on boot:** use a systemd unit on Linux, for example:

  ```ini
  # /etc/systemd/system/trmnl-sota.service
  [Service]
  WorkingDirectory=/home/pi/sota-trmnl
  ExecStart=/usr/bin/python3 server.py
  Environment=EXCLUDE_RBN=yes
  Restart=always
  [Install]
  WantedBy=multi-user.target
  ```

  Then run `sudo systemctl enable --now trmnl-sota`.
- **Static IP:** give the server a DHCP reservation so the URL saved on the device keeps working.

## Endpoints

| Path                 | Used by | Purpose |
|----------------------|---------|---------|
| `GET /api/setup`     | device  | Pairing; returns an api key and friendly id |
| `GET /api/display`   | device  | Returns `image_url`, `filename` and `refresh_rate` |
| `POST /api/log`      | device  | Device logs, printed to the server's output |
| `GET /images/*.bmp`  | device  | The rendered screen |
| `GET /`              | you     | Live preview in a browser |
| `GET /healthz`       | you     | Current filename and last error |

The server has no authentication, so anyone on your LAN can view the screen. Don't
expose it to the internet as-is.
