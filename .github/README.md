# WaveOS

Open-source firmware for the Ubiquiti Wave Fiber ONU, built on [ReefOS](https://github.com/micallan17/open-wave-fiber-onu-fw). It adds:

- The ONU handles your operator's VLAN, so your router needs none. **Auto** finds the internet VLAN and follows it when the operator changes it. **Manual** uses the number you give. **Passthrough** leaves the VLAN to your router.
- **Detect VLAN** shows every VLAN your operator has set up, and which one is for voice or TV. Auto never uses a voice VLAN. With two or more possible internet VLANs it changes nothing and you choose.
- The ONU's page stays open at its address, untagged, with each of the three.
- **Fake OK** on the Identity page: the ONU answers OK to every OMCI setting of the operator, also one it cannot carry out. Off by default.
- One user, `admin`, for the page and SSH, with one password. There is no default password: the page asks you to set it first. `root` cannot sign in.
- The default address is `192.168.0.1`, also after a factory reset, since most routers use `192.168.1.1` themselves. The original guides say `192.168.1.1`.
- A factory reset also removes the hardware options (SSH on or off) and start scripts.

Each release is one zip with the firmware and the Wave Fiber Flasher for Windows. The flasher's source is in `tools/wave-fiber-flasher`. The hardware, the build and the credits are in the [README of ReefOS](../README.md).

## Taking in a newer ReefOS

`tools/fork/update-from-upstream` merges the newest ReefOS release and checks that the additions above are still there. It publishes only with `--push`.
