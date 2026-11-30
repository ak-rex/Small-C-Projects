# audio-switcher (`audio_3.5_patch`)

Headphone/speaker switching for the **ClockworkPi uConsole**. It watches the 3.5 mm headphone jack and turns the internal speaker off when headphones are plugged in and back on when they're pulled out.

It's a C port of ClockworkPi's original `audio_3.5_patch.py`, with the same logic. The point of the port is that it doesn't need Python, so `python3` can be left out of an image.

## How it works

Two GPIO pins, driven through the Raspberry Pi `pinctrl` tool:

| GPIO | Direction | Role |
|---|---|---|
| **10** | input, no pull | headphone-jack detect |
| **11** | output | speaker enable |

1. At start: GPIO11 becomes an output and GPIO10 an input with no pull (`pinctrl set 11 op`, `pinctrl set 10 ip pn`).
2. Then, once a second, it reads `pinctrl 10`:
   - GPIO10 **low** → speaker **on** (`pinctrl set 11 op dh`)
   - GPIO10 **high** → speaker **off** (`pinctrl set 11 op dl`)
3. On SIGTERM or SIGINT (shutdown, reboot, `systemctl stop`, Ctrl+C) it turns the speaker off (`pinctrl set 11 op dl`) and exits, so the speaker doesn't pop at shutdown. The handler only sets a flag; the main loop does the work, and the signal cuts the 1-second sleep short.

It matches `pinctrl`'s exact output line (for example `10: ip    pn | lo // GPIO10 = input`), like the Python original did. If a future `pinctrl` changes its output format, the switch will stop reacting, and that string match is the first place to look.

## Requirements

- A uConsole (Raspberry Pi CM4/CM5) with the jack detect on GPIO10 and the speaker enable on GPIO11.
- `pinctrl` (Debian package `raspi-utils-core`).
- Root, because `pinctrl` needs access to the GPIO registers.

## Building

Built **static**, so it runs on any arm64 image without depending on that image's libc. Cross-compile on a PC (Debian: `apt install gcc-aarch64-linux-gnu`):

```sh
aarch64-linux-gnu-gcc -O2 -Wall -static -o audio_3.5_patch audio_3.5_patch.c
```

Or build on the device itself:

```sh
gcc -O2 -Wall -o audio_3.5_patch audio_3.5_patch.c
```

## Running

By hand:

```sh
sudo ./audio_3.5_patch
```

As a service, the way the package runs it (`/etc/systemd/system/clockworkpi-audio-patch.service`):

```ini
[Unit]
Description=clockworkpi patch for audio speaker
After=sound.target

[Service]
Type=simple
ExecStart=/usr/local/bin/audio_3.5_patch
ExecStopPost=/usr/bin/pinctrl set 11 dl
KillMode=mixed

[Install]
WantedBy=multi-user.target
```

```sh
sudo install -m 755 audio_3.5_patch /usr/local/bin/
sudo systemctl enable --now clockworkpi-audio-patch
```

- `After=sound.target`: at shutdown, systemd stops units in reverse order, so the switcher stops (and the speaker goes off) before audio goes down.
- `KillMode=mixed`: only the program gets SIGTERM, so a `pinctrl` call that's running finishes instead of being killed.
- `ExecStopPost`: runs after the program exits however it exits, so the speaker still goes off at shutdown if the program crashed.

## Files

| File | What it is |
|---|---|
| `audio_3.5_patch.c` | the program |
| `clockworkpi-audio/` | the Debian package tree, laid out the way it installs (see below) |

## How it's packaged

It ships in the **clockworkpi-audio** package (version 1.3, arm64) as one service. Up to 1.2 there was a second service, `clockworkpi-audio-shutdown`, whose stop action ran a bash script (`pinctrl set 11 dl`). Since 1.3 the program does that itself on SIGTERM, plus the unit's `ExecStopPost`, so the second service and the script are gone. On an upgrade from 1.2, `preinst` stops and disables the old service. The package's GPL-3.0 copyright file is under `usr/share/doc/`.

```
clockworkpi-audio/
├── DEBIAN/
│   ├── control                  package name, version, arch (arm64); replaces the old split packages
│   ├── preinst                  on upgrade from 1.2: stop + disable the old shutdown service
│   └── postinst                 daemon-reload, enable + (re)start the switcher
├── etc/systemd/system/
│   └── clockworkpi-audio-patch.service      runs the switcher; speaker off when it stops
└── usr/
    ├── local/bin/audio_3.5_patch            the compiled program (static arm64)
    └── share/doc/clockworkpi-audio-patch/copyright
```

Keep anything that isn't meant to be installed (like source code) **out of** `clockworkpi-audio/`. `dpkg-deb` packages everything in that folder and installs it at the same path on the device.

## Building the .deb

From this folder:

```sh
# 1. compile straight into the package tree
aarch64-linux-gnu-gcc -O2 -Wall -static -o clockworkpi-audio/usr/local/bin/audio_3.5_patch audio_3.5_patch.c

# 2. bump Version: in clockworkpi-audio/DEBIAN/control, then build
dpkg-deb --root-owner-group --build clockworkpi-audio clockworkpi-audio.deb
```

`--root-owner-group` makes every file owned by root in the package, whoever builds it. Install with `sudo dpkg -i clockworkpi-audio.deb`.
