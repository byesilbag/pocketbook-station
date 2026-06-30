# Building & Installing `weather.app`

`weather.app` is a small native inkview app that runs on the PocketBook 614W. It
replaces the old browser + Pi-side SSH push: the device wakes itself from deep
sleep on a timer, pulls the image, draws it, and drops Wi-Fi — no root needed.

```
wake (SetHardTimer) → NetConnect → wait for link → download .ibm
    → DrawBitmap → NetDisconnect → re-arm timer → deep sleep
```

---

## Why it's built this way (the short version)

- **Self-wake needs the firmware.** `sreader` is not root and can't arm the RTC
  alarm; a shell `sleep` loop freezes in suspend. Only the inkview `SetHardTimer`
  API wakes the device from deep sleep without root — so it must be a compiled app.
- **The on-device JPEG/PNG decoders are broken** (`LoadJPEG` returns an all-black
  bitmap). The Pi therefore serves a **raw inkview bitmap** (`.ibm`): an 8-byte
  header + pixels at **depth 2**, which the app casts straight into `DrawBitmap`.
  `make_ibm.py` produces it.
- **Downloading:** `DownloadTo` writes an empty file here; use
  `QuickDownload`. After `NetConnect(NULL)`, poll `QueryNetwork()` until the link
  is really up (auto_connect returns early) and retry, or the first wake renders
  white.
- **Wi-Fi off:** `NetDisconnect()` works *if* called last (after the timer is
  armed and the image is drawn).

---

## Toolchain

The 614W (firmware 4.4) needs the 2014 `arm-obreey-linux-gnueabi` toolchain
(glibc 2.4 / gcc 4.1). That toolchain is a **32-bit x86 (i386)** host binary, so
the build runs in an `i386/debian` Docker image. On an aarch64 Pi that image runs
under qemu emulation — `build.sh` registers it automatically.

The SDK is cloned on the host (native git, fast) and `COPY`ed into the image, so
the image needs **no apt/network** (apt postinst scripts fail under i386
emulation).

Prerequisites on the build host (the Pi works fine):

```bash
sudo apt install docker.io git
sudo usermod -aG docker "$USER"   # then re-login
```

---

## 1. Point the app at your Pi

In `weather.c`:

```c
#define IMG_URL     "http://<pi-ip>:8888/kindle_weather.ibm"
#define REFRESH_MS  (6 * 3600 * 1000)   // refresh interval (6h)
#define DO_NETDISCONNECT 1              // drop Wi-Fi after each refresh
```

> Give the Pi a **static IP** — if it changes, the device can't fetch and you'll
> see a frozen image.

## 2. Build

```bash
./build.sh
```

This: registers qemu binfmt (non-x86 hosts), clones `blchinezu/pocketbook-sdk`
(SDK_481, sparse), builds the i386 image, compiles, and extracts `./weather.app`.
First run downloads the SDK and is slow under emulation; later builds are cached.

`file weather.app` should report `ELF 32-bit LSB ... ARM`.

The compile command (inside the container) is essentially:

```bash
/sdk/SDK_481/bin/arm-obreey-linux-gnueabi-gcc weather.c -o weather.app \
    --sysroot=/sdk/SDK_481/arm-obreey-linux-gnueabi/sysroot \
    -I.../usr/local/include -L.../usr/local/lib \
    -Wl,-rpath-link,.../usr/lib -linkview
```

## 3. Install on the device

SCP doesn't work for `sreader`; pipe the file in. Start dropbear first by tapping
`ssh-test.app` on the device once after boot.

```bash
cat weather.app | ssh -T -p 2222 -oHostKeyAlgorithms=+ssh-rsa \
    sreader@<device-ip> 'cat > /mnt/ext1/applications/weather.app'
```

(No `chmod` needed — overwriting keeps the exec bit.)

Then open **weather** from the app menu once. It refreshes itself every 6 h after
that; only a full reboot needs another tap.

---

## The Pi image pipeline

`weather.app` only draws `kindle_weather.ibm`. Keep it fresh:

```bash
# one-off
cd ~/projects/pocketbook-weather && python3 weather_image.py && python3 make_ibm.py

# cron (every 30 min)
*/30 * * * * cd ~/projects/pocketbook-weather && python3 weather_image.py && python3 make_ibm.py >> /tmp/weather_cron.log 2>&1
```

`make_ibm.py` reads `kindle_weather.png` and writes a 600×800, depth-2 `.ibm`
(~120 KB). If the device ever shows the image inverted, flip the `>> 6` mapping in
`make_ibm.py` (a comment marks the line).

---

## Debugging

The app writes a step log on the device to `/mnt/ext1/weather.log`:

```bash
ssh -T -p 2222 -oHostKeyAlgorithms=+ssh-rsa sreader@<device-ip> 'cat /mnt/ext1/weather.log'
```

A healthy cycle looks like:

```
refresh: begin
refresh: NetConnect rc=0
refresh: online=1 after 0 polls (qn=0x202)
refresh: try 0 QuickDownload ptr=0x... sz=120008
refresh: wrote 120008/120008 bytes -> ok=1
refresh: timer armed
draw_image: file=120008 read=120008 bm w=600 h=800 depth=2 scanline=150
draw_image: drawn ok
refresh: calling NetDisconnect...
refresh: NetDisconnect rc=0
refresh: end
```

You can also run the app over SSH to see its stdout (`xres/yres/bpp`, auto_connect):

```bash
ssh -T -p 2222 -oHostKeyAlgorithms=+ssh-rsa sreader@<device-ip> '/mnt/ext1/applications/weather.app'
```

Quick checks if the screen is wrong:

| Symptom | Likely cause |
|---------|--------------|
| Full black | JPEG path / decoded data is zero — make sure you're serving `.ibm` |
| Full white | `.ibm` is `depth=8` or content is blank — regenerate with `make_ibm.py` (depth 2) |
| First-launch white, fine after | Wi-Fi not ready before download — the poll+retry in `refresh()` handles this |
| Frozen / stale image | Pi IP changed, or `weather_image.py`/cron failed |
