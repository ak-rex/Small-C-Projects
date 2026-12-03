# firstboot-wizard

A graphical first-boot setup wizard written in C with [LVGL](https://lvgl.io) (v9.6). It runs **before any desktop exists**, drawing straight onto the Linux framebuffer and reading the keyboard from the console. One binary scales from the **Cardputer Zero**'s 320x170 panel up to the **uConsole**'s 1280x720 screen, and can turn the picture for portrait-native panels.

It replaces the bash/whiptail `firstboot` of the Cardputer Zero image and makes the same system changes, plus a few fixes (see [Compared to the bash wizard](#compared-to-the-bash-wizard)).

**Status: 0.4. 0.3 ran on the Cardputer (setup, `replace_user`, SSH); the 0.4 self-removal is tested in dry run only.**

## The steps

| Screen | What it does |
|---|---|
| Welcome | Device name, the logo (Debian swirl, or your PNG), **Start** |
| Username | Not empty, starts with `a-z`, only `a-z 0-9 - _`, 32 characters at most, not an existing user or group |
| Password | Typed twice, masked (each key shows for a moment, since the Sym layer is easy to miss) |
| Country | All of `iso3166.tab`, type to filter. Sets the Wi-Fi regulatory domain and narrows the timezones |
| Timezone | The country's zones (`zone.tab`), or **Other timezone...** for all of them. Skipped when the country has only one |
| Wi-Fi | Sets the country, scans, lists networks (signal, lock for secured, check for connected). Password, **Hidden network...**, **Scan again**, **Skip Wi-Fi**. A wrong password offers a retry |
| Login | Log in automatically, or ask for the password |
| SSH | Keep SSH off, or turn it on (`raspi-config nonint do_ssh 0`, else `systemctl enable --now ssh`) |
| Confirm | Summary of the answers |
| Setup | Progress bar while the helper applies everything, then **All set** and a 5 s countdown to the reboot |

Country, timezone, Wi-Fi, login and SSH can be switched off in the config. Wi-Fi needs a country (the radio stays off without a regulatory domain), so without one it's skipped, like the bash wizard did.

**Keys:** Enter next/pick · Esc back (in a list, the first Esc clears the filter) · Tab / Shift+Tab switch fields · Up/Down/PgUp/PgDn move in lists · typing filters lists · Ctrl+C does nothing, so setup can't be skipped (in a `--dry-run` it quits).

## How it runs

`firstboot-wizard.service` starts it on **tty1 at boot**, after the console keymap and before the login prompt and the display manager (`Before=getty@tty1.service display-manager.service`). It runs every boot until `/etc/firstboot-complete` exists, and if it exits before setup is done (a crash, an error) systemd starts it again 3 s later (`Restart=on-failure`). Until that file exists, tty1 gets no login prompt at all (`getty@tty1.service.d/firstboot-wizard.conf`: `ConditionPathExists=/etc/firstboot-complete`), so there's no way past setup. The last setup step writes that file and disables the unit; then the wizard hands off to `helper finish`, which starts a separate `firstboot-wizard-remove` unit (`systemd-run`) that waits for the wizard to exit, **purges the firstboot-wizard package** (unit, getty gate, helper, binary, config) and reboots (or, with `finish=exit`, starts tty1's login prompt).

- **Screen:** LVGL's fbdev driver on `/dev/fb0`. It uses the panel's own pixel format (RGB565 on the Cardputer, 32-bit on the uConsole). `rotation=` turns the picture in software, clockwise like `fbcon=rotate:N`.
- **Scaling:** every size comes from the screen's short side. Fonts are 24/14/12 px up to 240, 32/20/16 up to 480, 48/28/20 up to 800. Small screens drop the big titles on list screens. Lists draw only the rows that fit, so a 400-zone list is as fast as a 2-item one.
- **Keyboard from the tty, not evdev,** so the loaded keymap (`loadkeys`: US layout plus the Cardputer's Sym layer) already applies. Escape sequences become LVGL keys in `src/input_tty.c`.
- **The console stays out of the way:** the VT is in `KD_GRAPHICS` while the wizard runs, and goes back to text mode on every exit path (finish, SIGTERM, SIGHUP, Ctrl+C in a dry run). It's stdin's VT, or the VT in front when stdin isn't one: Debian's sudo has `use_pty`, so under `sudo` the wizard gets a `/dev/pts`, which can't hide the console.
- **No text on the screen:** while the wizard draws, its own output and the helper's go to `/var/log/firstboot-wizard.log` (`--log FILE`), appended per run. On exit it prints how it ended ("dry run finished, nothing was changed", "setup finished", "stopped") and where the log is.
- **The UI never freezes:** Wi-Fi scans, joins and the setup itself run the helper in the background (`src/job.c`) while the spinner and progress bar keep moving.
- **Secrets:** the user and Wi-Fi passwords go to the helper on **stdin**, never on a command line, and are wiped from memory after use. They're never printed. (The Wi-Fi password does end up on `nmcli`'s command line inside the helper for that one call, as in the bash wizard. At first boot no other user exists to see it.)

### The helper

All system changes are in a shell script, `/usr/libexec/firstboot-wizard/firstboot-wizard-helper`, so the risky part stays readable and editable on the device:

| Command | Does |
|---|---|
| `wifi-country` | `raspi-config nonint do_wifi_country CC` (sets it live, unblocks the radio, persists it). Without raspi-config: `iw reg set`, `rfkill unblock wifi`, and a `cfg80211 ieee80211_regdom` modprobe option |
| `wifi-scan` | `nmcli` rescan + list (exit 3 = no Wi-Fi adapter or no NetworkManager) |
| `wifi-connect` | `nmcli device wifi connect` (with `hidden yes` for hidden networks). A failed try deletes the profile nmcli saved, so a retry isn't stuck with the wrong password |
| `apply` | 1 `useradd -m` in the configured groups that **exist** here; with `replace_user`, that user is removed first and the new one gets its UID/GID · 2 `chpasswd` · 3 the Wi-Fi country again (so it sticks even if Wi-Fi was skipped) · 4 timezone (`raspi-config`, else `/etc/localtime` + `/etc/timezone`) · 5 tty1 autologin drop-in and lightdm `autologin-user` · 6 SSH on, if picked (left alone otherwise; skipped with a log line if openssh-server isn't installed) · 7 hooks · last: `/etc/firstboot-complete`, disable the unit |
| `finish reboot\|exit` | once the flag exists, a `systemd-run` unit ordered after the wizard runs `dpkg --purge firstboot-wizard`, then `systemctl reboot` (or starts `getty@tty1` for `exit`). Nothing in a dry run |

`apply` is safe to retry: if a later step fails, the user already exists and gets its groups and password set again.

**Hooks:** executable files in `/etc/firstboot-wizard.d/` run in name order at the end of `apply`, with `USERNAME`, `COUNTRY`, `TIMEZONE`, `AUTOLOGIN` and `SSH` in their environment. Device-specific work goes there.

## Configuration

`/etc/firstboot-wizard.conf` (`KEY=value`, `#` comments):

| Key | Default | Meaning |
|---|---|---|
| `name` | `device` | device name on the welcome screen |
| `fb` | `/dev/fb0` | framebuffer |
| `rotation` | `0` | `0`/`90`/`180`/`270`, clockwise, same as `fbcon=rotate:0..3` |
| `logo` | (empty) | PNG for the welcome screen; empty = the built-in Debian swirl |
| `steps` | `country,timezone,wifi,autologin,ssh` | optional steps, or `none` |
| `country` | (empty) | country selected in advance, e.g. `US` |
| `autologin` | `yes` | default answer on the login screen |
| `groups` | pi-gen's list for `pi` | the new user's groups (missing ones are skipped) |
| `shell` | `/bin/bash` | the new user's shell |
| `replace_user` | `pi` | a user the new one replaces: removed with its home, and the new user gets its UID/GID (1000 on pi-gen images, which APPLaunch expects). Skipped if that user doesn't exist; empty = off |
| `finish` | `reboot` | `reboot` or `exit` |

Ready-made: `examples/cardputer-zero.conf` and `examples/uconsole.conf` (`rotation=90` for the CWU50's portrait panel; match it to your `fbcon=rotate:`).

## Usage

```
firstboot-wizard [--config FILE] [--dry-run] [--fb DEV] [--rotate DEG] [--name NAME]
                 [--logo FILE.png] [--steps LIST] [--helper PATH] [--console TTY] [--log FILE]
                 [--input FILE] [--timeout SEC] [--headless WxH --shot FILE.ppm]
```

Command-line options override the config file. `--dry-run` goes through every screen and really scans for Wi-Fi, but changes nothing (no root needed), which makes it safe on a device that's already set up:

```sh
sudo firstboot-wizard --dry-run        # from the tty1 console; root only for /dev/fb0
```

Exit status: `0` finished (answers printed as `KEY=value`: `USERNAME COUNTRY TIMEZONE WIFI AUTOLOGIN SSH`, never the password), `1` error, `2` stopped before applying anything.

## Installing

```sh
sudo apt install ./firstboot-wizard.deb
```

The package enables the unit and removes itself after a finished setup. Installed on a running system without `/etc/firstboot-complete`, it warns that the wizard will run at the next boot (`sudo touch /etc/firstboot-complete` if the system is already set up).

**In a pi-gen image** (e.g. the Cardputer Zero's stage5), instead of the bash wizard:

1. Install the deb in the stage (`dpkg -i` in an `on_chroot` block, or add it to the packages).
2. Copy `examples/cardputer-zero.conf` to `/etc/firstboot-wizard.conf` (or keep the default one: `replace_user=pi` is the default).
3. Drop the bash wizard's launcher: `/usr/local/bin/firstboot`, the `sudo firstboot` lines in pi's `.profile`, and `/etc/sudoers.d/firstboot`. They're harmless if left (tty1's login waits for the wizard, and `.profile` checks the same flag), but they're dead weight.

## Building

LVGL is bundled in `lvgl/` (only `src/`, `include/` and the top-level headers; see `lvgl/VENDORED.txt`). The settings are in `lv_conf.h` (fbdev driver, Montserrat 12-48, LodePNG + stdio for `logo=`, libc malloc). No other libraries are needed.

```sh
make -j$(nproc)              # arm64 (aarch64-linux-gnu-gcc) -> build/aarch64-linux-gnu/firstboot-wizard
make -j$(nproc) CC=gcc       # native: on the device itself, or on a PC for previews and tests
make test                    # native build + the scripted tests
make clean
```

Each compiler gets its own folder under `build/`. Cross-compiling needs `gcc-aarch64-linux-gnu`. The first build compiles LVGL (about 500 files).

**No DRM backend:** LVGL's needs libdrm, and both target devices expose `/dev/fb0` through the kernel's DRM fbdev emulation (the Cardputer's panel-mipi-dbi and the uConsole's vc4 both do), so fbdev plus software rotation covers them. Add `LV_USE_LINUX_DRM` if a target ever lacks `/dev/fb0`.

## Building the .deb

From this folder:

```sh
# 1. compile and put the binary in the package tree
make -j$(nproc)
install -m 755 build/aarch64-linux-gnu/firstboot-wizard firstboot-wizard/usr/sbin/firstboot-wizard

# 2. bump Version: in firstboot-wizard/DEBIAN/control (and VERSION in the Makefile), then build
dpkg-deb --root-owner-group --build firstboot-wizard firstboot-wizard.deb
```

`--root-owner-group` makes every file owned by root in the package, whoever builds it. Install with `sudo dpkg -i firstboot-wizard.deb`.

## Tests and previews

`tests/run-tests.sh` (or `make test`) drives the native build headless through whole setups with scripted keys and `tests/fake-helper` (same protocol as the real helper, no system changes, logs what it was sent). It saves a frame of every screen in `build/test-shots/` and checks the answers and what reached the helper. Covered: 320x170 and 1280x720 full runs (validation errors, password mismatch, filtered country and timezone lists, Wi-Fi with a wrong then right password, autologin off), rotation, portrait, a one-timezone country skipping its step, Esc walking back, dry run, the SSH step, the `finish` hand-off, an apply failure, Wi-Fi with no country, and no Wi-Fi adapter.

Preview any size by hand:

```sh
make -j$(nproc) CC=gcc
build/x86_64-linux-gnu/firstboot-wizard --dry-run --headless 1280x720 --shot shot.ppm --timeout 2
```

`--shot` also saves a numbered frame (`shot-01.ppm`, ...) on every `SIGUSR1`.

## Files

| Path | What it is |
|---|---|
| `src/main.c` | options, config, display (fbdev/headless, rotation), console mode, main loop, exit, finish hand-off |
| `src/ui.c` | the look, the widgets (list picker, fields, message/busy screens) and every step |
| `src/data.c` | country and timezone tables, nmcli line parsing, accent folding for the ASCII fonts |
| `src/job.c` | runs the helper in the background (stdin in, stdout lines out) |
| `src/config.c` | `/etc/firstboot-wizard.conf` |
| `src/input_tty.c` | tty keyboard → LVGL keypad |
| `firstboot-wizard/` | the Debian package tree, laid out the way it installs: `DEBIAN/`, the config, the unit, the tty1 login gate, the helper (`usr/libexec/firstboot-wizard/firstboot-wizard-helper`, the system changes), the man page, and `usr/sbin/firstboot-wizard` once built |
| `examples/` | Cardputer Zero and uConsole configs |
| `tests/` | `run-tests.sh`, `fake-helper`, `test.conf` |
| `assets/debian_logo.c` | the Debian swirl as an LVGL image (ARGB8888, dashboard red), generated by `tools/png2lvgl.py` from `assets/debian-swirl.png` |
| `lvgl/` | LVGL v9.6.0 (MIT, `lvgl/LICENCE.txt`) |

On the device, `/var/log/firstboot-wizard.log` keeps each run's output, including what a dry run would have done.

## Compared to the bash wizard

Same system changes, and also:

- Usernames that clash with an existing **group** are refused (`useradd` would fail on them).
- Groups that don't exist on the device are skipped instead of failing `useradd`.
- The login choice also applies to lightdm. The bash wizard always enabled lightdm autologin, even with "No".
- A failed Wi-Fi join no longer leaves a saved profile with the wrong password behind.
- Timezones come from `zone.tab`, so Norway shows Europe/Oslo rather than zone1970's merged Europe/Berlin.
- The Wi-Fi password is length-checked before trying. Hidden networks are supported.
- Runs as a boot service instead of from pi's autologin `.profile`, so no passwordless-sudo rule is needed.

## Changelog

- **0.4** (2026-11-29): the self-removal runs in its own `systemd-run` unit after the wizard exits. In 0.3 it ran inside the wizard's unit, and when dpkg removed the unit file systemd timed the unit out and killed dpkg halfway, leaving the package half-removed and no reboot.
- **0.3** (2026-11-29): can't be skipped any more: Ctrl+C is ignored (except in a dry run), the unit restarts the wizard if it exits early, and tty1 has no login prompt until setup is done. New SSH step (off by default). After a finished setup the package purges itself. Purging no longer deletes the Wi-Fi country file.
- **0.2** (2026-11-29): `replace_user` (default `pi`): the new user takes that user's UID/GID and the old user is removed in the same setup step, so the Cardputer image no longer needs `delete-pi-user.service`. The example hook and `/etc/primary-user` are gone.
- **0.1** (2026-11-29): the full wizard, helper, config file, hooks, systemd unit, dry run, rotation, tests and the deb. Under `sudo` the console no longer shows through (it uses the VT in front), all output goes to `/var/log/firstboot-wizard.log` while on screen, and the default name is `device`.
