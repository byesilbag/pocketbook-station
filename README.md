# PocketBook 614W — E-Ink Weather Display

A weekend project that turns a PocketBook 614W e-reader into an always-on,
battery-friendly weather display: current conditions, a 3-day forecast,
BBC Türkçe headlines, and personal notes, rendered as a clean black-and-white
image on e-ink.

A Raspberry Pi generates the image; the e-reader runs a small native app that
**wakes itself from deep sleep every few hours**, pulls the latest image over
Wi-Fi, draws it, turns Wi-Fi back off, and goes back to sleep — all with no root
on the device.

![screenshot](images/pocketbook.jpeg)

---

## How It Works

```
┌──────────────────────────┐                ┌────────────────────────────┐
│      Raspberry Pi        │                │     PocketBook 614W        │
│                          │                │                            │
│  weather_image.py  ──▶ kindle_weather.png │  weather.app (native)      │
│  make_ibm.py       ──▶ kindle_weather.ibm │   on a 6h SetHardTimer:    │
│  server.py  (HTTP :8888) │◀──── HTTP ─────│   wake → NetConnect →      │
│  notes_server.py (:8889) │   (pulls .ibm) │   download .ibm → draw →   │
│                          │                │   NetDisconnect → sleep    │
└──────────────────────────┘                └────────────────────────────┘
         ▲
         │ browser (add notes)
┌──────────────────────────┐
│   Phone / any device     │
└──────────────────────────┘
```

Every 30 minutes a cron job regenerates the image on the Pi. The PocketBook
pulls it on **its own** schedule (default every 6 hours) using the firmware's
`SetHardTimer`, which wakes the device from deep sleep. Between refreshes the
device is suspended with Wi-Fi off, so a charge lasts a long time.

---

## Why a native app (and not the browser)?

The first version used the device's built-in browser, auto-refreshed by the Pi
pushing an SSH command every 30 minutes. That kept the device awake and Wi-Fi
permanently connected — which drained the small 1300 mAh battery in a day or two.

To fix that, the device has to **sleep** between refreshes and **wake itself** on
a timer. On this locked-down firmware (4.4) that is only possible from a compiled
inkview app:

