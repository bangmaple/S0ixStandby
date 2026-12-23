// S0ixPme.cpp — which PCI function raised a PME for the wake (read-only).
//
// On Intel PCHs GPE 0x6d is PME_B0, the PME line shared by the integrated
// bus-0 functions (xHCI, xDCI, HDA, ISH, ...). macOS names such a wake after
// whichever device's _PRW lists that GPE (often "XDCI"), so the name doesn't
// say which function signalled it (#9). Each function that raises a PME sets
// PME_Status (PMCSR bit 15). This samples PMCSR of every bus-0 function with
// a PCI PM capability at the end of the sleep action and first thing at the
// wake action, before any driver clears it, and publishes "PME status at
// wake". Nothing is written. Bus 0 only: no PCIe link is woken by the reads.

#include "S0ixStandby.hpp"

#define LOG(fmt, ...)  s0ixLog(fmt, ##__VA_ARGS__)

void S0ixStandby::setupPme()
{
	if (pmeCount) return;
	OSDictionary *match = serviceMatching("IOPCIDevice");
	OSIterator *it = match ? getMatchingServices(match) : nullptr;
	OSSafeReleaseNULL(match);
	if (!it) return;
	while (OSObject *o = it->getNextObject()) {
		IOPCIDevice *dev = OSDynamicCast(IOPCIDevice, o);
		if (!dev || dev->getBusNumber() != 0) continue;
		UInt8 pm = 0;
		if (!dev->findPCICapability(kIOPCIPowerManagementCapability, &pm) || !pm) continue;
		if (pmeCount >= kMaxPme) break;
		dev->retain();
		pmeDev[pmeCount] = dev;
		pmeCap[pmeCount] = pm;
		pmeId[pmeCount] = dev->configRead32(kIOPCIConfigVendorID);
		pmeSlot[pmeCount] = (uint8_t)((dev->getDeviceNumber() << 3) | dev->getFunctionNumber());
		pmeCount++;
	}
	it->release();
}

void S0ixStandby::pmeSleep()
{
	if (!pmeCount) setupPme();
	for (uint32_t i = 0; i < pmeCount; i++)
		pmeAtSleep[i] = pmeDev[i]->configRead16(pmeCap[i] + 4);
	pmeSleepValid = true;
}

void S0ixStandby::pmeWake()
{
	pmeWakeValid = false;
	if (!pmeSleepValid) return;
	for (uint32_t i = 0; i < pmeCount; i++)
		pmeAtWake[i] = pmeDev[i]->configRead16(pmeCap[i] + 4);
	pmeWakeValid = true;
	pmeSleepValid = false;
}

void S0ixStandby::pmePublish()
{
	if (!pmeWakeValid) return;
	pmeWakeValid = false;
	static char buf[700];
	size_t n = 0;
	auto add = [&](int r) { if (r > 0) n = ((size_t)r < sizeof(buf) - n) ? n + (size_t)r : sizeof(buf) - 1; };
	uint32_t found = 0;
	for (uint32_t i = 0; i < pmeCount && n + 1 < sizeof(buf); i++) {
		const uint16_t w = pmeAtWake[i], s = pmeAtSleep[i];
		if (w == 0xFFFF || !(w & 0x8000)) continue;
		found++;
		add(snprintf(buf + n, sizeof(buf) - n, "%s00:%02x.%x %04x:%04x (PMCSR 0x%04x at wake, 0x%04x at sleep: D%u, PME_En %u%s)",
		             n ? "; " : "", pmeSlot[i] >> 3, pmeSlot[i] & 7, pmeId[i] & 0xFFFF, pmeId[i] >> 16,
		             w, s, w & 3, (w >> 8) & 1, (s & 0x8000) ? ", already set at sleep" : ""));
	}
	if (!found)
		snprintf(buf, sizeof(buf), "none of %u bus-0 functions had PME_Status set at wake", pmeCount);
	setProperty("PME status at wake", buf);
	LOG("PME status at wake: %s", buf);
}
