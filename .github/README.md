# WaveOS

**Open-source firmware for the Ubiquiti Wave Fiber ONU.** The ONU handles your operator's VLAN itself, so your router needs none. Or let the ONU be the router.

[**Download WaveOS**](https://github.com/misal1337/waveos/releases/latest) · [Install](#install) · [If something goes wrong](#if-something-goes-wrong) · [Reach the ONU behind a UniFi gateway](#reach-the-onu-behind-a-unifi-gateway)

| Dark | Light |
| :---: | :---: |
| ![The overview in the dark theme](../docs/screenshots/waveos-overview.png) | ![The overview in the light theme](../docs/screenshots/waveos-overview-light.png) |

## Features

- **Auto VLAN**: finds your operator's internet VLAN and follows it when it changes. If several could be the internet and it can't tell which, it changes nothing and you choose. Manual and Passthrough are there too.
- **Detect VLAN**: shows every VLAN your operator has set up on the line.
- **Bridge or router**: bridge by default. Router mode has PPPoE, DHCP and static IP. Switching between them needs no restart.
- **Full speed**: the switch chip forwards the traffic, not the processor. PPPoE on the ONU measured 1024 Mbit/s down and 970 up on a 1024 Mbit/s line.
- **Identity**: GPON serial, PLOAM password and OMCI values on one page, with a mark where the OLT sees the same. **Save** stores them, **Apply** registers again without a restart.
- **Fiber health**: light levels, temperatures, errors, the registration steps and the maker of the OLT.
- **A page that stays open**: the ONU answers at its own address whatever the VLAN setting, and [you choose that address](#the-onus-address).
- **Factory reset**: back to the ONU's own serial and Ubiquiti's default values.
- **Any screen**: phone to 4K, dark and light, in English, Spanish and Polish.
- **No default password**: you set it on first use. The user is `admin`, for the page and SSH.

## Why flashing is safe

The ONU has two firmware banks. One runs, the other is spare.

- The flasher only writes the **spare** bank. The firmware you are running is not touched.
- WaveOS first starts **on trial**. If it doesn't start, or nothing reaches it within 5 minutes, the ONU goes back to the other bank by itself.
- The boot loader, laser calibration and the ONU's factory identity are never written.

## Install

You need a Windows 10 or 11 PC that reaches the ONU, and the zip from the [Releases](https://github.com/misal1337/waveos/releases/latest) page. It holds the WaveOS image (`.bin`) and **ONU Flasher**, a signed app that needs no installation.

<img src="../docs/screenshots/onu-flasher.png" alt="ONU Flasher, with Ubiquiti's firmware running in bank 1 and WaveOS going to bank 0" width="380">

1. **Start from the firmware you want to keep.** On Ubiquiti's firmware, go on. If WaveOS is already running, click **Boot this bank** on the Ubiquiti bank first, or the update replaces your Ubiquiti copy.
2. **Connect.** Open ONU Flasher, enter the ONU's address, username and password, and click **Check**. Ubiquiti's default login is `ubnt` / `ubnt`. You see both banks and which one is running.
3. **Back up.** Tick **Back up the whole ONU before flashing** the first time. Keep the backup private: it holds your ONU's identity. Never write it to another ONU.
4. **Flash.** Choose the `.bin` and click **Flash image to Bank** twice. Don't unplug the ONU while it writes.
5. **Wait.** The ONU restarts into WaveOS. Leave the flasher open: once it reaches the ONU and the fiber is online, WaveOS stays. Opening the ONU's page in a browser counts too.
6. **Set your password** at `https://192.168.0.1`, the default address. The browser warns about the certificate because the ONU made it itself; accept it once.
7. **Turn the VLAN off on your router** for this connection. Auto does the rest. After a restart, the internet can take a minute or two.

On the first install, your PC must be able to reach `192.168.0.1`. If the ONU sits behind a router that needs a route or script for that ([UniFi gateways do](#reach-the-onu-behind-a-unifi-gateway)), run it again after every restart of the ONU, within the 5 minutes.

**Updates** go the same way. Your settings, address, serial and password stay.

## The ONU's address

The default is `192.168.0.1`, after the first install and after a factory reset. You can change it at any time, as often as you like:

1. Open **LAN**, then **Port (2.5GbE)**. Under **The ONU's IP address**, enter the new one and click **Change address**. Choose a network that nothing else at your place uses, such as `10.10.0.1/24`. `/24` suits almost everyone.
2. The ONU now answers at both the old and the new address. Click **Open at the new address**, sign in there and click **Finish the change**.
3. If you can't open the new address, do nothing. It goes away after 10 minutes and the old one stays, so a typing mistake can't lock you out.

If your router needs a route or script to reach the ONU, change the address there too. Your router and the ONU must not use the same address.

## If something goes wrong

| What you see | What to do |
|---|---|
| WaveOS doesn't start, or you can't reach it | Leave the ONU powered on. After about 5 minutes it goes back to the other bank by itself. |
| It went back to the old firmware | Nothing is lost. Usually the PC could not reach the ONU's address (`192.168.0.1` unless you changed it) or the fiber wasn't online. Check both and flash again. WaveOS leaves its reason in `/var/config/onu-trial-failed`. |
| The page opens but there is no internet | Check that the VLAN is off on your router. Then press **Detect VLAN** and choose **Manual**, or choose **Passthrough** and set the VLAN on the router. |
| The operator doesn't accept the ONU | Compare the serial under **Identity** with the one your operator knows. |
| Forgotten password or address | Hold the ONU's button for 5 seconds. It goes back to `192.168.0.1`, which you can change again, and asks for a new password (if it asks you to sign in instead, try `admin` with `ubnt`). Cloned serials have to be entered again. |
| You want Ubiquiti's firmware back | In the flasher, click **Boot this bank** on the Ubiquiti bank. It stays on it. |
| You flashed a wrong or damaged image | It is in the spare bank only. Go back to the good bank and flash the right one over it. |
| You no longer have a Ubiquiti bank | Flash a bank image that you saved with **Back up** to the spare bank. |

**Last resort: neither bank starts.** This needs the ONU opened and a 3.3 V serial adapter (115200 8N1). Stop the boot loader at power-on and type `run b0` or `run b1` to start a bank by hand. If neither works, the [ReefOS README](../README.md#method-2-u-boot-serial-tftp-install-recovery--bench) shows how to load firmware over the network from there. The flasher does not write a full backup back.

## Good to know

- Made for the Wave Fiber ONU only, not for the UFiber Loco, Nano or Instant. ONU Flasher refuses a file made for another ONU.
- In router mode, PPPoE is proven on a real line. DHCP and static IP have not been tried on one yet.
- Used daily on lines with Huawei OLTs. Other makers follow the same standards but are less tested, so reports are welcome.
- As with any firmware change, you do this at your own risk.

## For developers

ONU Flasher's source is in [`tools/onu-flasher`](../tools/onu-flasher). Hardware details, the build and the full credits are in the [ReefOS README](../README.md), which WaveOS is built on. `tools/fork/update-from-upstream` merges the newest ReefOS and checks that the additions above are still there.

License: GPL-2.0-only. Thanks to ReefOS and [BuchOS](https://github.com/saquili/open-dfp-34x-2c), which WaveOS stands on.

## Reach the ONU behind a UniFi gateway

An ONU plugged into a WAN port of a UniFi gateway gives you internet, but its page may not open, because the gateway has no address in the ONU's network. [**Enable_ONUs.bat**](../tools/enable-onus/Enable_ONUs.bat) gives it one. It is a small Windows file that you edit yourself.

**When the page stops opening, run it again.** The gateway forgets these settings, while your internet keeps working. Run it:

- after the gateway restarts or updates
- after the ONU restarts, is flashed or is unplugged
- after you change the WAN settings on the gateway
- any other time the internet works but the ONU's page doesn't open

**Set it up once**

1. Open [Enable_ONUs.bat](../tools/enable-onus/Enable_ONUs.bat) and click **Download raw file**. Put it in one folder with `putty.exe` from the [PuTTY site](https://www.chiark.greenend.org.uk/~sgtatham/putty/latest.html).
2. Turn on SSH in your UniFi console's settings and set a password there.
3. Right-click the file, choose **Edit**, and change what differs at your place:

   | In the file | Change it to |
   |---|---|
   | `eth0`, `eth1` | The gateway port each ONU is plugged into, in both lines of that ONU. Usually the number printed on the gateway minus one: port 1 is `eth0`, port 3 is `eth2`. |
   | `192.168.0.2`, `192.168.0.0/24` | Only if your ONU is not at `192.168.0.1`: a free address in the ONU's network, and that network. |
   | The two `echo` lines under **Second ONU** | Delete them if you have one ONU. |
   | `root@192.168.1.1` | Your gateway's address, after `root@`. |
   | `password`, after `-pw` | Your gateway's SSH password. |

4. Double-click the file. The first time, PuTTY asks whether you trust the gateway; accept it.
5. Open `https://192.168.0.1`, or the address you gave the ONU.

**The ONU and the gateway must be in different IP ranges.** If both are at `192.168.1.1`, the script can't work. Give the ONU an address in another range first, such as `192.168.0.1` or `192.168.2.1` ([how to change it in WaveOS](#the-onus-address)). Two ONUs need two different ranges as well.

Once you enter your password, it is in the file as plain text, so don't share your edited copy.
