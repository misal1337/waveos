# ReefOS — Open-Source GPON Firmware (Wave Fiber ONU & ODI/Luleey DFP-34X SFP)

[![kernel](https://github.com/micallan17/open-wave-fiber-onu-fw/actions/workflows/kernel.yml/badge.svg)](https://github.com/micallan17/open-wave-fiber-onu-fw/actions/workflows/kernel.yml)
[![WaveFiber CI & Build](https://github.com/micallan17/open-wave-fiber-onu-fw/actions/workflows/wavefiber-ci.yml/badge.svg)](https://github.com/micallan17/open-wave-fiber-onu-fw/actions/workflows/wavefiber-ci.yml)
[![License: GPL-2.0-only](https://img.shields.io/badge/License-GPL--2.0--only-blue.svg)](LICENSES/preferred/GPL-2.0-only.txt)
[![Kernel: Linux 6.18 LTS](https://img.shields.io/badge/Kernel-Linux%206.18%20LTS-brightgreen.svg)](#features)
[![Zero Proprietary Blobs](https://img.shields.io/badge/Blobs-0%20Proprietary-success.svg)](#100-open-source--security)
[![Hack GPON: open source, verified build](https://hack-gpon.org/badges/foss-verified.svg)](https://hack-gpon.org/firmware-reefos/)

**ReefOS** is a **100% open-source, FOSS-verified, fully rebuildable Linux 6.18 LTS firmware** and modern web management panel for **Realtek RTL9601D GPON hardware** — supporting both the **Ubiquiti Wave Fiber ONU** (`UF-Wave-ONU`, `BOARD=ubnt_wave_fiber_onu`) and **ODI / Luleey DFP-34X-2C2/2C3 GPON SFP sticks** (`BOARD=odi_dfp_34x_2c3`) — listed on **[Hack GPON](https://hack-gpon.org/firmware-reefos/)** — with ground-up GPL-2.0 optical drivers (**RTL8290C BOSA** & **GN25L95 SFP**), full **2.5GbE** (`RTL8221B` / `2500BaseX` / `HiSGMII`), **ITU-T G.984.3 / G.988** GPON/OMCI compliance, and **failsafe dual-bank Ed25519-signed updates**.

---

> [!CAUTION]
> **Use Responsibly on Live ISP Networks:** Running custom third-party GPON firmware operates outside ISP-managed equipment and is strictly **at your own risk**. Because GPON shares a passive optical splitter across multiple subscribers, improper configuration, damaged optical calibration, or non-compliant laser behavior can disrupt upstream synchronization for other users on the same PON segment and may lead to ISP enforcement (service suspension, OLT blacklisting / `O7` disable, or penalties). Never modify the read-only `boot`, `hw` (factory optical calibration), or `sec` partitions, always test changes in dual-bank **trial mode** first, and note that this project is provided as-is under GPL-2.0 with voluntary, best-effort community support only.

---

## Origin & Credits

### About the Name: ReefOS
**ReefOS** is named after the **Belize Barrier Reef** — home to the project's maintainer — pairing Belizean coastal heritage with open-source fiber-optic engineering. It gives the Wave Fiber ONU port its own clean community identity while remaining 100% transparent about its upstream BuchOS roots.

This project is a dedicated hardware port of **[open-dfp-34x-2c (BuchOS)](https://github.com/saquili/open-dfp-34x-2c)**, originally conceived, architected, and authored by **Paweł Phan** (`szop.hektar_1w@icloud.com`).

- Upstream `open-dfp-34x-2c` targets the **ODI DFP-34X-2C2 / DFP-34X-2C3 GPON SFP stick**.
- **ReefOS** (`open-wave-fiber-onu-fw`) extends that architecture to the standalone **Ubiquiti Wave Fiber ONU desktop chassis**, adding:
  - A ground-up GPL-2.0 Linux kernel driver ([`rtl8290c.c`](linux/drivers/net/pon/rtl8290c.c)) for the **Realtek RTL8290C BOSA** transceiver with dynamic per-unit factory calibration loading from the read-only `hw` flash partition.
  - Native **Realtek RTL8221B 2.5GbE** RJ45 PHY support (`eth0`), front optical signal LEDs (`ubnt-ledmon`), and physical reset button daemon (`ubnt-btnmon`).
  - Dual-bank 16 MiB SPI NOR partitioning, browser time sync, Web UI factory reset, policy-routed management gateway support, and Huawei/G.988 OLT OMCI optical test compatibility.
- Huge thanks to **Paweł Phan** for the clean C daemons (`omcid`, `pond`, `timed`, `onu-act`), strict Lexra ISA gates, and modern web frontend.

### Community Inspiration & Acknowledgements
While ReefOS contains **no code** from the projects below, it owes a great deal to the broader open GPON & Realtek research community:
- **[Peter-Pon](https://github.com/metal-stress/peter-pon-falcon)** ([`peter-pon-openwrt-falcon`](https://github.com/metal-stress/peter-pon-openwrt-falcon)): Inspiration for the interactive hardware cutaway and Under-the-Hood overview visualizations, standby-bank safe installer workflow (`install-wavefiber.sh`), animated traffic flow visualization, and PON/boot diagnostic logging ideas.
- **[Ben (@Optic00)](https://github.com/Optic00):** Thorough static source audit and review findings (`#1`–`#7`) that caught and improved `rtl8290c` temperature LUT / laser calibration safety, full-chip SPI NOR backup coverage (`hw`/`sec`), `onu-trial` `LOF` handling, `install-wavefiber.sh` locking, and documentation accuracy.
- **[AndreZiviani/odi-oss](https://github.com/AndreZiviani/odi-oss) (`GPL-2.0`):** RTL9601D operational research and register insights that inspired ReefOS's opt-in `gpon_mcast_drop` (GPON MAC multicast filter), runtime `sfp_pause` (802.3x flow control toggle), and browser-timezone log timestamps with UTC hover tooltips.
- **[Anime4000/RTL960x](https://github.com/Anime4000/RTL960x) & the 8311 Community (`pon.wiki`):** Pioneering public research and documentation on Realtek RTL960x/RTL9601D GPON hardware, OMCI/VLAN behavior, and multi-vendor OLT interoperability.
- **Network Optimizer:** Custom PON Stats JSON Contract v1 supported by [`tools/netopt-relay`](tools/netopt-relay/netopt-relay.py).
- **Upstream Open-Source Foundations:** Linux Kernel, Buildroot, uClibc-ng, BusyBox, Dropbear, Mongoose (Cesanta), Monocypher (Ed25519), and Preact / Vite / Tailwind CSS / DaisyUI / Lucide.

---

## Supported Hardware

ReefOS builds from a single source tree for both Realtek RTL9601D GPON targets with 100% Web UI & daemon feature parity:

| Target | Build Board | Form Factor | SoC / RAM / Flash | Optics Driver | 2.5GbE Host Link | Initial Install | Upgrade File |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Ubiquiti Wave Fiber ONU** (`UF-Wave-ONU`) | `BOARD=ubnt_wave_fiber_onu` | Desktop ONU (3× LEDs + reset button) | `RTL9601D` · `64 MiB` · `16 MiB` SPI NOR | `rtl8290c` (GPL-2.0, `hw` cal) | `RTL8221B` RJ45 (`2500BaseX` / `1000BaseX`) | `install-wavefiber.sh` (standby bank) | `reefos-vX.Y.Z-update-signed.bin` |
| **ODI / Luleey DFP-34X-2C2/2C3** | `BOARD=odi_dfp_34x_2c3` | GPON SFP Stick | `RTL9601D` · `32 MiB` · `8 MiB` SPI NOR | `gn25l95` (GPL-2.0, I2C DDM) | `2500BaseX` / `HiSGMII` / `1000BaseX` / `SGMII` | `reefos-vX.Y.Z-dfp34x-web-install.tar` (stock Web UI) | `reefos-vX.Y.Z-dfp34x-update-signed.bin` |

---

## Hardware Specifications

| Component | Specification | Details |
| :--- | :--- | :--- |
| **SoC** | Realtek RTL9601D | MIPS32r2 (Lexra LX5281 @ 600 MHz), Otto switch & GPON MAC |
| **Memory** | 64 MiB DDR2 DRAM | Built-in |
| **Flash Storage** | 16 MiB SPI NOR | Macronix MX25L128 (4 KiB erase sectors, dual-bank `k0/r0` + `k1/r1`) |
| **LAN PHY** | Realtek RTL8221B-VB-CG | **2.5 Gbps** / 1 Gbps / 100 Mbps RJ45 Ethernet (`eth0`, MDIO addr 5) |
| **Optical Transceiver (BOSA)** | Realtek RTL8290C (Europa) | Class B+ GPON BOSA driven by open-source [`rtl8290c`](linux/drivers/net/pon/rtl8290c.c) kernel driver (`I2C 0x50/0x51`) |
| **Front Status LEDs** | 5 multi-color LEDs | Power, LAN 2.5G/1G, and 3x Optical Signal Level indicators (White / Red) |
| **Reset Button** | Push Button (Active-LOW) | GPIO 19 — short press reboots, long press (≥ 4 s) resets to factory defaults |
| **Serial Console** | 3.3V TTL UART | `115200 8N1` (`ttyS0`) |

---

## 100% Open-Source & Security

- **Zero Proprietary Blobs:** Every binary, library, and kernel module in the image is built from open-source code (`GPL-2.0-only`). No vendor `europacli`, `rtkbosa`, `librtk.so`, or legacy uClibc blobs are bundled.
- **FOSS-Verified Reproducible CI Releases:** Official releases (`v1.7.1`+) are built directly in public GitHub Actions ([`reefos-release.yml`](.github/workflows/reefos-release.yml)) inside a digest-pinned Debian 13 container (`mirror.gcr.io`) on **two independent runners** verified **byte-for-byte identical**, shipping with `SHA256SUMS`, a **CycloneDX 1.6 SBOM**, full GPL `legal-info` sources, **Ed25519** release signatures, and **GitHub SLSA Build Provenance attestations** (`gh attestation verify`).
- **No Backdoor Credentials:** Zero hidden vendor/ISP accounts, no `telnetd`, all 6 daemon accounts (`pond`, `ntp`, `dhcp6d`, `pppoed`, `omcid`, `dhcpc`) are locked (`*` / `/bin/false`), CI blocks bench keys/tokens from entering release images, and the documented initial `root` login prompts for a personal password on first sign-in.
- **Universal Per-Unit Optics Calibration:** No unit-specific calibration files are stored in this repository. At boot, `/etc/init.d/rcS` dynamically locates the board's read-only `hw` MTD partition, mounts it read-only, streams that unit's own factory-bench `rtl8290c_dev0.data` into `/sys/bus/i2c/devices/0-0050/calibration`, and unmounts it. Every Wave Fiber ONU automatically uses its own factory optical calibration.
- **Strict Lexra ISA Gate (`isa-gate`):** Every ELF object in the rootfs is statically audited at build time (zero exclusions) against the MIPS I integer + `ll`/`sc`/`sync` allowlist (`tools/isa-gate/isa-gate`) so no unsupported MIPS II/MIPS32 instructions (`beql`, `teq`, etc.) can crash the Lexra LX5281 core.
- **Signed Firmware Updates (Advisory, ADR 0022):** Release images are signed with **Monocypher Ed25519** (`onu-update` checks signatures against `/etc/onu-update.keys` and displays the verification badge in the Web UI). Tampered or corrupted signatures are rejected before flashing; unsigned or custom-key developer builds are still permitted to install per upstream ADR 0022.
- **Read-Only Hardware Partitions:** `boot` (`mtd0`), `hw` (`mtd11`), and `sec` (`mtd12`) are permanently read-only in the kernel devicetree.

---

## Features & Status

| Feature | Status | Details |
| :--- | :--- | :--- |
| **Linux 6.18.70 LTS + Dual-Bank A/B** | Verified Live | Dual-bank `k0/r0` & `k1/r1`, watchdog trial-boot auto-commit/rollback, **zero-reboot Copy Running Bank to Standby Bank** (`onu-update copy`), **1:1 full 16 MiB SPI NOR backup** (including `hw` & `sec`), **`mtdoops` persistent crash dumps** (`mtd8` `oops`, survives preloader DRAM wipe) |
| **2.5GbE LAN (`eth0` / RTL8221B)** | Verified Live | Auto-negotiation (`2500Base-X` / `1000Base-X`), wire-speed hardware switch offload (`0` missed RX packets), hardware DSA trap, persistent **802.3x PAUSE flow control** toggle (`sfp_pause`) |
| **Open-Source RTL8290C Optical Driver** | Verified Live | Chip ID `0x8290`, on-die eFuse constants, per-unit `hw` calibration validation & safety guards, live SDADC temp / VCC / TX bias / TX & RX power, Class B+ thresholds |
| **ITU-T G.984.3 / G.988 GPON & OMCI** | Verified Live | Production **Huawei OLT (`HWTC · 10`)**: `O5 operation`, AES-128 encryption, **8,000+ OMCI messages (`0` rejected)**, G.988 (`select=7`) & Huawei (`select=0`) `ME 263` optical tests, **OLT Identity Presets** (auto-detected), opt-in **GPON MAC multicast drop** (`gpon_mcast_drop`) for non-IPTV lines |
| **Operating Modes (SFU Bridge / HGU Router)** | Verified Live | **Transparent L2 Bridge (SFU)** and **Router / HGU mode** (DHCP/IPoE WAN, untagged LAN DHCP, RTL9602C `NFT_FLOWTABLE_HW_OFFLOAD` hardware NAT, firewall, and 1-card **Operating mode** switcher) are both verified live on physical hardware (`0` open WAN ports; no SSH or managed switch required) |
| **Diagnostics, Live Logs & Telemetry History** | Verified Live | Zero-flash-wear **24h in-RAM optics & thermal sparklines** with inline color legend, flash-safe persisted **Last O5 Drop** recorder (`/config/pon-last-drop`, brief `rw/ro` remount, **Switch → Fiber** card), live **Kernel + Services (`/run/messages`) + OMCI (`/run/omcid.log`)** log viewer (`GET /api/get/logs`) with filtering & sensitive-line redaction, browser-timezone timestamps with UTC hover tooltips, and **Quick summary (`.txt`)** / **Full report (`.json`)** exports |
| **Configuration Backup & Restore** | Verified Live | Password-gated **`.tar.gz` config bundles** (`manifest.txt`, `config.env`, and `hwopt.conf` when present; legacy `.txt` still accepted on restore) with optional **zero-lock-in client-side AES-256-GCM (`.reefos`)** encryption (Web Crypto API, `REEFOS01` header + PBKDF2-HMAC-SHA256 200k iterations) and standalone offline decryptor ([`tools/decrypt-backup.py`](tools/decrypt-backup.py)) |
| **Web Panel, AI Agent & Telemetry** | Verified Live | HTTPS/HTTP panel (`pond`) with **True Dark / Light / System** themes, **EN / ES / PL** localization, interactive hardware cutaway, live traffic flow diagram, **AI Agent Bearer Token API** (`/api/schema`, `/api/getm`), Prometheus `/api/metrics`, and **Network Optimizer** relay |
| **LEDs & Physical Reset Button** | Verified Live | `ubnt-ledmon` optical bargraph (3/2/1 white LEDs + red LOS) & `ubnt-btnmon` short-press reboot / long-press factory reset |
| **GitHub CI & FOSS-Verified Releases** | Passing | `kernel` (`checkpatch --strict`, `W=1`, `dtbs_check`), `WaveFiber CI`, and `ReefOS Release (FOSS-Verified)` (dual-runner reproducibility, `isa-gate`, `qemu-mips` `check-applets`, CycloneDX 1.6 SBOM, SLSA provenance) |

### Combined Live-Fiber Reliability & Soak Results (`v1.0.0` → `v1.7.0` · Huawei `HWTC` OLT)

Verified continuously on a live production **Huawei GPON OLT (`HWTC · 10`)** across four consecutive live-fiber test campaigns (`v1.0.0–v1.1.0` 24h 24m soak, `v1.5.1` zero-reboot bank copy & 16 MiB backup, `v1.6.0` 14h 30m overnight soak + Speedtest/P2P load test, and `v1.7.0` 4h 30m+ post-flash soak, O5-drop black-box & diagnostics verification):

| Metric | Observed Live-Fiber Result (`v1.0.0` → `v1.7.0`) |
| :--- | :--- |
| **Combined Live-Fiber Runtime** | **`43+ hours`** continuous production ISP operation across `v1.0.0`, `v1.0.1`, `v1.1.0`, `v1.5.1`, `v1.6.0`, and `v1.7.0` |
| **Unplanned O5 Drops / Alarms** | **`0` unplanned O5 drops** · **`0` GPON alarms** (`LOS`, `LOF`, `SF`, `SD`, `SUF`, `LOA`) |
| **Reboot-to-Online Recovery** | **`~25 s` total** (`2.5GbE` up in `6.8 s`, `O5` lock in `17.1 s`, `O3→O4→O5` ranging in `0.22 s`, VLANs/GEM forwarding in `20.9 s`, AES-128 active in `25.1 s`) |
| **Real Subscriber Traffic Forwarded** | **`70+ GB` combined** (`41.4+ GB` in `v1.0–v1.1` + `28.82 GB` in `v1.6.0` overnight soak, including sustained P2P + Speedtest saturation) |
| **GPON Framing & Error Counters** | **`3.8B+` BWmap grants** (`0` CRC / `0` overflows), **`650M+` GEM frames**, **`0` FEC uncorrectable codewords**, **`0` new steady-state BIP errors**, **`0` missed RX packets** on `pon` & `eth0` |
| **OMCI Compliance (`ITU-T G.988`)** | **`8,000+` OMCI messages handled (`0` rejected)**, multi-VLAN + T-CONT + AES-128 + `ME 263` optical self-test |
| **Latency & Jitter (Live ISP)** | **`5 ms` idle ping** · **`0 ms` jitter** · **`6–8 ms` loaded ping** under Speedtest / SQM saturation |
| **Open-Source `rtl8290c` Optics** | Calibrated **RX `−18.0` to `−18.3 dBm`**, **TX `+3.5 dBm`**, **`14 mA`** laser bias with closed-loop APC compensation, **`3.29 V`** VCC, **3× solid white** front signal LEDs |
| **Resources & Thermals** | **`8–9%`** average idle CPU, **`41–44 MiB`** free/available RAM (`0` memory leaks), **`65%+`** free rootfs flash headroom (`1.89 MB / 5.31 MB`), **`67–72 °C`** SoC/BOSA with light 5V airflow (`80–82 °C` passive) |
| **Dual-Bank & Upgrade Resilience** | Live zero-reboot **Bank A → Bank B copy** (`SIGNATURE=valid`), full **16 MiB 1:1 raw SPI NOR backup**, and watchdog-protected trial upgrades (`v1.5.1 → v1.6.0 → v1.7.0`) with automatic commit |

### OLT Compatibility & Testing Disclaimer

> [!NOTE]
> **Field-Testing Scope:** This firmware has currently been live-tested on a production **Huawei (`HWTC`)** GPON OLT (Class B+ optics, bridge mode / PPTP Ethernet UNI, AES-128 encryption). While the GPON and OMCI stacks implement standard **ITU-T G.984.3** and **ITU-T G.988**, compatibility with other OLT vendors and provisioning profiles (e.g., VEIP, PPPoE-on-ONU, IPTV multicast, or TX power levelling `Change_Power_Level` modes 1/2) has not yet been field-verified. Community test reports and issue feedback are warmly welcomed!

| OLT Vendor | Status | Tested Profile / Notes |
| :--- | :--- | :--- |
| **Huawei (`HWTC`)** | **Verified Live** | MA5600T/MA5800 (`HWTC · 10`), PPTP ETH UNI bridge, multi-VLAN, AES-128, `ME 263` optical test (`select=0`) |
| **Nokia / Alcatel-Lucent (`ALCL`)** | Untested | Standard G.984.3 / G.988 implemented — community reports welcome |
| **ZTE (`ZTEG`)** | Untested | Standard G.984.3 / G.988 implemented — community reports welcome |
| **Ubiquiti UFiber / Calix / FiberHome** | Untested | Standard G.984.3 / G.988 implemented — community reports welcome |

---

## Web UI Screenshots

ReefOS ships with a responsive single-page web interface (`pond`) featuring **built-in True OLED Dark Mode, crisp Light Mode, and System theme switching**, interactive Wave Fiber hardware cutaway, live arc gauges, 16 MB flash partition map, and **English, Spanish, and Polish** localization. *(Captured in True Dark Mode using `pond/web`'s synthetic mock data.)*

| Overview & Interactive Hardware Cutaway | Under the Hood: Gauges & Flash Map |
| :---: | :---: |
| ![ReefOS Overview](docs/screenshots/overview.png) | ![ReefOS Under the Hood](docs/screenshots/under-the-hood.png) |
| **Fiber, Optics & OLT Registration** | **2.5GbE LAN / Switch Port** |
| ![ReefOS Fiber & Optics](docs/screenshots/optics.png) | ![ReefOS Switch](docs/screenshots/switch.png) |
| **System, Device & Crash Viewer** | **Panel Access, AI Agent & Prometheus Monitoring** |
| ![ReefOS Device](docs/screenshots/device.png) | ![ReefOS Panel & Monitoring](docs/screenshots/panel.png) |
| **About ReefOS & Upstream BuchOS Credits** | |
| ![About ReefOS](docs/screenshots/about.png) | |

---

## Installing Safely from Stock Ubiquiti Firmware

> [!IMPORTANT]
> **Never overwrite your running bank, `boot`, `hw`, or `sec`.**
> Always install ReefOS into the **standby (unused) bank** so your original Ubiquiti stock firmware remains completely untouched as an instant fallback.

### Method 1: Automated Safe Installer Script (Recommended — SSH or Serial)

[`tools/install-wavefiber.sh`](tools/install-wavefiber.sh) automates standby-bank detection, flash layout verification, optional backup, read-back hash verification, and watchdog-protected trial boot (inspired by Peter-Pon's `install.sh`).

**What the script enforces before writing a single byte:**
1. Verifies `/proc/mtd` matches the exact 16 MiB Wave Fiber ONU partition map (`k0`/`k1` = `2 MiB`, `r0`/`r1` = `5312 KiB`, `boot`/`hw`/`sec` intact).
2. Reads `/proc/cmdline` (`root=31:5` → Bank 0, `root=31:7` → Bank 1) to find the **running bank** and targets **only the standby bank**.
3. Validates `uImage` (`0x27051956`) and `SquashFS` (`hsqs`) headers and size budgets.
4. Marks `sw_valid<standby>=0` during erase/write, reads both partitions back from flash, and verifies exact `sha256sum`/`md5sum` parity **before** touching U-Boot boot selection.
5. Arms **one-shot watchdog trial boot** by default (`sw_tryactive=<standby>`): if ReefOS fails to boot or nobody signs in within 5 minutes, U-Boot **automatically rolls back** to your untouched stock firmware!

#### Step-by-Step (from Stock Firmware over SSH/Serial)
1. Download `k0.uImage`, `r0.squashfs`, and [`install-wavefiber.sh`](tools/install-wavefiber.sh) from the [Releases](https://github.com/micallan17/open-wave-fiber-onu-fw/releases) page.
2. Copy them to `/tmp` on your Wave Fiber ONU:
   ```bash
   scp -O tools/install-wavefiber.sh k0.uImage r0.squashfs root@192.168.1.1:/tmp/
   ```
3. *(Recommended)* Run a **read-only dry run + factory backup** first, then copy the backups off to your PC:
   ```bash
   # On the ONU:
   sh /tmp/install-wavefiber.sh /tmp/k0.uImage /tmp/r0.squashfs --dry-run --backup /tmp/backup

   # From your PC (save mtd_hw.bin and mtd_sec.bin permanently!):
   scp -O 'root@192.168.1.1:/tmp/backup/*' ./wavefiber-backup/
   ```
4. Flash to the standby bank and reboot into trial boot:
   ```bash
   # On the ONU:
   sh /tmp/install-wavefiber.sh /tmp/k0.uImage /tmp/r0.squashfs
   ```
5. Within **5 minutes**, open `https://192.168.1.1/` and set a password for `admin` (`ssh admin@192.168.1.1` then takes it too). Once verified, `onu-trial` automatically commits the new bank! *(Pass `--commit` if you want to skip trial boot and commit immediately.)*

### Method 2: U-Boot Serial TFTP Install (Recovery / Bench)

If you have 3.3V TTL UART serial access (`115200 8N1`), power on the ONU, interrupt U-Boot (`9601D#`), set your PC to `192.168.1.7/24` running a TFTP server serving `uImage` (`k0.uImage`) and `rootfs` (`r0.squashfs`), and flash exclusively to **Bank 1**:

```text
setenv serverip 192.168.1.7
run upk1
run upr1
setenv sw_valid1 1
setenv sw_tryactive 1
saveenv
run b1
```

### Rolling Back to Your Previous (Stock) Firmware

Because your stock bank is never overwritten during initial install, you can switch back at any time:

- **From ReefOS SSH** (replace `0` with your stock bank):
  ```bash
  onu-update return 0 && reboot
  ```
- **From Stock SSH**:
  ```bash
  nv setenv sw_commit 0 && nv setenv sw_tryactive 2 && reboot
  ```
- **From U-Boot Serial (`9601D#`)**:
  ```text
  run b0
  ```

---

## Installing Safely on ODI / Luleey DFP-34X-2C2/2C3 SFP Sticks

ReefOS installs onto the **standby bank** of stock ODI / Luleey `DFP-34X-2C2` and `DFP-34X-2C3` GPON SFP sticks (`8 MiB` SPI NOR, `RTL9601D` + `GN25L95`), leaving your original stock firmware untouched in the other bank.

### 1. Optional Full 8 MiB Flash Backup (Recommended)
If your stock stick has SSH enabled (older vendor builds often require legacy SSH algorithms):
```bash
ssh -o KexAlgorithms=+diffie-hellman-group14-sha1,diffie-hellman-group1-sha1 \
    -o HostKeyAlgorithms=+ssh-rsa -o PubkeyAcceptedAlgorithms=+ssh-rsa \
    -o Ciphers=+3des-cbc admin@192.168.18.1 "cat /dev/mtd0 /dev/mtd1 /dev/mtd2 /dev/mtd3 /dev/mtd4 /dev/mtd5 /dev/mtd6 /dev/mtd7" \
    > dfp34x_full_8mb_backup.bin
```
*(Replace `192.168.18.1` with `192.168.1.1` if your stick uses ODI's default IP.)*

### 2. Download & Verify the Release Installer
Download **`reefos-vX.Y.Z-dfp34x-web-install.tar`** and **`SHA256SUMS`** from [Releases](https://github.com/micallan17/open-wave-fiber-onu-fw/releases), then verify integrity:
```bash
sha256sum -c SHA256SUMS --ignore-missing
gh attestation verify reefos-vX.Y.Z-dfp34x-web-install.tar \
    --repo micallan17/open-wave-fiber-onu-fw
```

### 3. Flash via Stock Vendor Web UI (Standby Bank Only)
1. Open the stick's stock Web UI (e.g., `http://192.168.18.1` on Luleey or `http://192.168.1.1` on ODI) and navigate to the **Firmware Upgrade** page.
2. Upload **`reefos-vX.Y.Z-dfp34x-web-install.tar`** and start the upgrade.
   - The installer verifies each partition's MD5 after writing (POSIX `fwu.sh`, compatible with stripped Luleey BusyBox), writes ReefOS to the **inactive bank**, and reboots into ReefOS on a **5-minute trial**.
   - Your `boot`, `env`, `env2`, `config`, and original stock firmware bank are never overwritten.

### 4. First Boot, 2.5G Auto-Negotiation & Rollback
- **Host Link:** ReefOS automatically probes `2500BaseX`, `HiSGMII` (2.5G), `1000BaseX`, and `SGMII` (1G) to match both 2.5GbE media converters and SFP+ cages.
- **Sign-In:** Open `https://<your-stick-ip>/` (e.g., `https://192.168.18.1/` on Luleey) and sign in with `admin` + your **existing stock admin password** (imported automatically from `config` XML on first boot). Signing in commits the trial boot.
- **Rolling Back to Stock:** If the stick does not come up within 5 minutes, U-Boot automatically reverts to your stock bank. Even after committing, you can return to stock at any time via **System → Software → Go back to the shipped firmware**.
- **Future Upgrades:** Once on ReefOS, upgrade normally via **System → Software** using **`reefos-vX.Y.Z-dfp34x-update-signed.bin`**.

---

## Quick Start & First Sign-In

> [!NOTE]
> **First-Boot Credentials & Settings Migrated from Stock Firmware:**
> - **ODI / Luleey `DFP-34X-2C2/2C3` SFP:** On first boot after flashing from stock Realtek SDK firmware, ReefOS automatically reads the stick's existing `config` XML and **imports your stock GPON identity** (serial number, vendor ID, PLOAM password, OMCI IDs), **MAC address**, **management IP/subnet** (e.g., `192.168.18.1/24` on Luleey or `192.168.1.1/24` on ODI), and **stock admin password** (`SUSER_PASSWORD`) as your initial ReefOS `root` password. Sign in with your existing stock password at your stick's existing management IP (you can change it anytime in **System → Panel**).
> - **Ubiquiti Wave Fiber ONU:** Stock Ubiquiti firmware does not use the Realtek SDK XML format, so ReefOS preserves your read-only `hw` optical calibration and `sec` MAC/board identity untouched, starts at **`https://192.168.1.1/`** with the default `root` / `admin` credentials below, and prompts you to set a new password on first sign-in.

1. Connect your PC to the ONU/SFP (on Wave Fiber ONU, assign a static IP on `192.168.1.0/24`, e.g., `192.168.1.100/24`; on an ODI/Luleey SFP stick, use your stick's existing subnet such as `192.168.18.0/24`).
2. Open the Web Management Panel at **`https://192.168.1.1/`** (Wave Fiber ONU) or your stick's existing management IP (e.g., **`https://192.168.18.1/`** on Luleey SFP):
   - **Username:** `root` (or `admin`)
   - **Password:** `admin` on Wave Fiber ONU *(prompted to change on first sign-in)*, or your **existing stock admin password** on ODI / Luleey SFP
3. **Configuring for your ISP OLT:**
   - Navigate to **Operator → Identity** and set your ONU **Serial Number**, **Vendor ID**, **Equipment ID**, **Hardware Version**, and **Software Image Version** (for example, to match a Huawei `HG8145V5`: `HWTC`, `HG8145V5`, `26AD.A`, `V5R020C10S202`, `OMCC 0x80`).
   - Connect your GPON fiber and check **Overview** / **Operator → OMCI database** for `O5 (In service)` and live TX/RX optical power.
4. **Choose your operating mode (optional — default is Bridge / SFU):**
   - **Bridge (SFU — default):** Plug straight into your own router (UniFi, pfSense, OPNsense); the ONU passes fiber traffic transparently.
   - **Router (HGU — plug & play):** Open **Internet → WAN → Operating mode → Set up Router mode**, pick **DHCP (IPoE)** or **PPPoE** + your ISP WAN VLAN, accept the suggested LAN gateway IP (e.g. `192.168.100.1/24`), click **Enable Router mode**, then **Confirm now**. Renew DHCP (or replug Ethernet) and open `https://<your-lan-ip>` — no SSH or managed switch needed!

---

## Configuration (Web UI & CLI)

> [!TIP]
> **Web UI First:** ReefOS is designed to be configured primarily through the **Web Management Panel** (`https://192.168.1.1/` by default, or your configured management IP). Every setting in the Web UI includes input validation, atomic persistence to `/config`, and automatic trial-rollback protection for network/management changes so you cannot accidentally lock yourself out.

### Primary Configuration via Web UI (Recommended)

| Area | Web UI Path | What You Can Configure |
| :--- | :--- | :--- |
| **GPON / OLT Identity** | **Operator → Identity** | 1-click **OLT Identity Presets** (auto-detected), GPON Serial Number, PLOAM password, Vendor ID, Equipment ID, Hardware/Software versions, OMCC version, and OLT-reported Ethernet/POTS port counts |
| **Bridge / Router Mode** | **Internet → WAN / LAN / NAT / Firewall** | Transparent L2 Bridge (default, **verified live** on `main`) or Router / HGU mode (PPPoE / IPoE, IPv4/IPv6, DHCP, NAT, port forwarding, firewall — *in active development on `hgu-dev`*) |
| **Fiber, 2.5GbE LAN & VLANs** | **Switch → Fiber / LAN (2.5GbE) / VLANs** | Live optics + **24h optics/thermal sparklines**, persisted **Last O5 drop** black-box viewer, **GPON multicast filter** (`gpon_mcast_drop`), 2.5GbE link mode (`2500Base-X` / `1000Base-X`), **802.3x PAUSE flow control** (`sfp_pause`), management VLAN & PVID, bridge VLANs, MAC table |
| **Device, Logs & Backups** | **System → Device** | Hostname, Product name (`ReefOS`), custom NTP server (e.g. local NAS), **`mtdoops` persistent crash records**, live **Kernel / Services / OMCI** log viewer, **Configuration Backup & Restore** (`.tar.gz` or optional client-side AES-256-GCM `.reefos` — offline decrypt with [`tools/decrypt-backup.py`](tools/decrypt-backup.py)), **Quick summary (`.txt`)** & **Full report (`.json`)**, factory reset |
| **Access, Keys & Monitoring** | **System → Panel / SSH / HTTPS** | Password, SSH authorized keys & key-only login, custom TLS certificates, read-only Prometheus/JSON & AI Agent bearer token |
| **Dual-Bank Updates** | **System → Software** | Upload Ed25519-signed `update-signed.bin` into the standby bank, watchdog-protected trial boot, **zero-reboot Copy to standby bank**, bank switching, full 16 MiB 1:1 SPI NOR flash backup |

### Command-Line / SSH Reference (Advanced / Headless)

For serial console recovery, scripting, or quick live inspection over SSH (`ssh admin@<onu-ip>`), ReefOS provides native CLI utilities that read and write the exact same persistent `/config` store as the Web UI:

```bash
# Check live GPON activation state (O1–O5), EqD, alarms, and counters
pon

# List active GEM ports, T-CONTs, and AES-128 encryption status
pon gem

# Inspect dual-bank A/B firmware status, SHA-256 digests, and Ed25519 signatures
onu-update status

# Copy the running firmware bank to the standby bank (zero reboot, SHA-256 verified)
onu-update copy

# Generate a sanitized plain-text diagnostics report (safe for GitHub issues)
/usr/lib/onu/onu-diag

# Toggle persistent hardware options live (zero reboot)
/usr/lib/onu/onu-hwopt set gpon_mcast_drop 1   # or 0 (default)
/usr/lib/onu/onu-hwopt set sfp_pause 0         # or 1 (default)

# View or manage persistent settings (identity, management IP/VLAN, NTP, SSH, TLS)
onu-config --help

# Decrypt an encrypted .reefos backup offline on your PC (requires python3-cryptography)
python3 tools/decrypt-backup.py backup.reefos backup.tar.gz && tar -tzf backup.tar.gz

# Restore ReefOS factory defaults (preserves bootloader, hw calibration, and dual-bank flash)
onu-factory-reset
```

> [!NOTE]
> Both the root filesystem (`r0`/`r1`, SquashFS) and `/config` (JFFS2, at runtime per upstream ADR 0016) are mounted **read-only**. Avoid editing files directly in `/etc`, `/run`, or `/config` expecting them to survive a reboot — always use the **Web UI**, **`onu-config`**, or **`/usr/lib/onu/onu-hwopt`** / **`onu-cfgbackup`** so changes briefly remount `/config` read-write, commit atomically, and remount read-only.

---

## Upgrading ReefOS

Once running ReefOS, upgrades use Ed25519-signed **`ReefOS Releases`** packages (`reefos-vX.Y.Z-update-signed.bin` for Wave Fiber ONU, or `reefos-vX.Y.Z-dfp34x-update-signed.bin` for ODI / Luleey SFP) and automatically write to the standby bank while preserving all settings.

*(For first-time installation on a stock ODI / Luleey `DFP-34X-2C2/2C3` SFP stick, upload **`reefos-vX.Y.Z-dfp34x-web-install.tar`** through the stock vendor Web UI — it writes ReefOS to the standby bank and leaves stock firmware untouched in the other bank.)*

### Verify a Release (`foss-verified`)
```bash
# 1. Verify SHA-256 checksums
sha256sum -c SHA256SUMS

# 2. Verify GitHub SLSA Build Provenance attestation
gh attestation verify reefos-vX.Y.Z-update-signed.bin \
    --repo micallan17/open-wave-fiber-onu-fw

# 3. Verify Ed25519 release signature
python3 br2-external/board/dfp-34x-2c3/signupdate.py check \
    reefos-vX.Y.Z-update-signed.bin \
    br2-external/board/dfp-34x-2c3/overlay/etc/onu-update.keys
```

### Web UI (Recommended)
1. Go to **System → Software**.
2. Upload **`reefos-vX.Y.Z-update-signed.bin`**.
3. Enable **Start it on trial right after the upload** and click **Write** — the ONU verifies the Ed25519 signature, flashes the standby bank, boots into it on trial, and auto-commits once you sign back in.

### Command Line (`onu-update` or `install-wavefiber.sh`)
```bash
# On the ONU (expand /tmp RAM mount for the ~3.6 MiB update file):
mount -o remount,size=16M /tmp

# From your PC:
scp -O reefos-vX.Y.Z-update-signed.bin root@192.168.1.1:/tmp/

# On the ONU:
onu-update write /tmp/reefos-vX.Y.Z-update-signed.bin
onu-update try
reboot
```
*(Or simply run `sh /tmp/install-wavefiber.sh /tmp/reefos-vX.Y.Z-update-signed.bin` — it automatically detects ReefOS and uses `onu-update` with signature verification.)*

---

## Flash Layout

### Ubiquiti Wave Fiber ONU (16 MiB SPI NOR)

```text
0x000000 ┌──────────────────────────────────────┐ 256 KiB   (mtd0:  boot   — READ-ONLY)
         │ U-Boot 2011.12 Bootloader            │
0x040000 ├──────────────────────────────────────┤ 8 KiB     (mtd1:  env)
         │ U-Boot Primary Environment           │
0x042000 ├──────────────────────────────────────┤ 8 KiB     (mtd2:  env2)
         │ U-Boot Redundant Environment         │
0x044000 ├──────────────────────────────────────┤ 240 KiB   (mtd3:  config — JFFS2)
         │ Persistent Settings & Identity       │
0x080000 ├──────────────────────────────────────┤ 2 MiB     (mtd4:  k0     — Bank 0 Kernel)
         │ Bank 0 Kernel (uImage)               │
0x280000 ├──────────────────────────────────────┤ 5312 KiB  (mtd5:  r0     — Bank 0 Rootfs)
         │ Bank 0 Rootfs (SquashFS)             │
0x7B0000 ├──────────────────────────────────────┤ 448 KiB   (mtd8:  oops   — mtdoops)
0x820000 ├──────────────────────────────────────┤ 64 KiB    (mtd9:  rr)
0x830000 ├──────────────────────────────────────┤ 2 MiB     (mtd6:  k1     — Bank 1 Kernel)
         │ Bank 1 Kernel (uImage)               │
0xA30000 ├──────────────────────────────────────┤ 5312 KiB  (mtd7:  r1     — Bank 1 Rootfs)
         │ Bank 1 Rootfs (SquashFS)             │
0xF60000 ├──────────────────────────────────────┤ 512 KiB   (mtd10: data)
0xFE0000 ├──────────────────────────────────────┤ 64 KiB    (mtd11: hw     — READ-ONLY)
         │ Per-Unit RTL8290C Optical Cal Data   │
0xFF0000 ├──────────────────────────────────────┤ 64 KiB    (mtd12: sec    — READ-ONLY)
         │ Factory MAC, Board ID & Security     │
0x1000000└──────────────────────────────────────┘
```

### ODI / Luleey DFP-34X-2C2/2C3 SFP (8 MiB SPI NOR)

```text
0x000000  boot   (256 KiB, read-only)  |  0x040000 env (8 KiB) | 0x042000 env2 (8 KiB)
0x044000  config (240 KiB, JFFS2)      |  0x080000 k0 (1856 KiB) | 0x250000 r0 (1984 KiB)
0x440000  k1     (1856 KiB)            |  0x610000 r1 (1984 KiB)
```

---

## Building from Source

### Prerequisites
- Linux host (Debian 13 / Ubuntu 24.04 / WSL2) with standard build tools:
  ```bash
  sudo apt update
  sudo apt install -y build-essential libncurses-dev bison flex libssl-dev \
      libelf-dev u-boot-tools rsync git python3 cpio unzip bc file gawk \
      cmake zstd xz-utils qemu-user
  ```

### Build, Audit & Sign
```bash
git clone https://github.com/micallan17/open-wave-fiber-onu-fw.git
cd open-wave-fiber-onu-fw

# Build Ubiquiti Wave Fiber ONU (runs flash-layout + image-budget + isa-gate)
make BOARD=ubnt_wave_fiber_onu

# Build ODI / Luleey DFP-34X-2C2/2C3 SFP (produces update.bin + web-install.tar)
make BOARD=odi_dfp_34x_2c3 IMAGE_OUT="$PWD/build/image-2c3"

# Generate CycloneDX 1.6 SBOM from Buildroot's package graph
make sbom BOARD=ubnt_wave_fiber_onu

# Sign update.bin with your Ed25519 private key
python3 br2-external/board/dfp-34x-2c3/signupdate.py sign \
    ~/.keys/wavefiber-release-key.pem \
    build/image/images/update.bin \
    build/image/images/update-signed.bin

# Verify signature against the public keyring
python3 br2-external/board/dfp-34x-2c3/signupdate.py check \
    build/image/images/update-signed.bin \
    br2-external/board/dfp-34x-2c3/overlay/etc/onu-update.keys
```

---

## Reporting Issues & Diagnostics

If you run into an OLT interoperability quirk, link negotiation issue, or UI bug, ReefOS includes a built-in **privacy-safe diagnostics exporter** (no SSH required):

1. **Web UI (Recommended):** Go to **System → Device → Diagnostics**:
   - **Quick summary (`.txt`)** — Compact plain-text snapshot (board model, ReefOS version & kernel, uptime, CPU/RAM/flash, GPON state/alarms/counters, optics & thermals, host link mode/PVID, `hwopt`, Last O5 Drop, and recent kernel/service/OMCI logs). Ideal for pasting directly into a GitHub Issue.
   - **Full report (`.json`)** — Complete structured diagnostic bundle (live telemetry, OMCI MIB database, GEM/T-CONT/VLAN/bridge tables, 24h optics history, crash records, and full logs). Ideal for attaching when debugging OLT/OMCI or host-link issues.
   - **Privacy by default:** Both exports automatically redact GPON serial numbers, PLOAM/LOID passwords, MAC addresses, IPs, and API tokens unless you explicitly opt in.
2. **CLI (SSH):** Run `/usr/lib/onu/onu-diag` to print the same sanitized report directly to your terminal.
3. **Submit Feedback:** Open an issue at [GitHub Issues](https://github.com/micallan17/open-wave-fiber-onu-fw/issues) with your **hardware target** (Wave Fiber ONU or ODI/Luleey SFP), **OLT vendor/model** (if known), and the attached `.txt` or `.json` diagnostics report.

---

## License

Released under the **GNU General Public License v2.0 only** (`GPL-2.0-only`), preserving all upstream copyrights and licenses:

- **Open-Wave-Fiber Port:** Copyright (C) 2026 Allan & Contributors.
- **open-dfp-34x-2c / BuchOS Base:** Copyright (C) 2026 Paweł Phan (`szop.hektar_1w@icloud.com`).
- **Linux Kernel:** Copyright (C) Linus Torvalds and Linux kernel contributors.
- **Monocypher:** Dual-licensed under BSD-2-Clause / CC0.

For full license texts, see the [`LICENSES/`](LICENSES/) directory.

---

## AI-Assisted Development Note

Portions of this port — including kernel driver drafting (`rtl8290c`), userspace C/TypeScript changes, CI workflows, and documentation — were developed with the assistance of **Google Antigravity (Gemini)**. All code was reviewed, statically audited (`isa-gate`, `checkpatch --strict`, `dt_binding_check`), and verified directly on physical Ubiquiti Wave Fiber ONU hardware and a live ISP GPON line.

*Disclaimer: Ubiquiti, EdgePoint, UFiber, and Wave are trademarks or registered trademarks of Ubiquiti Inc. This open-source project is independent and has no official affiliation, sponsorship, or endorsement from Ubiquiti Inc.*
