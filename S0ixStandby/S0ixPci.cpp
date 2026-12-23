//
//  S0ixPci.cpp
//  S0ixStandby — PCIe link power, PMC LTR and the Intel I219 S0ix flow.
//
//    -s0ixpcidump     read-only: for every PCI Express function, link ASPM
//                     and CLKREQ (LnkCtl), LTR enable (DevCtl2), L1 PM
//                     substates control, LTR max latencies and PMCSR, awake
//                     (about 30 s after boot) and at the Deep Idle sleep
//                     action. Also the PMC's per-IP LTR registers (PWRM
//                     0x1B60..., what Linux shows in pmc_core/ltr_show) right
//                     before the halt, on TGL / ADL / RPL.
//    s0ixltrignore=N  opt-in: OR bit mask N into the PMC's LTR_IGNORE
//                     register (PWRM 0x1B0C) for the Deep Idle halt only and
//                     restore it at wake. Bit = index in Linux's ltr_show
//                     list (e.g. bit 8 = SOUTHPORT_C = root ports 00:1d.x).
//                     Only for devices that are idle during sleep.
//    -s0ixl12         opt-in: PCI-PM L1.2 on root-port links whose endpoint is
//                     in D3hot at the Deep Idle sleep action, with the timing
//                     values Linux computes (aspm_calc_l12_info); restored at
//                     the wake action. Design and values: vikenzo196
//                     (S0ixSleep l12Prepare/l12Apply/l12Restore, BSD-3).
//    -s0ixlans0ix     opt-in (implies -s0ixlanpm): Linux e1000e's S0ix entry
//                     flow for the PCH-integrated Intel I219 (00:1f.6) at the
//                     sleep action and its exit flow at the wake action
//                     (e1000e netdev.c e1000e_s0ix_entry_flow/_exit_flow).
//
//  SPDX-License-Identifier: BSD-3-Clause
//

#include "S0ixStandby.hpp"

#include <IOKit/IOLib.h>

#define LOG(fmt, ...)  s0ixLog(fmt, ##__VA_ARGS__)

static inline void snCat(char *buf, size_t cap, size_t &n, int r)
{
	if (r > 0) n += (size_t)r;
	if (n >= cap) n = cap - 1;
	(void)buf;
}

// ---------------------------------------------------------------------------
// -s0ixpcidump
// ---------------------------------------------------------------------------

void S0ixStandby::pciCapture(PciRec &r)
{
	r.valid = false;
	if (!r.dev) return;
	IOPCIDevice *d = r.dev;
	r.pmcsr = r.pmCap ? d->configRead16(r.pmCap + 4) : 0xFFFF;
	if (r.pmcsr == 0xFFFF && d->configRead32(kIOPCIConfigVendorID) == 0xFFFFFFFF) return;
	if (r.pcieCap) {
		r.lnkCap = d->configRead32(r.pcieCap + 0x0C);
		r.lnkCtl = d->configRead16(r.pcieCap + 0x10);
		r.devCap2 = d->configRead32(r.pcieCap + 0x24);
		r.devCtl2 = d->configRead16(r.pcieCap + 0x28);
	}
	if (r.l1ssCap) {
		r.l1ssCapReg = d->configRead32(r.l1ssCap + 4);
		r.l1ssCtl1 = d->configRead32(r.l1ssCap + 8);
		r.l1ssCtl2 = d->configRead32(r.l1ssCap + 0x0C);
	}
	if (r.ltrCap) r.ltrMax = d->configRead32(r.ltrCap + 4);
	r.valid = true;
}

void S0ixStandby::setupPciDump()
{
	if ((!pciDump && !l12Enabled) || pciScanned) return;
	pciScanned = true;
	OSDictionary *match = serviceMatching("IOPCIDevice");
	OSIterator *it = match ? getMatchingServices(match) : nullptr;
	OSSafeReleaseNULL(match);
	if (!it) return;
	while (OSObject *o = it->getNextObject()) {
		if (pciCount >= kMaxPci) break;
		IOPCIDevice *dev = OSDynamicCast(IOPCIDevice, o);
		if (!dev) continue;
		uint32_t id = dev->configRead32(kIOPCIConfigVendorID);
		if (id == 0xFFFFFFFF) continue;
		UInt8 pcie = 0, pmc = 0;
		if (!dev->findPCICapability(kIOPCIPCIExpressCapability, &pcie)) pcie = 0;
		if (!dev->findPCICapability(kIOPCIPowerManagementCapability, &pmc)) pmc = 0;
		// PCI Express functions, plus PCI functions with power management
		// (e.g. the TCSS xHCI / Thunderbolt DMA at 00:0d.x have no PCIe capability).
		if (!pcie && !pmc) continue;
		PciRec &r = pci[pciCount++];
		dev->retain();
		r.dev = dev;
		r.vid = (uint16_t)id; r.did = (uint16_t)(id >> 16);
		r.bus = dev->getBusNumber(); r.slot = dev->getDeviceNumber(); r.fn = dev->getFunctionNumber();
		r.pcieCap = pcie;
		r.pmCap = pmc;
		r.portType = pcie ? (uint8_t)((dev->configRead16(pcie + 2) >> 4) & 0xF) : 0xFF;
		r.l1ssCap = r.ltrCap = 0;
		if (pcie) {
			IOByteCount off = 0;
			r.l1ssCap = dev->extendedFindPCICapability((UInt32)kIOPCIExpressL1PMSubstatesCapability, &off) ? (uint16_t)off : 0;
			off = 0;
			r.ltrCap = dev->extendedFindPCICapability((UInt32)kIOPCIExpressLatencyTolerenceReportingCapability, &off) ? (uint16_t)off : 0;
		}
		r.client = dev->getClient() != nullptr;
	}
	it->release();
	for (uint32_t k = 0; k < pciCount; k++) pciCapture(pci[k]);
	if (pciDump) publishPci("PCIe link PM (awake)", false);
	setupSata();
	if (l12Enabled) l12Setup();
}

// L1 PM Substates Control 2: T_POWER_ON scale bits 1:0 (2/10/100 us), value bits 7:3.
static uint32_t l12TPowerOnCtl2Us(uint32_t ctl2)
{
	static const uint32_t kScaleUs[4] = { 2, 10, 100, 0 };
	return kScaleUs[ctl2 & 3] * ((ctl2 >> 3) & 0x1F);
}

// One line per function: what lspci -vvv shows as LnkCtl / DevCtl2 / L1SubCtl1.
size_t S0ixStandby::pciFormat(const PciRec &r, bool atSleep, char *out, size_t cap)
{
	size_t n = 0;
	static const char *const kAspm[4] = { "off", "L0s", "L1", "L0s+L1" };
	uint16_t pmcsr = atSleep ? r.pmSleep : r.pmcsr;
	uint16_t lnk = atSleep ? r.lnkCtlSleep : r.lnkCtl;
	uint32_t c1 = atSleep ? r.l1ssCtl1Sleep : r.l1ssCtl1;
	uint32_t c2 = atSleep ? r.l1ssCtl2Sleep : r.l1ssCtl2;
	char dstate[4] = { 'D', '?', 0, 0 };
	if (pmcsr != 0xFFFF) dstate[1] = (char)('0' + (pmcsr & 3));
	if (!r.pcieCap) {   // conventional PCI function (no link): power state only
		snCat(out, cap, n, snprintf(out + n, cap - n, "%02x:%02x.%x %04x:%04x (integrated%s) %s",
		      r.bus, r.slot, r.fn, r.vid, r.did, r.client ? "" : ", no driver", dstate));
		return n;
	}
	snCat(out, cap, n, snprintf(out + n, cap - n, "%02x:%02x.%x %04x:%04x%s %s, ASPM %s, CLKREQ %s",
	      r.bus, r.slot, r.fn, r.vid, r.did,
	      r.portType == 4 ? " (root port)" : r.portType == 9 ? (r.client ? " (integrated)" : " (integrated, no driver)")
	                       : r.client ? "" : " (no driver)",
	      dstate, kAspm[lnk & 3], (lnk & (1u << 8)) ? "on" : "off"));
	if (r.portType == 9) return n;   // root-complex integrated: no link, nothing more to show
	if (r.devCap2 & (1u << 11))
		snCat(out, cap, n, snprintf(out + n, cap - n, ", LTR %s", (r.devCtl2 & (1u << 10)) ? "on" : "off"));
	if (r.l1ssCap) {
		snCat(out, cap, n, snprintf(out + n, cap - n,
		      ", L1SS cap 0x%08x ctl1 0x%08x [ASPM L1.1 %s L1.2 %s, PCI-PM L1.1 %s L1.2 %s] ctl2 0x%08x [T_POWER_ON %u us]",
		      r.l1ssCapReg, c1, (c1 & 8) ? "on" : "off", (c1 & 4) ? "on" : "off",
		      (c1 & 2) ? "on" : "off", (c1 & 1) ? "on" : "off", c2, l12TPowerOnCtl2Us(c2)));
	}
	if (r.ltrCap)
		snCat(out, cap, n, snprintf(out + n, cap - n, ", LTR max snoop 0x%04x no-snoop 0x%04x",
		      r.ltrMax & 0xFFFF, r.ltrMax >> 16));
	return n;
}

