# dashboard

A status screen for the **M5Stack Cardputer Zero**'s built-in 320x170 display. When HDMI is plugged in, the desktop moves to the HDMI monitor and this dashboard takes over the little screen, showing live system stats over a background image.

![dashboard background](dashboard.png)

## What it shows

Refreshed every 5 seconds:

| Line | Source |
|---|---|
| `CPU: 12%` | `/proc/stat` (usage since the last frame; the first frame shows `...`) |
| `RAM: 191/349 MB` | `/proc/meminfo` (MemTotal minus MemAvailable) |
| `DISK: 11.9/28.1 GB` | `statvfs("/")` |
| `BAT: 87%`, `87% CHG`, `100% FULL` | the first `/sys/class/power_supply/*` whose `type` is `Battery` (the bq27220 fuel gauge); `N/A` if there is none |
| `LAN: 192.168.1.20` | `hostname -I` (first address) |
| `WAN: x.x.x.x` | `curl -4 -s --max-time 2 ifconfig.me` |

Below that, a fixed message: `DESKTOP ACTIVE: UNPLUG HDMI FOR HANDHELD MODE`.

Note: the WAN line contacts **ifconfig.me** every 5 seconds to look up your public IP.

## How it works

- Draws a 320x170 frame in memory (RGB565, 16-bit) and writes the whole frame to `/dev/fb0` with `write()`.
- The background (border, logo box and Debian logo) comes from `/usr/share/akrex/images/dashboard.raw`, loaded fresh each frame, then the text is drawn over it.
- Text uses the built-in 8x8 bitmap font in `font.h`. It only has these characters: space, `- . : % /`, `0-9` and `A-Z`, so keep any new text **uppercase**.
- While running it hides the tty1 console cursor, so it can't blink over the dashboard.
- **Clean exit:** on SIGTERM, SIGINT (Ctrl+C) or SIGHUP it stops within 0.1 s, blanks the screen to black, and turns the tty1 cursor back on. Without this, the last frame would be left on the screen as garbage.

## Requirements

- A Linux framebuffer at `/dev/fb0` that is **320x170, 16 bits per pixel** (the Cardputer Zero panel). On other screens the picture will be wrong.
- Root, for `/dev/fb0` and `/dev/tty1`.
- `curl` and `hostname` for the network lines.
- `/usr/share/akrex/images/dashboard.raw` (without it you get text on black).

## Files

| File | What it is |
|---|---|
| `dashboard.c` | the program |
| `font.h` | 8x8 bitmap font |
| `dashboard.png` | the background art (edit this one) |
| `dashboard.raw` | the same art converted to RGB565, which is what the program actually loads |
| `cardputer-dashboard/` | the Debian package tree, laid out the way it installs (see below) |

### The package tree

```
cardputer-dashboard/
├── DEBIAN/
│   ├── control                  package name, version, arch (arm64)
│   ├── postinst                 udev reload, systemd daemon-reload, enable + start hdmi-monitor
│   └── postrm                   stop + disable hdmi-monitor, udev reload
├── etc/
│   ├── systemd/system/hdmi-monitor.service
│   └── xdg/labwc/environment.d/cardputer-dashboard.env    keeps the desktop on HDMI only
└── usr/
    ├── lib/udev/rules.d/70-cardputer-hdmi-gpu.rules       /dev/dri/hdmi-gpu link for the HDMI GPU
    ├── local/bin/dashboard                                 the compiled program (arm64)
    ├── local/bin/hdmi-monitor                              HDMI plug/unplug handler
    ├── share/akrex/images/dashboard.raw                    background art
    └── share/doc/cardputer-dashboard/changelog.gz
```

There's deliberately no `DEBIAN/conffiles`, so removing the package also removes the labwc `.env` file. If that file stayed behind, it would point the desktop at a `/dev/dri/hdmi-gpu` link that no longer exists, and the desktop would find no screen.

## Building

No libraries beyond libc. The warnings about unused variables and possible truncation of the LAN/WAN text are expected and harmless.

Cross-compile on a PC (Debian: `apt install gcc-aarch64-linux-gnu`):

```sh
aarch64-linux-gnu-gcc -O2 -Wall -o dashboard dashboard.c
```

Or build on the Cardputer itself:

```sh
gcc -O2 -Wall -o dashboard dashboard.c
```

## Running

```sh
sudo install -D -m 644 dashboard.raw /usr/share/akrex/images/dashboard.raw
sudo ./dashboard
```

Stop it with Ctrl+C (or `sudo pkill dashboard`); the screen goes black and the console cursor comes back.

## Changing the background

Edit `dashboard.png` (keep it 320x170), then regenerate `dashboard.raw`. The format is 320x170 pixels, RGB565, **little-endian**, top row first, no header (108,800 bytes). With Python and Pillow:

```python
from PIL import Image

im = Image.open("dashboard.png").convert("RGB")
out = bytearray()
for y in range(170):
    for x in range(320):
        r, g, b = im.getpixel((x, y))
        v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
        out += v.to_bytes(2, "little")
open("dashboard.raw", "wb").write(out)
```

The text area is the left side of the screen (text starts at x=6); the logo box is on the right (inside x 171-304, y 17-153).

## How it's used on the Cardputer

It ships in the **cardputer-dashboard** package (the `cardputer-dashboard/` tree in this folder) together with:

- `hdmi-monitor` and `hdmi-monitor.service`: check the HDMI status every 0.5 s. On plug-in they start the desktop on HDMI, wait for it to take its console, then start the dashboard. On unplug they stop the dashboard, switch back to tty1, clear it and bring the shell prompt back (a one-row `stty` resize makes bash redraw it; this is repeated once the desktop has fully stopped), and stop the desktop in the background. Booting with HDMI already in works too. The service starts after `systemd-user-sessions`, not `multi-user.target`, so a slow first-boot job can't hold it up.
- A udev rule plus a labwc environment file that keep the desktop on HDMI only, so the built-in screen stays free for the dashboard.

## Building the .deb

From this folder:

```sh
# 1. compile straight into the package tree
aarch64-linux-gnu-gcc -O2 -Wall -o cardputer-dashboard/usr/local/bin/dashboard dashboard.c

# 2. if you changed the art, regenerate dashboard.raw (above) and copy it in
cp dashboard.raw cardputer-dashboard/usr/share/akrex/images/dashboard.raw

# 3. bump Version: in cardputer-dashboard/DEBIAN/control (and add a changelog.gz entry), then build
dpkg-deb --root-owner-group --build cardputer-dashboard cardputer-dashboard_<version>_arm64.deb
```

`--root-owner-group` makes every file owned by root in the package, whoever builds it. Install with `sudo dpkg -i cardputer-dashboard_<version>_arm64.deb`.
