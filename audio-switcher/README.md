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

[Service]
Type=simple
ExecStart=/usr/local/bin/audio_3.5_patch

[Install]
WantedBy=multi-user.target
```

```sh
sudo install -m 755 audio_3.5_patch /usr/local/bin/
sudo systemctl enable --now clockworkpi-audio-patch
```

## Files

| File | What it is |
|---|---|
| `audio_3.5_patch.c` | the program |
| `clockworkpi-audio/` | the Debian package tree, laid out the way it installs (see below) |

## How it's packaged

It ships in the **clockworkpi-audio** package (version 1.2, arm64) together with `clockworkpi-audio-shutdown`. That's a small service whose stop action runs `pinctrl set 11 dl`, which switches the speaker off at shutdown so it doesn't pop. The package's GPL-3.0 copyright files are under `usr/share/doc/`.

```
clockworkpi-audio/
├── DEBIAN/
│   ├── control                  package name, version, arch (arm64); replaces the old split packages
│   └── postinst                 enable + start both services
├── etc/systemd/system/
│   ├── clockworkpi-audio-patch.service      runs the switcher
│   └── clockworkpi-audio-shutdown.service   speaker off at shutdown
└── usr/
    ├── local/bin/audio_3.5_patch            the compiled program (static arm64)
    ├── local/bin/clockworkpi-audio-shutdown.sh
    └── share/doc/clockworkpi-audio-{patch,shutdown}/copyright
```

Keep anything that isn't meant to be installed (like source code) **out of** `clockworkpi-audio/`. `dpkg-deb` packages everything in that folder and installs it at the same path on the device.

## Building the .deb

From this folder:

```sh
# 1. compile straight into the package tree
aarch64-linux-gnu-gcc -O2 -Wall -static -o clockworkpi-audio/usr/local/bin/audio_3.5_patch audio_3.5_patch.c

# 2. bump Version: in clockworkpi-audio/DEBIAN/control, then build
dpkg-deb --root-owner-group --build clockworkpi-audio clockworkpi-audio_<version>_arm64.deb
```

`--root-owner-group` makes every file owned by root in the package, whoever builds it. Install with `sudo dpkg -i clockworkpi-audio_<version>_arm64.deb`.