void S0ixStandby::publishPci(const char *key, bool atSleep)
{
	OSArray *arr = OSArray::withCapacity(pciCount ? pciCount : 1);
	if (!arr) return;
	char line[384];
	for (uint32_t k = 0; k < pciCount; k++) {
		const PciRec &r = pci[k];
		if (atSleep && r.sleepSkipped) {
			snprintf(line, sizeof(line), "%02x:%02x.%x %04x:%04x: not read at sleep (behind a PCIe link: "
			         "a read can keep the link awake; s0ixpcidumpmask=15 reads it)", r.bus, r.slot, r.fn, r.vid, r.did);
			if (OSString *s = OSString::withCString(line)) { arr->setObject(s); s->release(); }
			continue;
		}
		if (atSleep ? !r.sleepValid : !r.valid) continue;
		pciFormat(r, atSleep, line, sizeof(line));
		if (OSString *s = OSString::withCString(line)) { arr->setObject(s); s->release(); }
	}
	setProperty(key, arr);
	arr->release();
}

// Sleep action: after d3Enter / LAN / SOL, i.e. the state the halt will see.
void S0ixStandby::pciSleep()
{
	for (uint32_t k = 0; k < pciCount; k++) {
		PciRec &r = pci[k];
		r.sleepValid = false;
		r.sleepSkipped = false;
		if (!r.dev) continue;
		// A config read to a function behind a PCIe link brings the link out of
		// L1 / L1.2 at the sleep action, and on some platforms it doesn't go back:
		// ThinkPad E16 Gen 3, both NVMe root ports with L1.2 -> package PC3 99 %,
		// SLP_S0 0 (#14). Bus 0 has no link to wake. Bit 8 reads them anyway.
		if (r.bus != 0 && !(pciDumpMask & 8)) { r.sleepSkipped = true; continue; }
		r.pmSleep = r.pmCap ? r.dev->configRead16(r.pmCap + 4) : 0xFFFF;
		r.lnkCtlSleep = r.pcieCap ? r.dev->configRead16(r.pcieCap + 0x10) : 0;
		r.l1ssCtl1Sleep = r.l1ssCap ? r.dev->configRead32(r.l1ssCap + 8) : 0;
		r.l1ssCtl2Sleep = r.l1ssCap ? r.dev->configRead32(r.l1ssCap + 0x0C) : 0;   // #9: was the awake value
		r.sleepValid = true;
	}
}

// ---------------------------------------------------------------------------
// PMC per-IP LTR (read at the quiesce action) and s0ixltrignore
// ---------------------------------------------------------------------------
// The LTR registers live in the same 4 KB PMC page as the SLP_S0 counter
// when that counter is PWRM+0x193C (TGL / ADL-P / RPL-P). Names and order
// follow Linux intel_pmc_core cnp_ltr_show_map (TGL) / adl_ltr_show_map
// (ADL, RPL); the index in that list is also the LTR_IGNORE bit.

struct LtrName { const char *name; uint16_t off; };
static const LtrName kLtrTgl[] = {
	{"SOUTHPORT_A", 0x1B60}, {"SOUTHPORT_B", 0x1B64}, {"SATA", 0x1B68}, {"GIGABIT_ETHERNET", 0x1B6C},
	{"XHCI", 0x1B70}, {"Reserved", 0x1B74}, {"ME", 0x1B78}, {"EVA", 0x1B7C}, {"SOUTHPORT_C", 0x1B80},
	{"HD_AUDIO", 0x1B84}, {"CNV", 0x1BF0}, {"LPSS", 0x1B8C}, {"SOUTHPORT_D", 0x1B94},
	{"SOUTHPORT_E", 0x1B98}, {"CAMERA", 0x1B90}, {"ESPI", 0x1B9C}, {"SCC", 0x1BA0}, {"ISH", 0x1BA4},
	{"UFSX2", 0x1BF8}, {"EMMC", 0x1BF4}, {"WIGIG", 0x1BFC}, {"THC0", 0x1C04}, {"THC1", 0x1C08},
};
static const LtrName kLtrAdl[] = {
	{"SOUTHPORT_A", 0x1B60}, {"SOUTHPORT_B", 0x1B64}, {"SATA", 0x1B68}, {"GIGABIT_ETHERNET", 0x1B6C},
	{"XHCI", 0x1B70}, {"SOUTHPORT_F", 0x1C00}, {"ME", 0x1B78}, {"SATA1", 0x1B7C}, {"SOUTHPORT_C", 0x1B80},
	{"HD_AUDIO", 0x1B84}, {"CNV", 0x1BF0}, {"LPSS", 0x1B8C}, {"SOUTHPORT_D", 0x1B94},
	{"SOUTHPORT_E", 0x1B98}, {"SATA2", 0x1B90}, {"ESPI", 0x1B9C}, {"SCC", 0x1BA0}, {"ISH", 0x1BA4},
	{"UFSX2", 0x1BF8}, {"EMMC", 0x1BF4}, {"WIGIG", 0x1BFC}, {"THC0", 0x1C04}, {"THC1", 0x1C08},
	{"SOUTHPORT_G", 0x1B74},
};
// HP sleep plan: Meteor Lake / Arrow Lake-H SoC-M PMC (Linux mtl.c mtl_socm_ltr_show_map; same registers as ADL
// plus ESE and the IOE PMC). Index = LTR_IGNORE bit.
static const LtrName kLtrMtl[] = {
	{"SOUTHPORT_A", 0x1B60}, {"SOUTHPORT_B", 0x1B64}, {"SATA", 0x1B68}, {"GIGABIT_ETHERNET", 0x1B6C},
	{"XHCI", 0x1B70}, {"SOUTHPORT_F", 0x1C00}, {"ME", 0x1B78}, {"SATA1", 0x1B7C}, {"SOUTHPORT_C", 0x1B80},
	{"HD_AUDIO", 0x1B84}, {"CNV", 0x1BF0}, {"LPSS", 0x1B8C}, {"SOUTHPORT_D", 0x1B94},
	{"SOUTHPORT_E", 0x1B98}, {"SATA2", 0x1B90}, {"ESPI", 0x1B9C}, {"SCC", 0x1BA0}, {"ISH", 0x1BA4},
	{"UFSX2", 0x1BF8}, {"EMMC", 0x1BF4}, {"WIGIG", 0x1BFC}, {"THC0", 0x1C04}, {"THC1", 0x1C08},
	{"SOUTHPORT_G", 0x1B74}, {"ESE", 0x1BAC}, {"IOE_PMC", 0x1C0C},
};
static const uint32_t kLtrIgnoreOff = 0x1B0C, kLtrCurPlt = 0x1B50, kLtrAggr = 0x1B54;
static const uint32_t kLtrFirst = 0x1B00, kLtrWords = (0x1C10 - 0x1B00) / 4;

