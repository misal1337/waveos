---
name: Bug Report / OLT Interop Feedback
about: Report a bug, link issue, or OLT interoperability finding on WaveOS
title: "[Bug] "
labels: ""
assignees: ""
---

## Hardware & Environment
- **Hardware target:** *(Ubiquiti Wave Fiber ONU / ODI DFP-34X-2C2 / Luleey DFP-34X-2C2 / other)*
- **WaveOS version:** *(e.g. v1.12.2)*
- **Host / Router:** *(e.g. UniFi UCG Fiber, OPNsense, 2.5GbE media converter)*
- **OLT vendor / model (if known):** *(e.g. Huawei MA5800 / HWTC, ZTE, Nokia, FiberHome)*
- **Operating mode:** *(Bridge SFU / Router HGU)*

## What Happened
Describe the issue and steps to reproduce.

## Diagnostics Report (Privacy-Safe by Default)
Please attach either:
- **System → Device → Diagnostics → Quick summary (`.txt`)** *(for general issues)*, or
- **System → Device → Diagnostics → Full report (`.json`)** *(for OLT / OMCI / VLAN / link issues)*, or
- Output of `/usr/lib/onu/onu-diag` over SSH.

> **Privacy note:** WaveOS diagnostics automatically redact GPON serial numbers, PLOAM/LOID passwords, MAC addresses, IPs, and API tokens unless you explicitly opt in. Double-check before posting if you attach custom logs.
