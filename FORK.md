# ReefOS with ONU VLAN tagging

A fork of [ReefOS](https://github.com/micallan17/open-wave-fiber-onu-fw) for the Ubiquiti Wave Fiber ONU. It adds:

- The ONU tags your operator's VLAN itself, so your router needs no VLAN.
- The ONU's page stays open at its address, untagged, whichever VLAN you choose.
- The ONU finds your operator's internet VLAN by itself, uses it, and follows it when the operator changes it. Voice VLANs are never used. A line without a VLAN works too. With two or more possible VLANs nothing is changed: you choose one on the LAN page or on your router. Choosing one yourself turns the automatic mode off.
- A **Detect VLAN** button on the LAN page.
- **Fake OK** on the Identity page: the ONU answers OK to every OMCI setting of the operator, also one it cannot carry out. Off by default.
- One user, `admin`, for the page and SSH, with one password. There is no default password: the page asks you to set it first. `root` cannot sign in.
- The default address is `192.168.0.1`, also after a factory reset, since most routers use `192.168.1.1` themselves. The original guides say `192.168.1.1`.
- A factory reset also removes the hardware options (SSH on or off) and start scripts.

Each release is one zip with the firmware and the Wave Fiber Flasher for Windows. The flasher's source is in `tools/wave-fiber-flasher`.

## Taking in a newer ReefOS

`tools/fork/update-from-upstream` merges the newest ReefOS release and checks that the additions above are still there. It publishes only with `--push`.
