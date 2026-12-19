//
//  S0ixTcss.cpp
//  S0ixStandby (HP ProBook 4 G1i sleep plan, not upstream), HP patches 07/08, opt-in -s0ixtcssd3 [-s0ixtcssiom].
//
//  Meteor Lake / Arrow Lake Type-C subsystem (TCSS) D3cold for the Deep Idle halt.
//  The IOE PMC requires TMU_PLL_OFF for S0i2.0-2.2; it stays on because the TCSS never enters D3cold on macOS.
//  Firmware (INTEL TcssSsdt): when SA NVS TRTD != 0, TXHC._PR0/_PR3 = \_SB.PC00.D3C, D3C._OFF -> TCOF (IOM
//  REGBAR+0x40 TD3C = 1), D3C._ON -> TCON (TD3C = 0, wait <= 100 ms for TACK = 0). On this HP TRTD = 0, so D3C
//  does not exist (patch 07 found none). Patch 08 calls Darwin-only helpers from SSDT-TCSSD3 on the PEPD device
//  (where the LPS0 _DSM is already evaluated):
//    TCSQ ()   read-only status bits (published at setup and after each sleep)
//    TCSO (n)  D3cold on: firmware D3C._OFF if it exists; with n = 1 (-s0ixtcssiom) the same TD3C write directly
//    TCSN ()   D3cold off: firmware D3C._ON, or TD3C = 0 + TACK poll (firmware TCON)
//  Guards at the sleep action: 00:0d.0 in D3hot and no USB device below the Type-C xHCI. TCSN at the wake action,
//  after the _DSM exit, before any driver wakes. Without SSDT-TCSSD3 nothing happens.
//
//  SPDX-License-Identifier: BSD-3-Clause
//

#include "S0ixStandby.hpp"
#include <IOKit/IOLib.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/acpi/IOACPIPlatformDevice.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>

#define LOG(fmt, ...)  s0ixLog(fmt, ##__VA_ARGS__)

static void tcssBits(UInt32 q, char *out, size_t cap)
{
	snprintf(out, cap, "TCSQ 0x%02x: %s, TRTD %s, firmware D3C %s, IOMB %s, TD3C %u, TACK %u, DPOF %u%s",
	         (unsigned)q, (q & 1) ? "Darwin" : "not Darwin", (q & 2) ? "on" : "0", (q & 4) ? "present" : "absent",
	         (q & 8) ? "set" : "0", (unsigned)((q >> 4) & 1), (unsigned)((q >> 5) & 1), (unsigned)((q >> 6) & 1),
	         (q & 0x80) ? ", SD3C veto" : "");
}

void S0ixStandby::setupTcssD3()
{
	if (tcssSearched) return;
	tcssSearched = true;
	int dummy = 0;
	tcssIom = PE_parse_boot_argn("-s0ixtcssiom", &dummy, sizeof(dummy));
	char buf[256], bits[160];
	UInt32 q = 0;
	if (!lps0 || lps0->evaluateInteger("TCSQ", &q) != kIOReturnSuccess || q == 0xFF) {
		setProperty("TCSS D3cold", "SSDT-TCSSD3 not loaded (no PEPD.TCSQ): nothing to do");
		return;
	}
	OSDictionary *match = serviceMatching("IOPCIDevice");
	OSIterator *it = match ? getMatchingServices(match) : nullptr;
	OSSafeReleaseNULL(match);
	while (it && !tcssXhci) {
		OSObject *o = it->getNextObject();
		if (!o) break;
		IOPCIDevice *d = OSDynamicCast(IOPCIDevice, o);
		if (!d || d->getBusNumber() != 0 || d->getDeviceNumber() != 0x0D || d->getFunctionNumber() != 0) continue;
		if ((d->configRead32(kIOPCIConfigVendorID) & 0xFFFF) != 0x8086) continue;
		UInt8 pm = 0;
		if (!d->findPCICapability(kIOPCIPowerManagementCapability, &pm) || !pm) continue;
		d->retain(); tcssXhci = d; tcssPmCap = pm;
	}
	OSSafeReleaseNULL(it);
	tcssBits(q, bits, sizeof(bits));
	if (!tcssXhci) snprintf(buf, sizeof(buf), "no Type-C xHCI at 00:0d.0; %s", bits);
	else snprintf(buf, sizeof(buf), "armed (-s0ixtcssd3%s): %s", tcssIom ? " -s0ixtcssiom" : ", firmware D3C only", bits);
	setProperty("TCSS D3cold", buf);
	LOG("TCSS D3cold %s", buf);
}