static const LtrName *ltrMap(uint32_t model, uint32_t &count)
{
	if (model == 0x8C || model == 0x8D) { count = sizeof(kLtrTgl) / sizeof(kLtrTgl[0]); return kLtrTgl; }
	if (model == 0x9A || model == 0xBA) { count = sizeof(kLtrAdl) / sizeof(kLtrAdl[0]); return kLtrAdl; }
	if (model == 0xAA || model == 0xAC || model == 0xC5) { count = sizeof(kLtrMtl) / sizeof(kLtrMtl[0]); return kLtrMtl; }
	count = 0;
	return nullptr;
}

bool S0ixStandby::ltrPageOk() const
{
	uint32_t c = 0;
	return counterPage && (counterAddr & 0xFFFu) == 0x93Cu && ltrMap(cpuModel, c) != nullptr;
}

// Quiesce action (interrupts off): MMIO reads only.
void S0ixStandby::ltrCaptureHalt()
{
	ltrHaltValid = false;
	if (!pciDump || !(pciDumpMask & 2) || !ltrPageOk()) return;
	for (uint32_t i = 0; i < kLtrWords; i++) ltrAtHalt[i] = counterPage[(kLtrFirst - 0x1000u) / 4u + i];
	ltrHaltValid = true;
}

static void ltrDecode(uint32_t v, char *out, size_t cap)
{
	auto one = [](uint32_t h, char *o, size_t c) {
		uint32_t val = h & 0x3FF, scale = (h >> 10) & 7;
		uint64_t ns = val;
		for (uint32_t i = 0; i < scale && i < 6; i++) ns *= 32;
		if (scale > 5) { snprintf(o, c, "invalid scale"); return; }
		if (ns >= 1000000) snprintf(o, c, "%llu.%03llu ms%s", ns / 1000000, (ns / 1000) % 1000, (h & 0x8000) ? " req" : "");
		else snprintf(o, c, "%llu us%s", ns / 1000, (h & 0x8000) ? " req" : "");
	};
	char a[32], b[32];
	one(v & 0xFFFF, a, sizeof(a));
	one(v >> 16, b, sizeof(b));
	snprintf(out, cap, "snoop %s, no-snoop %s", a, b);
}

void S0ixStandby::publishLtr()
{
	if (!ltrHaltValid) return;
	uint32_t count = 0;
	const LtrName *map = ltrMap(cpuModel, count);
	if (!map) return;
	OSArray *arr = OSArray::withCapacity(count + 3);
	if (!arr) return;
	char line[160], dec[96];
	auto at = [this](uint32_t off) { return ltrAtHalt[(off - kLtrFirst) / 4u]; };
	uint32_t ign = at(kLtrIgnoreOff);
	snprintf(line, sizeof(line), "LTR_IGNORE 0x%08x", ign);
	if (OSString *s = OSString::withCString(line)) { arr->setObject(s); s->release(); }
	// Raw only: these two don't use the per-IP LTR encoding throughout.
	snprintf(line, sizeof(line), "CURRENT_PLATFORM 0x%08x, AGGREGATED_SYSTEM 0x%08x (raw)", at(kLtrCurPlt), at(kLtrAggr));
	if (OSString *s = OSString::withCString(line)) { arr->setObject(s); s->release(); }
	for (uint32_t i = 0; i < count; i++) {
		uint32_t v = at(map[i].off);
		if (!(v & 0x80008000u)) continue;   // only IPs with an active requirement
		ltrDecode(v, dec, sizeof(dec));
		snprintf(line, sizeof(line), "%u %s 0x%08x: %s%s", i, map[i].name, v, dec,
		         (ign >> i) & 1 ? " (ignored)" : "");
		if (OSString *s = OSString::withCString(line)) { arr->setObject(s); s->release(); }
	}
	setProperty("PMC LTR at halt (IPs with a requirement)", arr);
	arr->release();
}

void S0ixStandby::setupLtrIgnore()
{
	if (!ltrIgnoreMask) return;
	char buf[200];
	if (!ltrPageOk()) {
		setProperty("LTR ignore", "s0ixltrignore set, but no PMC LTR map for this CPU (TGL/ADL/RPL only)");
		ltrIgnoreMask = 0;
		return;
	}
	uint32_t count = 0;
	const LtrName *map = ltrMap(cpuModel, count);
	ltrIgnoreMask &= (1u << count) - 1u;
	size_t n = 0;
	n += (size_t)snprintf(buf, sizeof(buf), "0x%x for the Deep Idle halt:", ltrIgnoreMask);
	for (uint32_t i = 0; i < count && n + 1 < sizeof(buf); i++)
		if ((ltrIgnoreMask >> i) & 1) snCat(buf, sizeof(buf), n, snprintf(buf + n, sizeof(buf) - n, " %s", map[i].name));
	setProperty("LTR ignore", buf);
	LOG("LTR ignore %s", buf);
	// Writable mapping of the same PMC page (the meter's mapping is read-only by intent).
	uint64_t page = counterAddr & ~0xFFFULL;
	if (IOMemoryDescriptor *md = IOMemoryDescriptor::withPhysicalAddress(page, 0x1000, kIODirectionInOut)) {
		ltrWMap = md->map(kIOMapInhibitCache);
		md->release();
	}
	if (!ltrWMap) { setProperty("LTR ignore", "PMC page not mappable"); ltrIgnoreMask = 0; }
}

void S0ixStandby::ltrIgnoreSleep()
{
	ltrIgnoreSet = false;
	if (!ltrIgnoreMask || !ltrWMap) return;
	volatile uint32_t *r = reinterpret_cast<volatile uint32_t *>(ltrWMap->getVirtualAddress() + (kLtrIgnoreOff & 0xFFF));
	ltrIgnoreSaved = *r;
	*r = ltrIgnoreSaved | ltrIgnoreMask;
	ltrIgnoreHalt = *r;
	ltrIgnoreSet = true;
}

void S0ixStandby::ltrIgnoreWake()
{
	if (!ltrIgnoreSet || !ltrWMap) return;
	volatile uint32_t *r = reinterpret_cast<volatile uint32_t *>(ltrWMap->getVirtualAddress() + (kLtrIgnoreOff & 0xFFF));
	*r = ltrIgnoreSaved;
	ltrIgnoreSet = false;
	ltrIgnoreDone = true;
}

// ---------------------------------------------------------------------------
// -s0ixlans0ix: e1000e S0ix entry / exit flow for the PCH I219
// ---------------------------------------------------------------------------
// Register offsets and bits: Linux drivers/net/ethernet/intel/e1000e
// (regs.h, defines.h, ich8lan.h, netdev.c). The flow runs with the function
// briefly in D0 (No_Soft_Reset keeps the driver's setup) and the PHY reached
// through MDIC under the software semaphore (EXTCNF_CTRL.SWFLAG).

