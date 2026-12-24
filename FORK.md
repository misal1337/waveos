# ReefOS with ONU VLAN tagging

A fork of [ReefOS](https://github.com/micallan17/open-wave-fiber-onu-fw) for the Ubiquiti Wave Fiber ONU. It adds:

- The ONU tags your operator's VLAN itself, so your router needs no VLAN.
- The ONU's page stays open at its address, untagged, whichever VLAN you choose.
- A **Detect VLAN** button on the LAN page.

Each release is one zip with the firmware and the Wave Fiber Flasher for Windows. The flasher's source is in `tools/wave-fiber-flasher`.

## Taking in a newer ReefOS

`tools/fork/update-from-upstream` merges the newest ReefOS release and checks that the additions above are still there. It publishes only with `--push`.