static bool hasUsbChildren(IORegistryEntry *xhci)
{
	bool found = false;
	if (OSIterator *it = xhci->getChildIterator(gIOServicePlane)) {
		while (OSObject *o = it->getNextObject()) {
			IORegistryEntry *ctl = OSDynamicCast(IORegistryEntry, o);
			if (!ctl) continue;
			if (OSIterator *it2 = ctl->getChildIterator(gIOServicePlane)) {
				while (OSObject *o2 = it2->getNextObject()) {
					IORegistryEntry *e = OSDynamicCast(IORegistryEntry, o2);
					if (e && e->metaCast("IOUSBHostDevice")) { found = true; break; }
				}
				it2->release();
			}
			if (found) break;
		}
		it->release();
	}
	return found;
}

void S0ixStandby::tcssSleep()
{
	tcssOff = false;
	tcssLast[0] = 0;
	if (!tcssD3 || !tcssXhci || !lps0) return;
	uint16_t pmcsr = tcssXhci->configRead16(tcssPmCap + 4);
	const char *why = nullptr;
	if ((pmcsr & 3) != 3) why = "00:0d.0 not in D3hot";
	else if (hasUsbChildren(tcssXhci)) why = "a USB device is attached to the Type-C xHCI";
	UInt32 rc = 0xEE, q = 0;
	if (!why) {
		OSNumber *arg = OSNumber::withNumber(tcssIom ? 1ULL : 0ULL, 32);
		OSObject *params[1] = { arg };
		if (arg && lps0->evaluateInteger("TCSO", &rc, params, 1) != kIOReturnSuccess) rc = 0xEE;
		OSSafeReleaseNULL(arg);
		tcssOff = (rc == 1 || rc == 2);
	}
	lps0->evaluateInteger("TCSQ", &q);
	snprintf(tcssLast, sizeof(tcssLast), "sleep: %s (PMCSR 0x%04x, TCSO 0x%x, TCSQ 0x%02x)",
	         why ? why : (tcssOff ? "D3cold requested" : "TCSO refused/failed"), pmcsr, (unsigned)rc, (unsigned)q);
	tcssCount += tcssOff ? 1 : 0;
}

void S0ixStandby::tcssWake()
{
	if (!lps0 || !tcssLast[0]) return;
	char buf[sizeof(tcssLast) + 96];
	if (tcssOff) {
		UInt32 rc = 0xEE, q = 0;
		if (lps0->evaluateInteger("TCSN", &rc) != kIOReturnSuccess) rc = 0xEE;
		lps0->evaluateInteger("TCSQ", &q);
		tcssOff = false;
		snprintf(buf, sizeof(buf), "%s; wake: TCSN 0x%x%s, TCSQ 0x%02x; %u halts in D3cold", tcssLast, (unsigned)rc,
		         (rc & 0x80) ? " (TACK did not clear in 100 ms)" : "", (unsigned)q, tcssCount);
	} else snprintf(buf, sizeof(buf), "%s", tcssLast);
	setProperty("TCSS D3cold last sleep", buf);
	LOG("TCSS %s", buf);
}

void S0ixStandby::tcssFree()
{
	if (tcssOff && lps0) { UInt32 rc; lps0->evaluateInteger("TCSN", &rc); tcssOff = false; }
	OSSafeReleaseNULL(tcssXhci);
}