enum : uint32_t {
	kE1kCtrlExt = 0x00018, kE1kMdic = 0x00020, kE1kFextnvm = 0x00028, kE1kFextnvm5 = 0x00014,
	kE1kFextnvm6 = 0x00010, kE1kFextnvm7 = 0x000E4, kE1kFextnvm8 = 0x05BB0, kE1kFextnvm9 = 0x05BB4,
	kE1kFextnvm12 = 0x05BC0, kE1kDpgfr = 0x00FAC, kE1kExtcnf = 0x00F00, kE1kFwsm = 0x05B54,
	kE1kExfwsm = 0x05B58, kE1kH2me = 0x05B50,
	kE1kTdfh = 0x03410, kE1kTdft = 0x03418, kE1kTdfhs = 0x03420, kE1kTdfts = 0x03428, kE1kTdfpc = 0x03430,
	kE1kRdfh = 0x02410, kE1kRdft = 0x02418, kE1kRdfhs = 0x02420, kE1kRdfts = 0x02428, kE1kRdfpc = 0x02430,
};
static const uint32_t kE1kFwValid = 0x8000, kE1kStartDpg = 1, kE1kExitDpg = 2, kE1kDpgExitDone = 1;
static const uint32_t kE1kH2meUlp = 0x800, kE1kH2meEnforce = 0x1000, kE1kFwsmUlpDone = 0x400;
static const uint32_t kE1kSwflag = 0x20, kE1kGatePhyCfg = 0x80;
static const uint32_t kE1kForceSmbus = 0x800, kE1kDmaDynClk = 0x80000;
// -s0ixlanphyreach (Linux e1000_init_phy_workarounds_pchlan / e1000_toggle_lanphypc_pch_lpt)
static const uint32_t kE1kCtrl = 0x00000, kE1kFextnvm3 = 0x0003C;
static const uint32_t kCtrlLanphypcOverride = 0x00010000, kCtrlLanphypcValue = 0x00020000;
static const uint32_t kCtrlExtLpcd = 0x00000004, kFwsmRspciphy = 0x00000040;
static const uint32_t kFextnvm3PhyCfgMask = 0x0C000000, kFextnvm3PhyCfg50ms = 0x08000000;
static const uint32_t kMdicRdy = 0x10000000, kMdicErr = 0x40000000, kMdicWr = 0x04000000, kMdicRd = 0x08000000;
// PHY registers as (page, reg): HV_PM_CTRL 770/17, I217_CGFREG 772/29,
// CV_SMB_CTRL 769/23, I82579_DFT_CTRL 769/20. Pages >= 768 are on PHY address 1.
static const uint16_t kPhyPmCtrl[2] = {770, 17}, kPhyCgf[2] = {772, 29}, kPhySmb[2] = {769, 23}, kPhyDft[2] = {769, 20};
static const uint16_t kPmCtrlK1ClkReq = 0x200, kSmbForce = 0x0001;

// MAC type by device ID (Linux netdev.c e1000_pci_tbl): 0 = not a CNP+ I219
// (no S0ix flow), 1 = CNP/ICP/CMP/TGP (driver flow), 2 = ADP/RPL/MTP/LNP/ARL/PTP/NVL
// (ME flow when the firmware is valid).
uint8_t s0ixI219Gen(uint16_t did)
{
	static const uint16_t kCnp[] = { 0x15BD, 0x15BE, 0x15BB, 0x15BC, 0x15DF, 0x15E0, 0x15E1, 0x15E2,
		0x0D4E, 0x0D4F, 0x0D4C, 0x0D4D, 0x15FB, 0x15FC, 0x15F9, 0x15FA, 0x15F4, 0x15F5 };
	static const uint16_t kAdp[] = { 0x0DC5, 0x0DC6, 0x1A1E, 0x1A1F, 0x1A1C, 0x1A1D, 0x0DC7, 0x0DC8,
		0x550C, 0x550D, 0x550A, 0x550B, 0x550E, 0x550F, 0x5510, 0x5511, 0x57A0, 0x57A1,
		0x57B3, 0x57B4, 0x57B7, 0x57B8, 0x57B9, 0x57BA };
	for (uint16_t d : kCnp) if (d == did) return 1;
	for (uint16_t d : kAdp) if (d == did) return 2;
	return 0;
}

static inline uint32_t e1kR(volatile uint32_t *m, uint32_t off) { return m[off / 4]; }
static inline void e1kW(volatile uint32_t *m, uint32_t off, uint32_t v) { m[off / 4] = v; (void)m[0x8 / 4]; }

static uint32_t e1kMdicLast;      // last MDIC value read back (diagnostics, #14)

static bool e1kMdic(volatile uint32_t *m, uint32_t reg, bool write, uint16_t &val)
{
	uint32_t cmd = (reg << 16) | (1u << 21) | (write ? (kMdicWr | val) : kMdicRd);
	e1kW(m, kE1kMdic, cmd);
	for (uint32_t i = 0; i < 1920; i++) {           // 1920 x 50 us, as e1000e (GEN_POLL_TIMEOUT x 3)
		IODelay(50);
		uint32_t r = e1kR(m, kE1kMdic);
		e1kMdicLast = r;
		if (r & kMdicRdy) {
			if ((r & kMdicErr) || ((r >> 16) & 0x1F) != reg) return false;
			if (!write) val = (uint16_t)r;
			return true;
		}
	}
	return false;
}

static bool e1kPhy(volatile uint32_t *m, const uint16_t pr[2], bool write, uint16_t &val)
{
	uint16_t page = (uint16_t)(pr[0] << 5);
	if (!e1kMdic(m, 0x1F, true, page)) return false;       // IGP page select
	return e1kMdic(m, pr[1], write, val);
}

static bool e1kSwflag(volatile uint32_t *m, bool take)
{
	uint32_t v = e1kR(m, kE1kExtcnf);
	if (!take) { e1kW(m, kE1kExtcnf, v & ~kE1kSwflag); return true; }
	for (uint32_t t = 0; t < 100 && (v & kE1kSwflag); t++) { IODelay(1000); v = e1kR(m, kE1kExtcnf); }
	if (v & kE1kSwflag) return false;
	e1kW(m, kE1kExtcnf, v | kE1kSwflag);
	for (uint32_t t = 0; t < 100; t++) {
		if (e1kR(m, kE1kExtcnf) & kE1kSwflag) return true;
		IODelay(1000);
	}
	e1kW(m, kE1kExtcnf, e1kR(m, kE1kExtcnf) & ~kE1kSwflag);
	return false;
}

static inline void e1kSet(volatile uint32_t *m, uint32_t off, uint32_t set, uint32_t clr)
{
	e1kW(m, off, (e1kR(m, off) | set) & ~clr);
}

// -s0ixlanphyreach (#14, #7): the firmware can leave the MAC-PHY link in
// SMBus mode (or the PHY in ULP), so that no MDIC access answers, before any
// driver ran. e1000e makes the PHY reachable at probe
// (e1000_init_phy_workarounds_pchlan): try with the MAC forced to SMBus, then,
// unless the ME blocks PHY resets (FWSM.RSPCIPHY clear), toggle LANPHYPC
// (power-cycles the PHY into PCIe mode) and try again with and without SMBus
// forced; without valid ME firmware, unforce SMBus in PHY and MAC once it
// answers. Called with SWFLAG held. Writes what it did into `what`.
static bool e1kReachPhy(volatile uint32_t *m, char *what, size_t cap)
{
	uint16_t v = 0;
	auto ok = [&]() { return e1kPhy(m, kPhyPmCtrl, false, v) && v != 0xFFFF; };
	if (ok()) { snprintf(what, cap, "answered"); return true; }
	const bool fw = e1kR(m, kE1kFwsm) & kE1kFwValid;
	bool reached = false;
	const char *how = "";
	e1kSet(m, kE1kCtrlExt, kE1kForceSmbus, 0);
	IOSleep(50);
	if (ok()) { reached = true; how = "with SMBus forced"; }
	if (!reached) {
		if (!(e1kR(m, kE1kFwsm) & kFwsmRspciphy)) {
			e1kSet(m, kE1kCtrlExt, 0, kE1kForceSmbus);
			snprintf(what, cap, "not answering; LANPHYPC toggle blocked by the ME (FWSM 0x%08x)", e1kR(m, kE1kFwsm));
			return false;
		}
		uint32_t r = e1kR(m, kE1kFextnvm3);
		e1kW(m, kE1kFextnvm3, (r & ~kFextnvm3PhyCfgMask) | kFextnvm3PhyCfg50ms);
		r = e1kR(m, kE1kCtrl);
		e1kW(m, kE1kCtrl, (r | kCtrlLanphypcOverride) & ~kCtrlLanphypcValue);
		IODelay(20);
		e1kW(m, kE1kCtrl, e1kR(m, kE1kCtrl) & ~kCtrlLanphypcOverride);
		for (int i = 0; i <= 20 && !(e1kR(m, kE1kCtrlExt) & kCtrlExtLpcd); i++) IOSleep(5);
		IOSleep(30);
		if (ok()) { reached = true; how = "after a LANPHYPC toggle"; }
		else {
			e1kSet(m, kE1kCtrlExt, 0, kE1kForceSmbus);
			if (ok()) { reached = true; how = "after a LANPHYPC toggle, SMBus unforced"; }
		}
	}
	if (reached && !fw) {
		// e1000_phy_is_accessible_pchlan(): unforce SMBus in PHY, then MAC.
		uint16_t s = 0;
		if (e1kPhy(m, kPhySmb, false, s)) { s &= ~kSmbForce; (void)e1kPhy(m, kPhySmb, true, s); }
		e1kSet(m, kE1kCtrlExt, 0, kE1kForceSmbus);
		reached = ok();
	} else if (!reached) {
		e1kSet(m, kE1kCtrlExt, 0, kE1kForceSmbus);
	}
	if (reached) snprintf(what, cap, "reached %s", how);
	else snprintf(what, cap, "still not answering after the LANPHYPC toggle (MDIC 0x%08x)", e1kMdicLast);
	return reached;
}

