import { expect, test } from "vitest";
import type { Live } from "../api/types";
import { savedWan } from "./savedWan";

const lan = (conn: string) => ({ id: 1, conn, vlan: "", address: "192.168.2.1/24", dhcp: "on" });
const ppp = { id: 1, user: "u@isp", secret_set: true, vlan: "100", mac: "", family: "both" };
const fixed = {
  id: 1,
  kind: "static",
  vlan: "200",
  mac: "02:00:00:00:00:01",
  family: "ipv4",
  address: "198.51.100.10/24",
  gateway: "198.51.100.1",
  dns: "192.0.2.8",
};
const live = (s: object) =>
  ({ settings: { sessions: [], ipoe: [], lans: [], ...s } }) as unknown as Live;

test("nothing saved: an empty PPPoE form", () => {
  const f = savedWan(live({}));
  expect([f.kind, f.user, f.secretSet, f.address, f.vlan("pppoe")]).toEqual([
    "pppoe",
    "",
    false,
    "",
    "",
  ]);
  expect(savedWan(undefined).kind).toBe("pppoe");
});
test("a static address: its type and every field", () => {
  const f = savedWan(live({ ipoe: [fixed], lans: [lan("ipoe:1")] }));
  expect([f.kind, f.address, f.gateway, f.dns]).toEqual([
    "static",
    "198.51.100.10/24",
    "198.51.100.1",
    "192.0.2.8",
  ]);
  expect([f.vlan("static"), f.mac("static")]).toEqual(["200", "02:00:00:00:00:01"]);
});
test("both saved: the type is the one in use, the other keeps its fields", () => {
  const both = { sessions: [ppp], ipoe: [fixed] };
  const a = savedWan(live({ ...both, lans: [lan("pppoe:1")] }));
  expect([a.kind, a.user, a.secretSet, a.address]).toEqual([
    "pppoe",
    "u@isp",
    true,
    "198.51.100.10/24",
  ]);
  expect([a.vlan("pppoe"), a.vlan("static"), a.otherMac("pppoe")]).toEqual([
    "100",
    "200",
    "02:00:00:00:00:01",
  ]);
  expect(savedWan(live({ ...both, lans: [lan("ipoe:1")] })).kind).toBe("static");
});
test("IPv4 over IPv6 keeps what was set", () => {
  const f = savedWan(live({ sessions: [{ ...ppp, dslite: "on", aftr: "aftr.example.net" }] }));
  expect([f.dslite, f.aftr]).toEqual([true, "aftr.example.net"]);
  expect(savedWan(live({ sessions: [ppp] })).dslite).toBe(false);
});
test("DHCP has no typed address", () => {
  const f = savedWan(live({ ipoe: [{ ...fixed, kind: "dhcp" }], lans: [lan("ipoe:1")] }));
  expect([f.kind, f.address, f.gateway, f.dns]).toEqual(["dhcp", "", "", ""]);
});