- `sreader` is not root and **cannot** arm the RTC wake alarm
  (`/sys/class/rtc/rtc0/wakealarm` is root-only; `/dev/rtc0` is writable but the
  RTC isn't registered as a PM wakeup source).
- A shell `sleep` loop doesn't work — userspace freezes in deep sleep, so the
  timer never advances.
- `ifconfig`/`wl`/`wpa_cli` all need root; the setuid `suspend` binary is broken
  on this kernel (`/dev/apm_bios` is missing).

The inkview **`SetHardTimer`** API hands the wake to the firmware's privileged
process, so it works with no root. `NetConnect`/`NetDisconnect` likewise toggle
Wi-Fi without root. That's why the solution is a small C app, `weather.c`.

---

## The image format gotcha

The on-device JPEG/PNG decoders on this firmware are broken: `LoadJPEG` returns a
valid-sized but **all-black** bitmap. So the Pi converts the PNG into a **raw
inkview bitmap** (`make_ibm.py` → `kindle_weather.ibm`): an 8-byte header
(`u16 width, height, depth, scanline`, little-endian) plus pixel data, at
**depth 2** (4 gray levels, the depth `DrawBitmap` renders reliably here). The
app downloads this and feeds it straight to `DrawBitmap` — no decoding on device.

---

## Features

- Current weather: temperature, feels like, humidity, wind, sunrise/sunset, pressure
- 3-day forecast with weather icons
- BBC Türkçe news headlines
- Personal notes (editable from any browser on the LAN); saving a note
  regenerates the image + `.ibm` immediately
- Self-waking auto-refresh every 6 hours — fully hands-off
- Wi-Fi off and CPU suspended between refreshes (battery-friendly)
- SSH access to the device for installing/updating the app (no root needed)

---

## The Device

**PocketBook 614W** — a budget 6" e-reader from ~2014, firmware 4.4 on Linux.
600×800 E-Ink (4-bit / 16-gray panel, `bpp=4`), Wi-Fi, ~256 MB RAM, 1 GHz ARM,
1300 mAh battery. There is no official root/SSH; firmware is capped at 4.4 (the
`pbjb` jailbreak only supports 5.x), so the approach below works without root.

---

## Repository layout

| File | Runs on | Purpose |
|------|---------|---------|
| `weather.c` | PocketBook | Native inkview app: self-wake, download `.ibm`, draw, Wi-Fi off |
| `weather_image.py` | Pi | Fetch weather + news, render `kindle_weather.png` (+ `.jpg`) |
| `make_ibm.py` | Pi | Convert the PNG → `kindle_weather.ibm` (raw 2-bit inkview bitmap) |
| `server.py` | Pi | HTTP server (port 8888) serving the image folder |
| `notes_server.py` | Pi | Notes web UI (port 8889); regenerates image + `.ibm` on save |
| `ssh-test.app` | PocketBook | Starts dropbear (SSH) — run once after each boot |
| `Dockerfile`, `build.sh` | Pi | Cross-compile `weather.c` → `weather.app` |

---

## SSH without root

Used here only to **install/update** `weather.app` (the display itself needs no
SSH). PocketBook runs `.app` shell scripts from `applications/` as `sreader`, and
ships `dropbear` in `/sbin/`. `ssh-test.app` generates a host key in `/tmp` and
starts dropbear with `-G <ip>` (passwordless login from a specific IP). Caveats:

- Run `ssh-test.app` once from the app menu after each reboot.
- No PTY (`ssh -T` only); SCP doesn't work — transfer files with
  `cat file | ssh ... 'cat > /path'`.
- Autostart via `/mnt/secure/runonce/` is firmware-5.x only, so the one tap after
  reboot is unavoidable.

See `ssh-test.app` for the host-key / `-G` setup.

---

## Setup

### 1. Raspberry Pi (image server)

```bash
sudo apt install fonts-dejavu
pip3 install requests Pillow --break-system-packages
```

Edit `weather_image.py` for your location/feeds (`LOCATION_QUERY`, `BBC_RSS`,
paths). Run the services (install as systemd units for production):

```bash
python3 server.py        # serves the folder on :8888
python3 notes_server.py  # notes UI on :8889
```

Cron to refresh the image + `.ibm` every 30 minutes:

```
*/30 * * * * cd ~/projects/pocketbook-weather && python3 weather_image.py && python3 make_ibm.py >> /tmp/weather_cron.log 2>&1
```

### 2. Build `weather.app` (on the Pi)

The 614W needs the 2014 `arm-obreey-linux-gnueabi` toolchain (32-bit x86),
wrapped in Docker so it runs under qemu emulation on the Pi. Set `IMG_URL` in
`weather.c` to your Pi's `http://<ip>:8888/kindle_weather.ibm`, then:

```bash
./build.sh    # registers qemu, clones the SDK, cross-compiles -> ./weather.app
```

See `BUILD.md` for details.

### 3. Install on the device

```bash
# start dropbear first: tap ssh-test.app on the device once
cat weather.app | ssh -T -p 2222 -oHostKeyAlgorithms=+ssh-rsa \
    sreader@<device-ip> 'cat > /mnt/ext1/applications/weather.app'
```

Then open **weather** from the app menu once. From then on the device refreshes
itself every 6 hours with no interaction (only a full reboot needs one tap).

---

## Configuration (`weather.c`)

| Macro | Meaning |
|-------|---------|
| `IMG_URL` | URL of `kindle_weather.ibm` on the Pi |
| `REFRESH_MS` | Refresh interval (default `6 * 3600 * 1000` = 6 h) |
| `DO_NETDISCONNECT` | `1` = drop Wi-Fi after each refresh (battery) |

A debug log is written on the device to `/mnt/ext1/weather.log`.

---

## Known limitations

- After a full reboot you must tap `ssh-test.app` (for SSH) and `weather.app`
  (to restart the display loop) once — no root-free autostart on firmware 4.4.
- The on-device JPEG/PNG decoders don't work; the raw `.ibm` path is required.
- A new note appears on the device only at the next refresh (or when you wake the
  device) — a sleeping device can't be pushed to.
- While the device sleeps it's unreachable over SSH (Wi-Fi off); wake it to update
  the app.

---

## Credits

- Weather image generation based on [melihkarakelle/kindle4-weather-display](https://github.com/melihkarakelle/kindle4-weather-display)
- Weather data from [wttr.in](https://wttr.in)
- inkview API reference: [dennwc/inkview](https://github.com/dennwc/inkview); SDK: [blchinezu/pocketbook-sdk](https://github.com/blchinezu/pocketbook-sdk)