// e1000e_s0ix_entry/exit_flow: the PHY's SMBus force (CV_SMB_CTRL bit 0)
// moves the PHY's management interface to SMBus at once, so the MDIC write
// that sets or clears it may not complete on the old path (#14, 0.9.1).
// Linux ignores that write's status and sets CTRL_EXT.FORCE_SMBUS to match
// right after. Same here, then a read back on the new path tells whether the
// PHY took it.
static bool e1kSmbSet(volatile uint32_t *m, uint16_t val)
{
	const bool force = val & kSmbForce;
	uint16_t v = val;
	(void)e1kPhy(m, kPhySmb, true, v);
	e1kSet(m, kE1kCtrlExt, force ? kE1kForceSmbus : 0, force ? 0 : kE1kForceSmbus);
	IODelay(100);
	uint16_t r = 0;
	return e1kPhy(m, kPhySmb, false, r) && r != 0xFFFF && ((r & kSmbForce) != 0) == force;
}

// e1000e_s0ix_entry_flow(). Returns a short note. If the PHY part fails the
// whole entry is skipped (l.s0ixSkipped): the MAC part alone kept the package
// at PC8 instead of PC10 on an I219-V (#14).
//
// 0.6.18 (#14): all four PHY registers are read before anything is written, so
// an unreachable PHY changes nothing; their values are kept, and if a write
// then fails, those exact values are written back (three tries, 10 ms apart)
// before giving up. On the I219-V of #14 the PHY stopped answering right after
// the K1 writes (PM_CTRL, CGFREG) and the old rollback could not reach it.
// -s0ixlansmbfirst: force SMBus (PHY, then MAC) before the K1 writes instead.
const char *S0ixStandby::i219Entry(LanDev &l)
{
	volatile uint32_t *m = l.reg;
	l.s0ixSkipped = false;
	l.s0ixMe = l.i219Gen == 2 && (e1kR(m, kE1kFwsm) & kE1kFwValid);
	const char *note = "S0ix entry done";
	l.ulpReq = false;
	if (l.s0ixMe) {
		// -s0ixlanulp (#9): Linux __e1000_shutdown() -> e1000_enable_ulp_lpt_lp()
		// runs before the S0ix entry flow; with valid ME firmware it is only the
		// H2ME request (ULP + enforce settings), the ME configures the PHY.
		if (lanUlp) { e1kSet(m, kE1kH2me, kE1kH2meUlp | kE1kH2meEnforce, 0); l.ulpReq = true; }
		e1kSet(m, kE1kH2me, kE1kStartDpg, kE1kExitDpg);
		note = "S0ix entry done (ME)";
		if (l.ulpReq) {
			// Linux doesn't wait here; poll up to 200 ms only to report it. The ME
			// can take longer (#9: not set at 200 ms, yet ULP was in effect).
			uint32_t i = 0;
			while (!(e1kR(m, kE1kFwsm) & kE1kFwsmUlpDone) && i < 20) { IODelay(10000); i++; }
			const uint32_t fwsm = e1kR(m, kE1kFwsm);
			if (fwsm & kE1kFwsmUlpDone)
				snprintf(l.s0ixDiag, sizeof(l.s0ixDiag), "S0ix entry done (ME, ULP configured after %u ms; FWSM 0x%08x, H2ME 0x%08x)",
				         i * 10, fwsm, e1kR(m, kE1kH2me));
			else
				snprintf(l.s0ixDiag, sizeof(l.s0ixDiag), "S0ix entry done (ME, ULP requested, not yet confirmed at 200 ms; FWSM 0x%08x, H2ME 0x%08x)",
				         fwsm, e1kR(m, kE1kH2me));
			note = l.s0ixDiag;
		}
	} else {
		enum { kPm, kCgf, kSmb, kDft, kRegs };
		static const uint16_t *const kReg[kRegs] = { kPhyPmCtrl, kPhyCgf, kPhySmb, kPhyDft };
		static const char *const kName[kRegs] = { "PM_CTRL", "CGFREG", "SMB_CTRL", "DFT_CTRL" };
		const uint32_t extcnf0 = e1kR(m, kE1kExtcnf);
		e1kMdicLast = 0;
		uint16_t orig[kRegs] = {}, want[kRegs] = {};
		bool written[kRegs] = {};
		int failAt = -1; bool failWrite = false, macSmb = false;
		const char *rollback = "";
		bool phyOk = e1kSwflag(m, true);
		char reach[112] = "";
		bool reachFailed = false;
		if (phyOk && lanPhyReach && !e1kReachPhy(m, reach, sizeof(reach))) { phyOk = false; reachFailed = true; }
		if (phyOk) {
			for (int i = 0; i < kRegs && phyOk; i++)
				if (!e1kPhy(m, kReg[i], false, orig[i])) { phyOk = false; failAt = i; }
			if (phyOk) {
				want[kPm]  = (uint16_t)((orig[kPm] & ~kPmCtrlK1ClkReq) | (1u << 10));
				want[kCgf] = (uint16_t)(orig[kCgf] | (1u << 5));
				want[kSmb] = (uint16_t)(orig[kSmb] | kSmbForce);
				want[kDft] = (uint16_t)(orig[kDft] | (1u << 0) | (1u << 7) | (1u << 8) | (1u << 9));
				static const int kLinux[kRegs] = { kPm, kCgf, kSmb, kDft };
				static const int kSmbFirst[kRegs] = { kSmb, kPm, kCgf, kDft };
				const int *order = lanSmbFirst ? kSmbFirst : kLinux;
				for (int k = 0; k < kRegs && phyOk; k++) {
					int i = order[k];
					uint16_t v = want[i];
					if (i == kSmb) {
						// The PHY may switch to SMBus before the write completes:
						// count it as written, force the MAC too, then read back.
						written[i] = true; macSmb = true;
						if (!e1kSmbSet(m, v)) { phyOk = false; failAt = i; failWrite = true; break; }
						continue;
					}
					if (!e1kPhy(m, kReg[i], true, v)) { phyOk = false; failAt = i; failWrite = true; break; }
					written[i] = true;
				}
				if (!phyOk && failWrite) {
					// Put back exactly what was there, newest first, the MAC side
					// of the SMBus force following the PHY's.
					bool back = false;
					for (int t = 0; t < 3 && !back; t++) {
						if (t) IODelay(10000);
						if (written[kSmb]) e1kSet(m, kE1kCtrlExt, kE1kForceSmbus, 0);
						back = true;
						for (int k = kRegs - 1; k >= 0; k--) {
							int i = order[k];
							if (!written[i]) continue;
							uint16_t v = orig[i];
							bool ok = i == kSmb ? e1kSmbSet(m, v) : e1kPhy(m, kReg[i], true, v);
							if (ok) written[i] = false; else back = false;
						}
					}
					rollback = back ? ", PHY rolled back" : ", PHY rollback FAILED";
				}
			}
			// Unforce the MAC only if the PHY is unforced too, so the two stay matched.
			if (!phyOk && macSmb && !written[kSmb]) e1kSet(m, kE1kCtrlExt, 0, kE1kForceSmbus);
			e1kSwflag(m, false);
		}
		l.s0ixPhyOk = phyOk;
		for (int i = 0; i < kRegs; i++) l.s0ixPhyOrig[i] = orig[i];
		if (!phyOk) {
			// CTRL bits 16/17: LANPHYPC override/value (PHY power switch).
			// STATUS bit 10 (PHYRA): a PHY reset happened that no driver has acknowledged.
			char what[24];
			if (reachFailed) snprintf(what, sizeof(what), "PHY reach");
			else if (failAt < 0) snprintf(what, sizeof(what), "SWFLAG not granted");
			else snprintf(what, sizeof(what), "%s %s", kName[failAt], failWrite ? "write" : "read");
			snprintf(l.s0ixDiag, sizeof(l.s0ixDiag),
			         "S0ix entry skipped: PHY not reachable (%s%s%s%s; MDIC 0x%08x, EXTCNF 0x%08x, FWSM 0x%08x, CTRL 0x%08x, STATUS 0x%08x)",
			         what, rollback, reach[0] ? ": " : "", reach, e1kMdicLast, extcnf0, e1kR(m, kE1kFwsm), e1kR(m, 0x0), e1kR(m, 0x8));
			l.s0ixSkipped = true;
			return l.s0ixDiag;
		}
		if (lanUlp) note = "S0ix entry done (ULP not applied: only the ME path is implemented)";
		if (reach[0] == 'r') {                 // "reached …": it had to act
			snprintf(l.s0ixDiag, sizeof(l.s0ixDiag), "S0ix entry done (PHY %s; STATUS 0x%08x)", reach, e1kR(m, 0x8));
			note = l.s0ixDiag;
		}
		e1kSet(m, kE1kExtcnf, kE1kGatePhyCfg, 0);
		e1kSet(m, kE1kDpgfr, 1u << 2, 0);
		e1kSet(m, kE1kCtrlExt, kE1kDmaDynClk, 0);
	}
	e1kSet(m, kE1kFextnvm7, 1u << 22, 0);   // MAC dynamic power gating
	e1kSet(m, kE1kFextnvm12, 1u << 12, 0);  // no wake from DPG on clock request
	e1kSet(m, kE1kFextnvm9, 0, 1u << 28);   // ungate PGCB clock
	e1kSet(m, kE1kFextnvm6, 1u << 31, 0);   // K1 off -> mPHY power gating
	e1kSet(m, kE1kFextnvm8, 1u << 9, 0);    // mPHY gating at any link/speed
	e1kSet(m, kE1kFextnvm5, 1u << 7, 0);    // LANPHYPC on the PMC counter
	e1kSet(m, kE1kFextnvm7, 1u << 31, 1u << 0);   // time sync clock off
	e1kSet(m, kE1kCtrlExt, 1u << 3, 0);     // dynamic power gating enable
	static const uint32_t kFifo[] = { kE1kTdfh, kE1kTdft, kE1kTdfhs, kE1kTdfts, kE1kTdfpc,
	                                  kE1kRdfh, kE1kRdft, kE1kRdfhs, kE1kRdfts, kE1kRdfpc };
	for (uint32_t off : kFifo) if (e1kR(m, off)) e1kW(m, off, 0);
	return note;
}

