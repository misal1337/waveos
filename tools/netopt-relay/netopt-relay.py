#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# SPDX-FileCopyrightText: 2026 Allan & Contributors
"""
Open-Wave-Fiber -> Network Optimizer Custom PON Stats (HTTP JSON v1) relay.

Polls the Open-Wave-Fiber ONU's read-only Monitoring API over HTTPS using a
read-only Monitoring Key and serves the Network Optimizer Custom PON Stats
JSON Contract v1 on HTTP port 10012 (default).

Environment variables:
  ONU_URL        Base URL of the ONU (default: https://192.168.10.1)
  MONITOR_KEY    Read-only Monitoring Key from System -> Panel -> Monitoring
  LISTEN_HOST    Bind address (default: 0.0.0.0)
  LISTEN_PORT    Bind port (default: 10012)
  POLL_TIMEOUT   HTTP request timeout to ONU in seconds (default: 8)
"""

from http.server import BaseHTTPRequestHandler, HTTPServer
import json
import math
import os
import ssl
import urllib.error
import urllib.request

ONU_URL = os.environ.get("ONU_URL", "https://192.168.10.1").rstrip("/")
MONITOR_KEY = os.environ.get("MONITOR_KEY", "").strip()
LISTEN_HOST = os.environ.get("LISTEN_HOST", "0.0.0.0")
LISTEN_PORT = int(os.environ.get("LISTEN_PORT", "10012"))
POLL_TIMEOUT = float(os.environ.get("POLL_TIMEOUT", "8"))

SSL_CTX = ssl._create_unverified_context()


def uw_to_dbm(uw):
    if uw is None or uw <= 0:
        return None
    return round(10.0 * math.log10(float(uw) / 1000.0), 2)


def hex_ascii(h):
    if not h or not isinstance(h, str):
        return ""
    try:
        return bytes.fromhex(h).replace(b"\x00", b"").decode("ascii", errors="ignore").strip()
    except ValueError:
        return ""


def hex_int(h):
    if not h or not isinstance(h, str):
        return None
    try:
        return int(h, 16)
    except ValueError:
        return None


def fetch_json(path):
    headers = {"Accept": "application/json"}
    if MONITOR_KEY:
        headers["Authorization"] = f"Bearer {MONITOR_KEY}"
    req = urllib.request.Request(ONU_URL + path, headers=headers)
    with urllib.request.urlopen(req, context=SSL_CTX, timeout=POLL_TIMEOUT) as r:
        return json.loads(r.read().decode("utf-8"))


