// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The kernel backend (target/hw_kernel.c) set up as an OLT sets up an ONU of
 * two LAN ports, for two-ports.sh: each argument is VLAN:PORT-ID, a GEM port
 * that carries the VLAN, and "untagged=VLAN" gives the subscriber's untagged
 * frames that VLAN. It leaves the bridge and the filters it made behind.
 */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "hw/hw.h"
#include "hw_kernel.h"

extern const struct omci_hw_ops omci_hw_kernel_ops;

int main(int argc, char **argv)
{
	struct omci_hw_bridge_port ports[OMCI_HW_BRIDGE_MAX_PORTS] = { 0 };
	struct omci_hw_vlan_xlate rule = { .kind = OMCI_HW_VLAN_CVID_PUSH };
	struct omci_hw_reject rejected;
	bool untagged = false;
	size_t n = 0;

	/* The two Ethernet UNIs, both the subscriber's side. */
	ports[n++].port_id = OMCI_HW_BRIDGE_UNI;
	ports[n++].port_id = OMCI_HW_BRIDGE_UNI;
	for (int i = 1; i < argc; i++) {
		unsigned int vid, gem;

		if (sscanf(argv[i], "untagged=%u", &vid) == 1) {
			rule.assign_cvid = (uint16_t)vid;
			untagged = true;
		} else if (sscanf(argv[i], "%u:%u", &vid, &gem) == 2 &&
			   n < OMCI_HW_BRIDGE_MAX_PORTS) {
			ports[n].port_id = (uint16_t)gem;
			ports[n].vlan[0] = (uint16_t)vid;
			ports[n++].num_vlan = 1;
		} else {
			fprintf(stderr, "two_ports: not understood: %s\n",
				argv[i]);
			return 2;
		}
	}
	if (omci_hw_kernel_ops.bridge_apply(ports, n, &rejected) != OMCI_OK) {
		puts("two_ports: the bridge was refused");
		return 1;
	}
	if (omci_hw_kernel_ops.vlan_apply(&rule, untagged ? 1 : 0,
					  &rejected) != OMCI_OK) {
		puts("two_ports: the VLAN rules were refused");
		return 1;
	}
	return 0;
}