// e1000e_s0ix_exit_flow(). The ME exit is polled for at most 500 ms here
// (Linux allows 2.5 s); lanLate() reports whether it finished.
const char *S0ixStandby::i219Exit(LanDev &l)
{
	volatile uint32_t *m = l.reg;
	const char *note = "S0ix exit done";
	if (l.s0ixMe) {
		e1kSet(m, kE1kFextnvm, 1u << 3, 0);
		e1kSet(m, kE1kH2me, kE1kExitDpg, kE1kStartDpg);
		uint32_t i = 0;
		while (!(e1kR(m, kE1kExfwsm) & kE1kDpgExitDone) && i++ < 50) IODelay(10000);
		note = (e1kR(m, kE1kExfwsm) & kE1kDpgExitDone) ? "S0ix exit done (ME)" : "S0ix exit: ME DPG exit not confirmed in 500 ms";
		if (l.ulpReq) {
			// e1000_disable_ulp_lpt_lp(force): no driver here re-inits the PHY, so
			// ask the ME to undo ULP and wait for ULP_CFG_DONE to clear (Linux
			// allows 2.5 s, 1 s here). Enforce is dropped only once it cleared.
			e1kSet(m, kE1kH2me, kE1kH2meEnforce, kE1kH2meUlp);
			uint32_t j = 0;
			while ((e1kR(m, kE1kFwsm) & kE1kFwsmUlpDone) && j < 100) { IODelay(10000); j++; }
			const uint32_t fwsm = e1kR(m, kE1kFwsm);
			const bool clr = !(fwsm & kE1kFwsmUlpDone);
			if (clr) e1kSet(m, kE1kH2me, 0, kE1kH2meEnforce);
			l.ulpReq = false;
			if (clr) snprintf(l.s0ixExitDiag, sizeof(l.s0ixExitDiag), "%s, ULP cleared after %u ms", note, j * 10);
			else snprintf(l.s0ixExitDiag, sizeof(l.s0ixExitDiag), "%s, ULP_CFG_DONE still set after 1 s (FWSM 0x%08x)", note, fwsm);
			note = l.s0ixExitDiag;
		}
	} else {
		e1kSet(m, kE1kDpgfr, 0, 1u << 2);
		e1kW(m, kE1kCtrlExt, e1kR(m, kE1kCtrlExt) & 0xFFF7FFFFu);
		e1kMacExit(m);
		IODelay(1000);
		if (l.s0ixPhyOk) {
			if (e1kSwflag(m, true)) {
				// The driver's own values from before the entry (0.6.18); Linux
				// writes fixed exit values instead (e1kPhyRestore).
				// Reverse of the entry order; while the SMBus force is on, the
				// MAC must be forced too, so the two change together (0.9.1:
				// unforcing the PHY first left CGFREG/PM_CTRL unreachable).
				static const uint16_t *const kReg[4] = { kPhyPmCtrl, kPhyCgf, kPhySmb, kPhyDft };
				static const int kLinux[4] = { 0, 1, 2, 3 }, kSmbFirst[4] = { 2, 0, 1, 3 };
				const int *order = lanSmbFirst ? kSmbFirst : kLinux;
				static const char *const kName[4] = { "PM_CTRL", "CGFREG", "SMB_CTRL", "DFT_CTRL" };
				bool ok = true;
				int bad = -1;
				for (int k = 3; k >= 0 && ok; k--) {
					const int i = order[k];
					uint16_t v = l.s0ixPhyOrig[i];
					ok = i == 2 ? e1kSmbSet(m, v) : e1kPhy(m, kReg[i], true, v);
					if (!ok) bad = i;
				}
				e1kSwflag(m, false);
				if (!ok) {
					snprintf(l.s0ixExitDiag, sizeof(l.s0ixExitDiag),
					         "S0ix exit: PHY write failed at %s (MDIC 0x%08x, CTRL_EXT 0x%08x, FWSM 0x%08x)",
					         kName[bad], e1kR(m, kE1kMdic), e1kR(m, kE1kCtrlExt), e1kR(m, kE1kFwsm));
					note = l.s0ixExitDiag;
				}
			} else {
				note = "S0ix exit: PHY semaphore busy";
			}
			// The MAC side of the SMBus force is ours to undo in any case.
			e1kSet(m, kE1kCtrlExt, 0, kE1kForceSmbus);
		}
	}
	if (l.s0ixMe) e1kMacExit(m);
	return note;
}