def build_payload():
    data = fetch_json(
        "/api/getm?ids=onu,optics,thermal,ports,gem_ports,uptime,firmware"
    )

    onu = data.get("onu") or {}
    optics = data.get("optics") or {}
    ports = data.get("ports") or []
    gem_ports = data.get("gem_ports") or []
    uptime = data.get("uptime") or {}
    firmware = data.get("firmware") or {}

    out = {}

    # 1. Optics (DDM)
    opt_out = {}
    rx_dbm = uw_to_dbm(optics.get("rx_power_uw"))
    tx_dbm = uw_to_dbm(optics.get("tx_power_uw"))
    if rx_dbm is not None:
        opt_out["rx_power_dbm"] = rx_dbm
    if tx_dbm is not None:
        opt_out["tx_power_dbm"] = tx_dbm
    if optics.get("temperature_c") is not None:
        opt_out["temperature_c"] = round(float(optics["temperature_c"]), 2)
    if optics.get("vcc_v") is not None:
        opt_out["voltage_v"] = round(float(optics["vcc_v"]), 3)
    if optics.get("bias_ma") is not None:
        opt_out["bias_ma"] = round(float(optics["bias_ma"]), 2)
        opt_out["bias_warn_high_ma"] = 80
    opt_out["alarms"] = []
    if opt_out:
        out["optics"] = opt_out

    # 2. PLOAM state (o1..o7 -> 1..7)
    state_str = str(onu.get("state") or "").lower()
    curr_state = None
    if len(state_str) == 2 and state_str[0] == "o" and state_str[1].isdigit():
        curr_state = int(state_str[1])
    if curr_state is not None:
        ploam = {"curr_state": curr_state}
        if onu.get("state_ms") is not None:
            ploam["elapsed_msec"] = int(onu["state_ms"])
        out["ploam"] = ploam

    # 3. GTC status & encryption
    gtc_status = {}
    if curr_state == 5:
        gtc_status["ds_state"] = 3
    if onu.get("onu_id") is not None:
        gtc_status["onu_id"] = int(onu["onu_id"])
    if onu.get("eqd") is not None:
        gtc_status["eqd_bits"] = int(onu["eqd"])
        gtc_status["onu_response_time"] = int(onu["eqd"])
    if isinstance(gem_ports, list) and gem_ports:
        gtc_status["gem_ports"] = len(gem_ports)
    if gtc_status:
        out["gtc_status"] = gtc_status

    # 4. GTC counters
    c = onu.get("counters") or {}
    if c:
        out["gtc_counters"] = {
            "bip": int(c.get("bip_errors", 0)),
            "bwmap_error_uncorr": int(c.get("bwmap_crc_errors", 0)),
            "allocations_total": int(c.get("bwmap_rx", 0)),
            "rx_gem_frames_total": int(c.get("gem_frames", 0)),
            "fec_error_corr": int(c.get("fec_corrected_bytes", 0)),
            "fec_words_corr": int(c.get("fec_corrected_codewords", 0)),
            "fec_words_uncorr": int(c.get("fec_uncorrectable_codewords", 0)),
            "fec_words_total": int(c.get("fec_codewords", 0)),
        }

    # 5. Host LAN link (eth0)
    eth0 = next((p for p in ports if isinstance(p, dict) and p.get("name") == "eth0"), None)
    if eth0:
        up = 1 if eth0.get("operstate") == "up" else 0
        spd = int(eth0.get("speed_mbit") or 0)
        out["lan"] = {
            "link_up": up,
            "link_status": up,
            "mode": spd,
        }

    # 6. Uptime & CPU
    if uptime.get("up_s") is not None:
        up_s = float(uptime["up_s"])
        idle_s = float(uptime.get("idle_s") or 0.0)
        out["sfp_uptime_s"] = int(up_s)
        out["cpu"] = {
            "busy_s": round(max(0.0, up_s - idle_s), 2),
            "total_s": round(up_s, 2),
        }

    # 7. Running firmware version
    running = firmware.get("running")
    for b in firmware.get("banks") or []:
        if isinstance(b, dict) and b.get("bank") == running and b.get("version"):
            out["sfp_fw_version"] = f"Open-Wave-Fiber {b['version']}"
            break

    # 8. OMCI summary, AES-128 encryption state (ME 268), and OLT-G (ME 131)
    try:
        omci_resp = fetch_json("/api/get/omci")
        omci = omci_resp.get("value") if isinstance(omci_resp, dict) else None
        if isinstance(omci, dict):
            omci_out = {"up": 1}
            frames = omci.get("frames") or {}
            if frames.get("handled") is not None:
                omci_out["rx_frames"] = int(frames["handled"])

            mes = omci.get("mes") or []
            enc_count = 0
            svc_count = 0
            for me in mes:
                if not isinstance(me, dict):
                    continue
                cls = me.get("class")
                attrs = me.get("attrs") or {}
                if cls == 268:
                    st = hex_int(attrs.get("8"))
                    if st is not None and st > 0:
                        enc_count += 1
                elif cls == 266:
                    svc_count += 1
                elif cls == 2:
                    mds = hex_int(attrs.get("1"))
                    if mds is not None:
                        omci_out["mib_data_sync"] = mds
                elif cls == 131:
                    vid = hex_ascii(attrs.get("1"))
                    eqid = hex_ascii(attrs.get("2"))
                    ver = hex_ascii(attrs.get("3"))
                    if vid:
                        out["olt_vendor_id"] = vid
                    if eqid:
                        out["olt_model"] = eqid
                    if ver:
                        out["olt_version"] = ver

            if svc_count > 0:
                omci_out["services"] = svc_count
            out["omci"] = omci_out
            out["encryption"] = {
                "aes_active": enc_count > 0,
                "gem_ports_encrypted": enc_count,
            }
    except Exception:
        pass

    return out


class RelayHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        try:
            body = json.dumps(build_payload(), separators=(",", ":")).encode("utf-8")
        except urllib.error.HTTPError as e:
            body = json.dumps({
                "error": f"onu_http_{e.code}",
                "message": f"ONU at {ONU_URL} returned HTTP {e.code}",
            }).encode("utf-8")
        except Exception as e:
            body = json.dumps({
                "error": "onu_unreachable",
                "message": f"Could not reach ONU at {ONU_URL}: {e}",
            }).encode("utf-8")

        self.send_response(200)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, fmt, *args):
        return


def main():
    if not MONITOR_KEY:
        print("WARNING: MONITOR_KEY is empty; ONU requests will fail with HTTP 401.", flush=True)
    server = HTTPServer((LISTEN_HOST, LISTEN_PORT), RelayHandler)
    print(f"netopt-relay listening on http://{LISTEN_HOST}:{LISTEN_PORT}/ -> {ONU_URL}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
