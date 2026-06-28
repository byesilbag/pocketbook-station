# PocketBook 614W — E-Ink Weather Display

A weekend project that turns a PocketBook 614W e-reader into a always-on weather display, showing current conditions, a 3-day forecast, BBC Türkçe headlines, and personal notes — all rendered as a clean black-and-white image on e-ink.

Inspired by [melihkarakelle/kindle4-weather-display](https://github.com/melihkarakelle/kindle4-weather-display), which does the same thing for a Kindle 4 NT. The weather image generation script is directly based on that project, adapted for Turkish locale and this setup.

![screenshot](images/pocketbook.jpeg)
---

## How It Works

A Raspberry Pi runs two services:

- A **weather image generator** that fetches data from [wttr.in](https://wttr.in) and BBC Türkçe RSS, renders a 600×800 B&W PNG, and serves it over HTTP.
- A **notes web server** that lets you add short personal notes (visible on the display) from any device on the local network.

Every 30 minutes, the Pi regenerates the image and triggers the PocketBook's built-in browser to reload the page. The e-reader stays on the local network and displays the latest image without any interaction needed.

---

## Features

- Current weather: temperature, feels like, humidity, wind, sunrise/sunset, pressure
- 3-day forecast with weather icons
- BBC Türkçe news headlines
- Personal notes section (editable via web UI from phone or any browser)
- Auto-refresh every 30 minutes
- Power-off screen also shows the weather image (as a BMP logo)
- SSH access to the device for remote management

---

## The Device

**PocketBook 614W** — a budget 6" e-reader from around 2014, running firmware 4.4 on Linux. It has Wi-Fi, a 600×800 E-Ink Pearl display, 256MB RAM, and a 1GHz ARM CPU.

There is no official way to get root or SSH on this device. The popular [pbjb](https://github.com/ezdiy/pbjb) jailbreak tool only supports firmware 5.x (PB62x/740 series), and the 614W is capped at firmware 4.4 — a completely different kernel and SDK. So the approach here is different.

---

## How SSH Was Achieved (Without Root)

Since pbjb doesn't support firmware 4.x, a different path was needed:

1. PocketBook allows placing `.app` shell scripts in the `applications/` folder on internal storage — these appear in the app menu and run as the `sreader` user.
2. The device ships with `dropbear` (SSH server) in `/sbin/`, but it won't start without a host key and has no writable home directory for `sreader` (`HOME=/`, read-only filesystem).
3. By generating a host key on the host machine, encoding it as base64, and embedding it in a startup script, dropbear can be started with the key written to `/tmp/`.
4. The `-G <ip>` flag on this old version of dropbear (2014.65) allows passwordless login from specific IP addresses, bypassing the need to write `authorized_keys` to a read-only path.
5. SCP doesn't work (SFTP subsystem is permission-denied for `sreader`), so file transfers are done via `cat file | ssh ... 'cat > /path'`.
6. PTY allocation fails (can't chown `/dev/pts`), so all SSH commands use `ssh -T`.

The startup script lives in `applications/ssh-test.app` and must be run manually once after each reboot. Attempts to autostart it via `/mnt/secure/runonce/` (which works on firmware 5.x) did not work on 4.4.

---

## Architecture

```
┌─────────────────────┐         ┌──────────────────────┐
│   Raspberry Pi      │         │   PocketBook 614W    │
│                     │         │                      │
│  weather_image.py   │──HTTP──▶│  Built-in browser    │
│  (port 8888)        │         │  (auto-refreshed)    │
│                     │         │                      │
│  notes_server.py    │──SSH───▶│  dropbear (port 2222)│
│  (port 8889)        │         │                      │
└─────────────────────┘         └──────────────────────┘
         ▲
         │ browser
┌─────────────────────┐
│  Phone / any device │
│  (notes web UI)     │
└─────────────────────┘
```

---

## Requirements

### Raspberry Pi (or any always-on Linux machine)

- Python 3
- `Pillow` — image generation
- `requests` — HTTP calls
- `DejaVu Sans` fonts — Turkish character support (`fonts-dejavu` package)
- `dropbear` — only needed on the host if you want to generate a host key locally (`brew install dropbear` on Mac, `apt install dropbear` on Linux)

```bash
sudo apt install fonts-dejavu
pip3 install requests Pillow --break-system-packages
```

### PocketBook 614W

- Firmware 4.4.x
- Wi-Fi connection
- No additional software needed — uses built-in dropbear and browser

---

## Setup

### 1. Clone and configure

```bash
git clone https://github.com/yourusername/pocketbook-weather
cd pocketbook-weather
```

Edit `weather_image.py`:
```python
LOCATION_QUERY = "YourCity,Country"
LOCATION_LABEL = "Your City"
TIDE_RSS = ""   # leave empty unless you want tide times
BBC_RSS = "https://www.bbc.co.uk/turkce/index.xml"  # or any RSS feed
OUTPUT_PATH = "/path/to/pocketbook-weather/kindle_weather.png"
```

### 2. Generate a host key for dropbear

```bash
dropbearkey -t rsa -f /tmp/pb_host_key
base64 -i /tmp/pb_host_key | tr -d '\n'
```

Embed the base64 output into `ssh-test.app`.

### 3. Set up the PocketBook

- Copy `ssh-test.app` to the `applications/` folder on the device (create it if it doesn't exist)
- Connect to Wi-Fi on the device
- Run `ssh-test.app` from the app menu
- Open the browser and navigate to `http://<pi-ip>:8888/`

### 4. Start services on Pi

Test manually first:

```bash
python3 weather_image.py
python3 server.py        # weather image HTTP server on port 8888
python3 notes_server.py  # notes web UI on port 8889
```

For production, install as systemd services so they start automatically on boot:

**`/etc/systemd/system/pb-weather.service`**
```ini
[Unit]
Description=PocketBook Weather Server
After=network.target

[Service]
User=<your-user>
ExecStart=/usr/bin/python3 /path/to/pocketbook-weather/server.py
Restart=always

[Install]
WantedBy=multi-user.target
```

**`/etc/systemd/system/pb-notes.service`**
```ini
[Unit]
Description=PocketBook Notes Server
After=network.target

[Service]
User=<your-user>
ExecStart=/usr/bin/python3 /path/to/pocketbook-weather/notes_server.py
Restart=always

[Install]
WantedBy=multi-user.target
```

Enable and start both:

```bash
sudo systemctl enable pb-weather pb-notes
sudo systemctl start pb-weather pb-notes
```

### 5. Set up cron jobs on Pi

```bash
crontab -e
```

```
*/30 * * * * python3 /path/to/weather_image.py >> /tmp/weather_cron.log 2>&1
*/30 * * * * ssh -T -p 2222 -oHostKeyAlgorithms=+ssh-rsa -i /home/user/.ssh/pb_key -oStrictHostKeyChecking=no sreader@<pocketbook-ip> 'setsid /ebrmain/bin/browser.app "http://<pi-ip>:8888/" > /tmp/browser.log 2>&1 &'
```

---

## Notes Web UI

Access `http://<pi-ip>:8889` from any device on the local network. Each line becomes a separate note on the display (max 3 lines). Saving a note immediately regenerates the weather image and refreshes the PocketBook.

---

## Power-Off Screen

The weather image is also written as a BMP logo to the device, so it appears when the device is fully powered off. The PocketBook 614W uses a 4-bit palette BMP at 600×800. See the BMP conversion notes in the setup section for how to convert and transfer the image manually.

---

## Known Limitations

- SSH must be started manually after each reboot (tap `ssh-test.app` once)
- No interactive SSH shell (PTY allocation fails for non-root user)
- File transfer via SCP doesn't work; pipe-based transfer is used instead
- `meta refresh` in HTML is not supported by the PocketBook browser; the Pi triggers a refresh via SSH instead
- Weather icons require `weathericons.ttf` (not included); falls back to simple circles
- The device's sleep screen (the animated "zzz" bubble) cannot be changed without root

---

## Credits

- Weather image generation based on [melihkarakelle/kindle4-weather-display](https://github.com/melihkarakelle/kindle4-weather-display)
- Weather data from [wttr.in](https://wttr.in)
- SSH/root approach inspired by [ezdiy/pbjb](https://github.com/ezdiy/pbjb) (though pbjb itself does not support this device)