// The MAC side of the exit: dynamic and mPHY power gating off, K1 off undone,
// clocks back. On the driver path Linux does this before it touches the PHY:
// with the MAC's power gating still on, the PHY may not answer (0.10.1, #30).
void S0ixStandby::e1kMacExit(volatile uint32_t *m)
{
	e1kW(m, kE1kCtrlExt, e1kR(m, kE1kCtrlExt) & 0xFFFFFFF7u);   // dynamic power gating off
	e1kSet(m, kE1kFextnvm7, 1u << 0, 1u << 31);                  // time sync clock on
	e1kW(m, kE1kFextnvm7, e1kR(m, kE1kFextnvm7) & 0xFFBFFFFFu);  // MAC DPG off
	e1kSet(m, kE1kFextnvm8, 0, 1u << 9);
	e1kSet(m, kE1kFextnvm6, 0, 1u << 31);
	e1kSet(m, kE1kFextnvm9, 1u << 28, 0);
	e1kSet(m, kE1kFextnvm12, 0, 1u << 12);
	e1kW(m, kE1kFextnvm5, e1kR(m, kE1kFextnvm5) & 0xFFFFFF7Fu);
}

bool S0ixStandby::i219Eligible(const LanDev &l) const
{
	return lanS0ix && l.reg && l.vid == 0x8086 && l.bus == 0 && l.slot == 0x1F && l.fn == 6 &&
	       l.i219Gen != 0 && l.mapLen >= 0x5C00;
}

// ---------------------------------------------------------------------------
// -s0ixl12: PCI-PM L1.2 for the Deep Idle halt
// ---------------------------------------------------------------------------
// A link whose endpoint sits in D3hot stays in L1 with its reference clock
// request asserted unless L1 PM Substates are enabled; on a CPU or PCH root
// port that can hold the package in PC3 (vikenzo196, RPL-H NVMe: PC3 -> PC10).
// macOS doesn't program L1 PM Substates. For each root port with device 0 on
// its secondary bus, both ends supporting PCI-PM L1.2 and L1 PM Substates,
// and the endpoint's CLKREQ# enabled in LnkCtl (a sign the board routes it):
//   CMRT  = the larger Common_Mode_Restore_Time of the two ends (port only)
//   T_POWER_ON from the end with the longer time (both ends, Control 2)
//   LTR_L1.2_THRESHOLD = 2 us + 4 us + CMRT + T_POWER_ON, smallest scale that
//   fits 10 bits (Linux aspm_calc_l12_info(); before 0.6.4 T_POWER_ON was
//   left out)
// Applied (Control 2 then Control 1, port first) only when the endpoint is in
// D3hot; restored at wake. 0.6.5: every link follows Linux aspm.c order (ASPM
// L1 and the L1.2 enables off while fields change, read-modify-write of the
// fields only, enables and ASPM back upstream first).
//
// -s0ixclkpm (with -s0ixl12): macOS never sets LnkCtl "Enable Clock Power
// Management" (CLKREQ#), so the check above skips most links. With this
// option a link whose endpoint advertises Clock PM in LnkCap (bit 18) is
// admitted anyway, as Linux does (#9: the SM2268XT behind a CPU root port
// runs ClockPM+ under Linux and reaches S0ix). For those links only, at the
// sleep action: save LnkCtl of both ends, clear ASPM L1 on both (L1 PM
// Substates may only be enabled while ASPM L1 is disabled, PCIe r6.0 5.5.4),
// set Enable Clock PM on the endpoint, program Control 2 / Control 1, then
// put the ASPM bits back (port first). At wake: ASPM L1 off, Control 1 /
// Control 2 back, LnkCtl restored (endpoint first). Function 0 only.

static uint32_t l12TPowerOnUs(uint32_t cap)
{
	static const uint32_t kScaleUs[4] = { 2, 10, 100, 0 };
	return kScaleUs[(cap >> 16) & 3] * ((cap >> 19) & 0x1F);
}

void S0ixStandby::l12Setup()
{
	l12Count = 0;
	char buf[512]; size_t n = 0; buf[0] = 0;
	for (uint32_t i = 0; i < pciCount && l12Count < kMaxL12; i++) {
		PciRec &p = pci[i];
		if (!p.dev || p.portType != 4 || !p.pcieCap) continue;            // root ports only
		uint8_t sec = p.dev->configRead8(0x19);
		if (!sec) continue;
		int d = -1;
		for (uint32_t j = 0; j < pciCount; j++)
			if (pci[j].bus == sec && pci[j].slot == 0 && pci[j].fn == 0) { d = (int)j; break; }
		if (d < 0) continue;
		PciRec &e = pci[d];
		const char *why = nullptr;
		uint32_t pc = 0, dc = 0;
		bool clkpm = false;
		if (!p.l1ssCap || !e.l1ssCap || !e.pmCap || !e.pcieCap) why = "no L1 PM Substates";
		else {
			pc = p.dev->configRead32(p.l1ssCap + 4);
			dc = e.dev->configRead32(e.l1ssCap + 4);
			if (!(pc & dc & 0x01) || !(pc & dc & 0x10)) why = "PCI-PM L1.2 not supported on both ends";
			else if (!(e.dev->configRead16(e.pcieCap + 0x10) & (1u << 8))) {
				const bool capClk = (e.dev->configRead32(e.pcieCap + 0x0C) & (1u << 18)) != 0;
				// Clock PM must match on all functions of a device (Linux sets it
				// on every function): only single-function endpoints here.
				const bool multi = (e.dev->configRead8(0x0E) & 0x80) != 0;
				if (l12ClkPM && capClk && !multi) clkpm = true;
				else why = !capClk ? "CLKREQ# not enabled on the endpoint"
				         : multi ? "CLKREQ# not enabled on the endpoint (multi-function: -s0ixclkpm doesn't apply)"
				         : "CLKREQ# not enabled on the endpoint (it advertises Clock PM: -s0ixclkpm)";
			}
		}
		if (why) {
			snCat(buf, sizeof(buf), n, snprintf(buf + n, sizeof(buf) - n, "%s%02x:%02x.%x -> %02x:00.0: %s",
			      n ? "; " : "", p.bus, p.slot, p.fn, sec, why));
			continue;
		}
		L12Link &l = l12[l12Count++];
		l = L12Link {};
		l.port = (uint8_t)i; l.ep = (uint8_t)d; l.clkpm = clkpm;
		uint32_t cmrt = ((pc >> 8) & 0xFF) > ((dc >> 8) & 0xFF) ? ((pc >> 8) & 0xFF) : ((dc >> 8) & 0xFF);
		uint32_t tpo = l12TPowerOnUs(pc) >= l12TPowerOnUs(dc) ? pc : dc;
		l.ctl2 = (((tpo >> 19) & 0x1F) << 3) | ((tpo >> 16) & 3);
		uint64_t ns = (2ULL + 4ULL + cmrt + l12TPowerOnUs(tpo)) * 1000ULL;
		uint32_t scale = 0, value = (uint32_t)ns;
		static const uint64_t kUnit[6] = { 1, 32, 1024, 32768, 1048576, 33554432 };
		while (scale < 5 && ns > kUnit[scale] * 0x3FF) { scale++; value = (uint32_t)((ns + kUnit[scale] - 1) / kUnit[scale]); }
		uint32_t th = (scale << 29) | ((value & 0x3FF) << 16);
		l.ctl1Port = th | (cmrt << 8) | 0x01;
		l.ctl1Dev = th | 0x01;
		snCat(buf, sizeof(buf), n, snprintf(buf + n, sizeof(buf) - n,
		      "%s%02x:%02x.%x -> %02x:00.0 %04x:%04x: armed%s (ctl1 port 0x%08x, device 0x%08x, ctl2 0x%02x, threshold %llu ns)",
		      n ? "; " : "", p.bus, p.slot, p.fn, sec, e.vid, e.did, clkpm ? " with CLKREQ# (-s0ixclkpm)" : "",
		      l.ctl1Port, l.ctl1Dev, l.ctl2, ns));
	}
	setProperty("PCI-PM L1.2 (sleep)", n ? buf : "no eligible root-port link");
	LOG("L1.2 %s", n ? buf : "no eligible link");
}

