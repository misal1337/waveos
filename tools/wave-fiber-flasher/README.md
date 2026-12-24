# Wave Fiber Flasher

Shows, saves, flashes and starts the two firmware banks of a Ubiquiti Wave Fiber ONU over SSH, from Windows 10 or 11. For the firmware of this repository, the original [ReefOS](https://github.com/micallan17/open-wave-fiber-onu-fw) and the Ubiquiti firmware. GPL-2.0-only, as the rest of the repository.

## Use

1. Enter the ONU's address, SSH username and password, and click **Check**. Ubiquiti's default is `ubnt` / `ubnt`. The firmware of this repository uses `admin`, the original ReefOS `root`, with the password you set on its web page; the app tries both. Until you set one, it takes no password over SSH. When an address answers with another SSH key than last time, as another ONU or new firmware does, the app asks whether to accept it, and goes on.
2. Each bank shows its firmware and has its own **Back up** and **Boot this bank** buttons.
3. To flash, choose an image: the `.bin` of a WaveOS release, the original ReefOS's `reefos-v…-update-signed.bin` (not the `dfp34x` one), or a file this app saved.

| Button | What it does |
|---|---|
| Back up | Saves that bank's firmware as an image next to the exe |
| Boot this bank | Checks the firmware in the other bank and restarts the ONU into it |
| Flash image to Bank | Backs up the whole ONU, unless you untick **Back up the whole ONU before flashing**, writes the image to the bank that isn't running, and starts WaveOS on trial |

WaveOS starts on trial. From v0.4 on it keeps itself once this app reaches it, with nothing to do for you. Before v0.4: when it runs, type your WaveOS password in the app and click **Keep WaveOS**: the app logs in over SSH and waits until WaveOS made its bank the one that starts. The first time, set your password on its web page first (the original ReefOS: sign in there as `root` / `admin`). From a WaveOS that already runs, the app does this by itself. It needs the fiber to be online (O5). From WaveOS v0.3 on, a sign-in on its web page is enough too. Otherwise the ONU goes back to the other bank after about 5 minutes. The Ubiquiti firmware has no trial: Boot this bank switches to it for good.

## What it writes

Only the bank that is not running, and the boot loader's settings for choosing a bank. The boot loader, laser calibration, identity, settings and running bank are only read.

A full backup holds the ONU's identity. Keep it private, and never write it to another ONU. The app does not restore a full backup, only bank images.

## Build and test

- `Source\build.ps1` needs Zig.
- `Source\test\run.sh` runs the app against pretend ONUs (`fakeonu.go`), made from a real ONU's backup.
- `onu-update return` of ReefOS does not recognise the Wave's Ubiquiti banks (v1.12.3), so Boot this bank sets `sw_commit` itself.
