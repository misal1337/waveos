# ONU Flasher

Shows, saves, flashes and starts the two firmware banks of a Ubiquiti ONU over SSH, from Windows 10 or 11. It finds out by itself whether the ONU is a **Wave Fiber** or a **UFiber Loco**, and refuses a file made for the other one. GPL-2.0-only, as the rest of the repository.

![ONU Flasher](../../docs/screenshots/onu-flasher.png)

## Use

1. Enter the ONU's address, SSH username and password, and click **Check**. Ubiquiti's default login is `ubnt` / `ubnt`. WaveOS uses `admin` with the password you set on its page; until you set one, it takes no password over SSH.
2. Each bank shows its firmware and has its own **Back up** and **Boot this bank** buttons.
3. To flash, choose an image and click **Flash image to Bank** twice.

| ONU | Files it takes |
|---|---|
| Wave Fiber | the `.bin` of a WaveOS release, ReefOS's `reefos-v…-update-signed.bin` (not the `dfp34x` one), or a bank this app saved |
| UFiber Loco | Ubiquiti's own `.img` download, or a bank this app saved |

Ubiquiti's own `.img` for the Wave Fiber is packed in another way and can't be flashed with this app. Use **Boot this bank** to go back to the Ubiquiti bank instead.

WaveOS starts on trial. It stays once the fiber is online and the app or a browser reached it; otherwise the ONU goes back to the other bank after about 5 minutes. Ubiquiti's firmware has no trial: **Boot this bank** switches to it for good.

When an address answers with another SSH key than last time, as another ONU or new firmware does, the app asks whether to accept it.

## What it writes

Only the bank that is not running, and what the boot loader reads to choose a bank. The boot loader itself, laser calibration, identity, settings and the running bank are only read.

A full backup holds the ONU's identity. Keep it private, and never write it to another ONU. The app does not restore a full backup, only bank images.

## Build and test

- `Source/build.ps1` needs [Zig](https://ziglang.org) (`ZIG` names it). It also builds `loco-boot`, the small program that works on the UFiber Loco itself and that the app carries inside.
- `Source/test/wave.sh` and `Source/test/loco.py` run the app against pretend ONUs, made from a real ONU's backup.