// L1 PM Substates Control 1 fields (PCIe r6.0 7.8.3.3)
static const uint32_t kL1ssL12Mask  = 0x00000005;   // PCI-PM L1.2 | ASPM L1.2 enables
static const uint32_t kL1ssCmrt     = 0x0000FF00;   // Common_Mode_Restore_Time
static const uint32_t kL1ssTh       = 0xE3FF0000;   // LTR_L1.2_THRESHOLD scale | value
static const uint32_t kL1ssCtl2Mask = 0x000000FB;   // T_POWER_ON value | scale

// Linux order (aspm.c): ASPM L1 off, downstream first; L1.2 enables off,
// downstream first; T_POWER_ON both ends; CMRT in the upstream port;
// thresholds both ends; L1.2 enables on, upstream first; ASPM back, upstream
// first. Fields are changed with read-modify-write; other bits stay as they were.
void S0ixStandby::l12Apply()
{
	l12Applied = l12AlreadyOn = l12NotD3 = l12ClkSet = 0;
	for (uint32_t i = 0; i < l12Count; i++) {
		L12Link &l = l12[i];
		l.active = l.ran = false;
		PciRec &p = pci[l.port], &e = pci[l.ep];
		if (!p.dev || !e.dev) continue;
		if ((e.dev->configRead16(e.pmCap + 4) & 3) != 3) { l12NotD3++; continue; }
		uint32_t p1 = p.dev->configRead32(p.l1ssCap + 8), d1 = e.dev->configRead32(e.l1ssCap + 8);
		// Already on is left alone only if T_POWER_ON is also what we would
		// program on both ends; firmware sometimes enables L1.2 with ctl2 0.
		if ((p1 & 1) && (d1 & 1) &&
		    (p.dev->configRead32(p.l1ssCap + 0x0C) & kL1ssCtl2Mask) == l.ctl2 &&
		    (e.dev->configRead32(e.l1ssCap + 0x0C) & kL1ssCtl2Mask) == l.ctl2) { l12AlreadyOn++; continue; }
		l.saved[0] = p1; l.saved[1] = p.dev->configRead32(p.l1ssCap + 0x0C);
		l.saved[2] = d1; l.saved[3] = e.dev->configRead32(e.l1ssCap + 0x0C);
		l.lnkSaved[0] = p.dev->configRead16(p.pcieCap + 0x10);
		l.lnkSaved[1] = e.dev->configRead16(e.pcieCap + 0x10);
		const uint16_t epClk = l.clkpm ? (uint16_t)(1u << 8) : 0;

		// ASPM L1 off (endpoint first); CLKREQ# on with -s0ixclkpm.
		e.dev->configWrite16(e.pcieCap + 0x10, (uint16_t)((l.lnkSaved[1] & ~0x0003u) | epClk));
		p.dev->configWrite16(p.pcieCap + 0x10, (uint16_t)(l.lnkSaved[0] & ~0x0003u));
		// L1.2 enables off while the timing fields change (endpoint first).
		e.dev->configWrite32(e.l1ssCap + 8, d1 & ~kL1ssL12Mask);
		p.dev->configWrite32(p.l1ssCap + 8, p1 & ~kL1ssL12Mask);
		// T_POWER_ON on both ends.
		p.dev->configWrite32(p.l1ssCap + 0x0C, (l.saved[1] & ~kL1ssCtl2Mask) | l.ctl2);
		e.dev->configWrite32(e.l1ssCap + 0x0C, (l.saved[3] & ~kL1ssCtl2Mask) | l.ctl2);
		// CMRT (port) and thresholds (both), enables still off.
		uint32_t np = (p1 & ~(kL1ssL12Mask | kL1ssCmrt | kL1ssTh)) | (l.ctl1Port & (kL1ssCmrt | kL1ssTh));
		uint32_t nd = (d1 & ~(kL1ssL12Mask | kL1ssTh)) | (l.ctl1Dev & kL1ssTh);
		p.dev->configWrite32(p.l1ssCap + 8, np);
		e.dev->configWrite32(e.l1ssCap + 8, nd);
		// L1.2 enables on: what was set before plus PCI-PM L1.2 (port first).
		p.dev->configWrite32(p.l1ssCap + 8, np | (p1 & kL1ssL12Mask) | 1u);
		e.dev->configWrite32(e.l1ssCap + 8, nd | (d1 & kL1ssL12Mask) | 1u);
		// ASPM back as macOS had it (port first); CLKREQ# stays on for the halt.
		p.dev->configWrite16(p.pcieCap + 0x10, l.lnkSaved[0]);
		e.dev->configWrite16(e.pcieCap + 0x10, (uint16_t)(l.lnkSaved[1] | epClk));
		if (l.clkpm) l12ClkSet++;
		l.active = true;
		l12Applied++;
	}
	l12Ran = l12Count != 0;
}

// HP patch 12: called from IOPlatformActiveAction (interrupts off, boot CPU
// only; config access takes a spinlock at most). It has to be there: right
// after the active actions IOPCIFamily restores every bridge
// (restoreMachineState -> _restoreDeviceState), which writes the port's awake
// L1SS values, Control 2 then Control 1, usually 0. Run after that, as before
// 0.10.63, the port lost T_POWER_ON and its L1.2 enable while the link was in
// L1.2 with the endpoint's enable still set. L1.2 must go off downstream first
// (PCIe r6.0 5.5.4, Linux pci_restore_aspm_l1ss_state()). The wake action calls
// it too, for a sleep that ended before the halt; otherwise that call does nothing.
void S0ixStandby::l12Restore(bool atActive)
{
	for (uint32_t i = l12Count; i-- > 0;) {
		L12Link &l = l12[i];
		if (!l.active) continue;
		PciRec &p = pci[l.port], &e = pci[l.ep];
		const uint16_t epClk = l.clkpm ? (uint16_t)(1u << 8) : 0;
		l.p1Act = p.dev->configRead32(p.l1ssCap + 8);
		l.id0 = e.dev->configRead32(kIOPCIConfigVendorID);   // brings the link to L0 with both ends still set up for L1.2
		// ASPM L1 off (endpoint first).
		e.dev->configWrite16(e.pcieCap + 0x10, (uint16_t)((l.lnkSaved[1] & ~0x0003u) | epClk));
		p.dev->configWrite16(p.pcieCap + 0x10, (uint16_t)(l.lnkSaved[0] & ~0x0003u));
		// L1.2 enables off (endpoint first), then the saved timing.
		e.dev->configWrite32(e.l1ssCap + 8, l.saved[2] & ~kL1ssL12Mask);
		p.dev->configWrite32(p.l1ssCap + 8, l.saved[0] & ~kL1ssL12Mask);
		p.dev->configWrite32(p.l1ssCap + 0x0C, l.saved[1]);
		e.dev->configWrite32(e.l1ssCap + 0x0C, l.saved[3]);
		// Saved Control 1 (any enables macOS had back, port first).
		p.dev->configWrite32(p.l1ssCap + 8, l.saved[0]);
		e.dev->configWrite32(e.l1ssCap + 8, l.saved[2]);
		// LnkCtl as macOS had it (ASPM, CLKREQ#), port first.
		p.dev->configWrite16(p.pcieCap + 0x10, l.lnkSaved[0]);
		e.dev->configWrite16(e.pcieCap + 0x10, l.lnkSaved[1]);
		l.id1 = e.dev->configRead32(kIOPCIConfigVendorID);
		l.lnkSta = p.dev->configRead16(p.pcieCap + 0x12);
		l.atActive = atActive;
		l.ran = true;
		l.active = false;
	}
}

// HP patch 12: wake action, reads only: what IOPCIFamily's bridge restore left.
void S0ixStandby::l12WakeCheck()
{
	for (uint32_t i = 0; i < l12Count; i++) {
		L12Link &l = l12[i];
		if (!l.active && !l.ran) continue;
		PciRec &p = pci[l.port], &e = pci[l.ep];
		l.p1Wake = p.dev->configRead32(p.l1ssCap + 8);
		l.idWake = e.dev->configRead32(kIOPCIConfigVendorID);
		l.pmWake = e.dev->configRead16(e.pmCap + 4);
	}
}
