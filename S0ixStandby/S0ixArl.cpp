//
//  S0ixArl.cpp
//  S0ixStandby (HP ProBook 4 G1i sleep plan, not upstream): Arrow Lake-H / Meteor Lake PMC blocker report.
//
//  Arrow Lake-H (CPU model 0xC5) has two PMCs, as Meteor Lake-P (Linux intel_pmc_core arl.c: arl_h_pmc_dev uses
//  mtl_socm_reg_map for the SoC PMC and mtl_ioep_reg_map for the IOE PMC):
//    * SoC-M PMC: PWRM base from the PMC SSRAM device (00:14.2, 8086:777f) BAR0 + 0x14, and also LPIT's SLP_S0
//      counter address - 0x193C. XHCI, CNVi, LPSS, HDA/ACE, ISH, CSE, GNA, ...
//    * IOE-P PMC (devid 0x7ecf): SSRAM base at SoC SSRAM + 0x68 (a hidden device), PWRM at that SSRAM + 0x14.
//      TCSS (Type-C), display VNN request, TBT/TMU PLLs, ...
//  Per PMC (offsets from PWRM, all in the 4 KB page PWRM + 0x1000):
//    0x16F8 LPM_STS_LATCH_EN, 0x1700 LPM status latched (14 dwords), 0x175C LPM live status (14 dwords),
//    0x1798 LPM_EN, 0x179C LPM_PRI, 0x17A0 + 4*mode substate residency (30.5 us units), 0x1818 PM_CFG (bit 22 =
//    read disable), 0x1D90 PPFEAR (8 / 10 bytes, bit set = IP power gated / off).
//  Requirement masks (which status bits each enabled substate needs) come from PMT telemetry in the SSRAM, found
//  through its DVSEC (GUID 0x2625030 SoC, 0x5077612 IOE), read once, as Linux pmc_core_pmt_get_lpm_req does.
//  A status bit of 1 means "met" (Linux substate_requirements "Yes"); a required bit at 0 is a blocker.
//
//  Read-only: plain 32-bit MMIO reads, nothing is written. The awake report is refreshed every 10 s; the sleep report
//  samples the live status in IOPlatformQuiesceAction (the last point before the Deep Idle halt, interrupts off) and
//  the latched status in IOPlatformActiveAction (right after the halt), and the substate residency counters at the
//  sleep and wake actions.
//
//  SPDX-License-Identifier: BSD-3-Clause
//

#include "S0ixStandby.hpp"
#include <IOKit/IOLib.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>

#define LOG(fmt, ...)  s0ixLog(fmt, ##__VA_ARGS__)

struct ArlBit { uint8_t bit; const char *name; };
static const uint32_t kArlMaps = S0ixStandby::kArlMaps;
#include "S0ixArlTables.h"

static inline void snAdd(size_t &n, size_t cap, int r)
{
	if (r > 0) n = (n + (size_t)r < cap) ? n + (size_t)r : cap - 1;
}

// Register offsets from PWRM (Linux core.h, MTL_* / CNP_*).
static const uint32_t kLatchEn = 0x16F8, kLpmSts = 0x1700, kLpmLive = 0x175C, kLpmEnOff = 0x1798, kLpmPriOff = 0x179C,
                      kLpmRes = 0x17A0, kPmCfg = 0x1818, kPpfear = 0x1D90, kSlpS0 = 0x193C;
static const uint32_t kReadDisable = 1u << 22;
static const uint16_t kDevSsramSoc = 0x777f, kDevIoe = 0x7ecf;
static const uint32_t kGuidReq[S0ixStandby::kArlPmcs] = { 0x2625030, 0x5077612 };
static const uint8_t kRegIndex[kArlMaps] = { 0, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20 };   // MTL_LPM_REG_INDEX
static const char *const kModeName[8] = { "S0i2.0", "S0i2.1", "S0i2.2", "S0i3.0", "S0i3.1", "S0i3.2", "S0i3.3", "S0i3.4" };
static const char *const kPmcName[S0ixStandby::kArlPmcs] = { "SoC", "IOE" };
static const uint32_t kPpfearBytes[S0ixStandby::kArlPmcs] = { 8, 10 };

// Status bits worth naming even without requirement masks (pmc, map, bit, label).
struct ArlKey { uint8_t pmc, map, bit; const char *label; };
static const ArlKey kKeys[] = {
	{ 0, 12,  0, "SoC CPU_C10" },      { 1, 12,  0, "IOE CPU_C10" },
	{ 0, 12, 11, "SoC PLT_GREATER(LTR)" }, { 0, 12,  3, "SoC PCIE_DEEP_PM" }, { 0, 12, 12, "SoC PCIE_CLKREQ" },
	{ 0,  1,  3, "XHCI_PG" },          { 0,  4,  5, "XHCI_D3" },
	{ 0,  2, 19, "CNVI_PG" },          { 0,  5, 27, "CNVI_D3" },          { 0, 12, 31, "CNVI_V1P05" },
	{ 0,  1, 14, "LPSS_PG" },          { 0,  4,  3, "LPSS_D3" },          { 0,  8,  3, "LPSS_VNN" },
	{ 0,  3, 11, "ACE_PG0" },          { 0,  7, 23, "ACE_D3" },
	{ 0,  1, 17, "ISH_PG" },           { 0,  6,  7, "ISH_D3" },
	{ 0,  1, 27, "CSE_PG" },           { 0,  6,  4, "CSE_D3" },           { 0, 10,  4, "CSE_VNN" },
	{ 0,  3, 10, "GNA_PG" },           { 0,  6,  0, "GNA_D3" },
	{ 0,  1,  4, "SPA_PG" },           { 0,  1,  5, "SPB_PG" },           { 0,  1,  6, "SPC_PG" }, { 0,  1, 13, "SPD_PG" },
	{ 0,  0, 18, "USB2_PLL_OFF" },     { 0,  0,  8, "USB3_PLL_OFF" },
	{ 1,  1,  2, "TCSS_PG" },          { 1, 11, 19, "DISP_VNN" },         { 1, 12,  8, "IOE USB_DEVICE_ATTACHED" },
	{ 1,  0,  5, "TBT_PLL_OFF" },      { 1,  0,  6, "TMU_PLL_OFF" },      { 1, 12, 11, "IOE PLT_GREATER(LTR)" },
};

IOMemoryMap *S0ixStandby::arlMapPhys(uint64_t phys, uint32_t len)
{
	if (!phys || !len) return nullptr;
	IOMemoryDescriptor *md = IOMemoryDescriptor::withPhysicalAddress(phys, len, kIODirectionIn);
	if (!md) return nullptr;
	IOMemoryMap *m = md->map(kIOMapInhibitCache);
	md->release();
	return m;
}

static inline uint32_t rd32(IOMemoryMap *m, uint32_t off)
{
	if (!m || off + 4 > m->getLength()) return 0xFFFFFFFFu;
	return *reinterpret_cast<volatile uint32_t *>(m->getVirtualAddress() + off);
}

static inline uint64_t rd64(IOMemoryMap *m, uint32_t off)
{
	uint64_t lo = rd32(m, off), hi = rd32(m, off + 4);
	return (hi << 32) | lo;
}

// Linux pmc_core_pmc_get_low_power_modes: enabled modes, lowest to highest priority.
void S0ixStandby::arlModes(ArlPmc &p)
{
	uint8_t priOrder[8] = { 7, 6, 2, 5, 4, 1, 3, 0 };   // LPM_DEFAULT_PRI
	uint8_t order[8];
	bool ok = p.lpmPri != 0;
	uint32_t v = p.lpmPri;
	for (uint32_t i = 0; ok && i < 8; i++) { order[i] = v & 0xF; if (order[i] >= 8) ok = false; v >>= 4; }
	for (uint32_t i = 0; ok && i < 7; i++)
		for (uint32_t j = i + 1; j < 8; j++) if (order[i] == order[j]) ok = false;
	if (ok) for (uint8_t mode = 0; mode < 8; mode++) priOrder[order[mode]] = mode;
	p.nModes = 0;
	for (int pr = 7; pr >= 0; pr--) {
		uint8_t mode = priOrder[pr];
		if (p.lpmEn & (1u << mode)) p.modes[p.nModes++] = mode;
	}
}

// PMT telemetry: SSRAM DVSEC -> discovery table -> region with the requirement GUID (Linux ssram_telemetry.c,
// intel_vsec.c, pmt/class.c, pmt/telemetry.c). Everything is bounded; any surprise leaves reqValid false.
void S0ixStandby::arlReadReq(ArlPmc &p, IOMemoryMap *ssramHdr, uint64_t ssramPhys, uint32_t guid, char *why, size_t whyLen)
{
	why[0] = 0;
	uint32_t dvsecOff = rd32(ssramHdr, 0x1C);
	if (dvsecOff == 0 || dvsecOff == 0xFFFFFFFFu || dvsecOff > 0x10000 || (dvsecOff & 3)) {
		snprintf(why, whyLen, "DVSEC offset 0x%x", dvsecOff); return;
	}
	IOMemoryMap *dv = arlMapPhys(ssramPhys + dvsecOff, 0x10);
	if (!dv) { snprintf(why, whyLen, "DVSEC not mappable"); return; }
	// PCI_DVSEC_HEADER2 (0x8): ID 15:0, INTEL_DVSEC_ENTRIES (0xA), INTEL_DVSEC_SIZE (0xB); INTEL_DVSEC_TABLE (0xC).
	uint32_t ew = rd32(dv, 0x8), tbl = rd32(dv, 0xC);
	uint16_t id = (uint16_t)(ew & 0xFFFF);
	uint8_t nEnt = (uint8_t)((ew >> 16) & 0xFF), entSize = (uint8_t)((ew >> 24) & 0xFF);
	dv->release();
	uint32_t tOff = tbl & ~7u;
	if (id != 2 || nEnt == 0 || nEnt > 16 || entSize < 3 || entSize > 8 || tOff > 0x10000) {
		snprintf(why, whyLen, "DVSEC id %u entries %u size %u table 0x%x", id, nEnt, entSize, tbl); return;
	}
	for (uint32_t i = 0; i < nEnt; i++) {
		uint64_t entPhys = ssramPhys + tOff + (uint64_t)i * entSize * 4;
		IOMemoryMap *e = arlMapPhys(entPhys, 12);
		if (!e) continue;
		uint32_t d0 = rd32(e, 0), g = rd32(e, 4), bo = rd32(e, 8);
		e->release();
		if (g != guid) continue;
		uint32_t access = d0 & 0xF, size = (d0 & 0x0FFFF000u) >> 10;
		uint64_t base;
		if (access == 2) base = ssramPhys + (bo & ~7u);                               // ACCESS_BARID
		else if (access == 3) base = entPhys + (uint64_t)entSize * 4 + bo;            // ACCESS_LOCAL
		else { snprintf(why, whyLen, "GUID 0x%x access type %u", guid, access); return; }
		if (!p.nModes) { snprintf(why, whyLen, "GUID 0x%x found, no LPM modes enabled", guid); return; }
		uint32_t need = (2u + (uint32_t)(p.nModes - 1) * 29u + 20u + 1u) * 4u;   // last sample read + 4
		if (size < 8 || size > 0x4000 || need > size) {
			snprintf(why, whyLen, "GUID 0x%x size %u (need %u)", guid, size, need); return;
		}
		IOMemoryMap *t = arlMapPhys(base, size);
		if (!t) { snprintf(why, whyLen, "telemetry 0x%llx not mappable", (unsigned long long)base); return; }
		for (uint32_t k = 0; k < p.nModes; k++)
			for (uint32_t m = 0; m < kArlMaps; m++)
				p.req[k][m] = rd32(t, (kRegIndex[m] + 2u + k * 29u) * 4u);
		t->release();
		p.reqValid = true;
		snprintf(why, whyLen, "ok (GUID 0x%x, %u modes)", guid, p.nModes);
		return;
	}
	snprintf(why, whyLen, "GUID 0x%x not in %u DVSEC entries", guid, nEnt);
}

void S0ixStandby::arlSetup()
{
	if (arlTried) return;
	arlTried = true;
	char st[512]; size_t n = 0; st[0] = 0;

	// SoC PMC page: LPIT's counter page (PWRM + 0x1000), already mapped by setupMeter.
	if (!counterPage || (counterAddr & 0xFFFu) != (kSlpS0 & 0xFFFu)) {
		setProperty("ARL PMC", "unavailable: no LPIT SLP_S0 counter at PWRM + 0x193C");
		return;
	}
	ArlPmc &soc = arl[0];
	soc.pwrm = counterAddr - kSlpS0;
	soc.page = counterPage;

	// PMC SSRAM (00:14.2): cross-check PWRM, find the IOE PMC and the telemetry.
	IOPCIDevice *ss = nullptr;
	if (OSDictionary *match = serviceMatching("IOPCIDevice")) {
		if (OSIterator *it = getMatchingServices(match)) {
			while (OSObject *o = it->getNextObject()) {
				IOPCIDevice *d = OSDynamicCast(IOPCIDevice, o);
				if (!d || d->getBusNumber() != 0 || d->getDeviceNumber() != 0x14 || d->getFunctionNumber() != 2) continue;
				if (d->configRead32(kIOPCIConfigVendorID) == (0x8086u | ((uint32_t)kDevSsramSoc << 16))) { ss = d; ss->retain(); }
				break;
			}
			it->release();
		}
		match->release();
	}
	IOMemoryMap *ssMap = nullptr;
	uint64_t ssPhys = 0;
	// HP patch 06 (-s0ixssramen): macOS has no driver for 00:14.2, so IOPCIFamily leaves Memory Space off and the
	// requirement masks / IOE PMC stay unread. Linux enables the device (pcim_enable_device) before reading the same
	// SSRAM. Here: set MSE only for the reads below, then put the original Command back. Nothing else is written.
	uint16_t ssCmdSaved = 0;
	int dummyArg = 0;
	bool ssCmdSet = false;
	if (ss) {
		uint16_t cmd = ss->configRead16(kIOPCIConfigCommand);
		uint8_t pm = 0;
		ss->findPCICapability(kIOPCIPowerManagementCapability, &pm);
		uint16_t pmcsr = pm ? ss->configRead16(pm + 4) : 0;
		uint32_t b0 = ss->configRead32(kIOPCIConfigBaseAddress0), b1 = ss->configRead32(kIOPCIConfigBaseAddress1);
		ssPhys = (uint64_t)(b0 & ~0xFu) | (((b0 & 6u) == 4u) ? ((uint64_t)b1 << 32) : 0);
		if (!(cmd & kIOPCICommandMemorySpace) && !(pmcsr & 3) && ssPhys && (b0 & 1u) == 0 && PE_parse_boot_argn("-s0ixssramen", &dummyArg, sizeof(dummyArg))) {
			ssCmdSaved = cmd;
			ss->configWrite16(kIOPCIConfigCommand, (uint16_t)(cmd | kIOPCICommandMemorySpace));
			ssCmdSet = true;
			cmd = ss->configRead16(kIOPCIConfigCommand);
			snAdd(n, sizeof(st), snprintf(st + n, sizeof(st) - n, "SSRAM 00:14.2 MSE on for setup (-s0ixssramen, cmd 0x%x -> 0x%x); ",
			                              ssCmdSaved, cmd));
		}
		if (!(cmd & kIOPCICommandMemorySpace) || (pmcsr & 3) || !ssPhys) {
			snAdd(n, sizeof(st), snprintf(st + n, sizeof(st) - n, "SSRAM 00:14.2 skipped (cmd 0x%x pmcsr 0x%x); ", cmd, pmcsr));
			ssPhys = 0;
		} else {
			ssMap = arlMapPhys(ssPhys, 0x100);
		}
	} else {
		snAdd(n, sizeof(st), snprintf(st + n, sizeof(st) - n, "SSRAM 00:14.2 8086:777f not found; "));
	}
	bool ssOk = false;
	if (ssMap) {
		uint64_t pw = rd64(ssMap, 0x14) & ~7ULL;
		uint16_t dev = (uint16_t)(rd32(ssMap, 0x70) & 0xFFFF);
		soc.devid = dev;
		if (pw == soc.pwrm) ssOk = true;
		else snAdd(n, sizeof(st), snprintf(st + n, sizeof(st) - n, "SSRAM PWRM 0x%llx != LPIT 0x%llx, SSRAM ignored; ",
		                                   (unsigned long long)pw, (unsigned long long)soc.pwrm));
	}
	soc.present = true;
	soc.pmCfg = soc.page[(kPmCfg - 0x1000) / 4];
	soc.lpmEn = soc.page[(kLpmEnOff - 0x1000) / 4];
	soc.lpmPri = soc.page[(kLpmPriOff - 0x1000) / 4];
	soc.latchEn = soc.page[(kLatchEn - 0x1000) / 4];
	arlModes(soc);

	char why0[96] = "no SSRAM", why1[96] = "no IOE PMC";
	if (ssOk) arlReadReq(soc, ssMap, ssPhys, kGuidReq[0], why0, sizeof(why0));

	// IOE PMC.
	if (ssOk) {
		uint64_t ioeSs = rd64(ssMap, 0x68) & ~7ULL;
		IOMemoryMap *ih = (ioeSs && ioeSs != (~0ULL & ~7ULL)) ? arlMapPhys(ioeSs, 0x100) : nullptr;
		if (ih) {
			ArlPmc &ioe = arl[1];
			uint64_t pw = rd64(ih, 0x14) & ~7ULL;
			ioe.devid = (uint16_t)(rd32(ih, 0x70) & 0xFFFF);
			if (ioe.devid == kDevIoe && pw && (pw & 0xFFF) == 0) {
				ioe.pwrm = pw;
				ioe.map = arlMapPhys(pw + 0x1000, 0x1000);
				if (ioe.map) {
					ioe.page = reinterpret_cast<volatile uint32_t *>(ioe.map->getVirtualAddress());
					ioe.present = true;
					ioe.pmCfg = ioe.page[(kPmCfg - 0x1000) / 4];
					ioe.lpmEn = ioe.page[(kLpmEnOff - 0x1000) / 4];
					ioe.lpmPri = ioe.page[(kLpmPriOff - 0x1000) / 4];
					ioe.latchEn = ioe.page[(kLatchEn - 0x1000) / 4];
					arlModes(ioe);
					arlReadReq(ioe, ih, ioeSs, kGuidReq[1], why1, sizeof(why1));
				} else snprintf(why1, sizeof(why1), "IOE PWRM 0x%llx not mappable", (unsigned long long)pw);
			} else snprintf(why1, sizeof(why1), "IOE devid 0x%04x PWRM 0x%llx (expected 0x%04x)", ioe.devid,
			                (unsigned long long)pw, kDevIoe);
			ih->release();
		} else snprintf(why1, sizeof(why1), "IOE SSRAM 0x%llx absent", (unsigned long long)ioeSs);
	}
	OSSafeReleaseNULL(ssMap);
	if (ssCmdSet && ss) ss->configWrite16(kIOPCIConfigCommand, ssCmdSaved);   // patch 06: restore Command
	OSSafeReleaseNULL(ss);

	for (uint32_t i = 0; i < kArlPmcs; i++) {
		ArlPmc &p = arl[i];
		if (!p.present) continue;
		char modes[64]; size_t mn = 0; modes[0] = 0;
		for (uint32_t k = 0; k < p.nModes; k++) snAdd(mn, sizeof(modes), snprintf(modes + mn, sizeof(modes) - mn, "%s%s", k ? " " : "", kModeName[p.modes[k]]));
		snAdd(n, sizeof(st), snprintf(st + n, sizeof(st) - n,
		      "%s PMC 0x%llx devid 0x%04x: LPM_EN 0x%x (%s), LPM_PRI 0x%x, latch 0x%x (%s), reads %s, requirements %s; ",
		      kPmcName[i], (unsigned long long)p.pwrm, p.devid, p.lpmEn, mn ? modes : "none", p.lpmPri, p.latchEn,
		      (p.latchEn & (1u << 31)) ? "mode latch" : "C10 latch", (p.pmCfg & kReadDisable) ? "LOCKED (PM_CFG bit 22)" : "open",
		      i == 0 ? why0 : why1));
	}
	if (!arl[1].present) snAdd(n, sizeof(st), snprintf(st + n, sizeof(st) - n, "IOE PMC: %s", why1));
	setProperty("ARL PMC", st);
	LOG("ARL PMC: %s", st);

	// Requirement masks as raw data for offline decoding (per PMC: nModes x 14 dwords, Linux order).
	for (uint32_t i = 0; i < kArlPmcs; i++) {
		if (!arl[i].reqValid) continue;
		if (OSData *d = OSData::withBytes(arl[i].req, sizeof(uint32_t) * kArlMaps * arl[i].nModes)) {
			setProperty(i == 0 ? "ARL SoC LPM requirements" : "ARL IOE LPM requirements", d);
			d->release();
		}
	}
	arlOn = true;
	ioeLtrSetup();
}

// Interrupts may be off: MMIO reads only.
void S0ixStandby::arlCapture(ArlRegs *out, bool latched)
{
	for (uint32_t i = 0; i < kArlPmcs; i++) {
		ArlRegs &r = out[i];
		r.valid = false;
		const ArlPmc &p = arl[i];
		if (!p.present || !p.page) continue;
		uint32_t base = (latched ? kLpmSts : kLpmLive) - 0x1000;
		for (uint32_t m = 0; m < kArlMaps; m++) r.sts[m] = p.page[base / 4 + m];
		for (uint32_t b = 0; b < 3; b++) r.ppfear[b] = p.page[(kPpfear - 0x1000) / 4 + b];
		r.valid = true;
	}
}

void S0ixStandby::arlReadRes(uint32_t res[kArlPmcs][8])
{
	for (uint32_t i = 0; i < kArlPmcs; i++)
		for (uint32_t mode = 0; mode < 8; mode++)
			res[i][mode] = (arl[i].present && arl[i].page) ? arl[i].page[(kLpmRes - 0x1000) / 4 + mode] : 0;
}

static const ArlBit *arlMap(uint32_t pmc, uint32_t m) { return pmc == 0 ? kArlSocMaps[m] : kArlIoeMaps[m]; }

// One line per enabled mode: required status bits not met. Without requirement masks: every named bit not met,
// except the signal (wake configuration) and clock source maps.
void S0ixStandby::arlBlockers(uint32_t pmc, const ArlRegs &r, OSArray *out)
{
	const ArlPmc &p = arl[pmc];
	char line[640];
	uint32_t passes = p.reqValid ? p.nModes : 1;
	for (uint32_t k = 0; k < passes; k++) {
		size_t n = 0; line[0] = 0;
		uint32_t cnt = 0;
		snAdd(n, sizeof(line), snprintf(line + n, sizeof(line) - n, "%s %s:", kPmcName[pmc],
		      p.reqValid ? kModeName[p.modes[k]] : "(no requirement masks; named bits at 0)"));
		for (uint32_t m = 0; m < kArlMaps; m++) {
			uint32_t mask = p.reqValid ? p.req[k][m] : (m == 0 || m == 13 ? 0 : 0xFFFFFFFFu);
			for (const ArlBit *b = arlMap(pmc, m); b->name; b++) {
				uint32_t bit = 1u << b->bit;
				if (!(mask & bit) || (r.sts[m] & bit)) continue;
				cnt++;
				snAdd(n, sizeof(line), snprintf(line + n, sizeof(line) - n, " %s", b->name));
			}
		}
		if (!cnt) snAdd(n, sizeof(line), snprintf(line + n, sizeof(line) - n, " none"));
		if (OSString *s = OSString::withCString(line)) { out->setObject(s); s->release(); }
	}
}

void S0ixStandby::arlKeys(const ArlRegs *r, char *out, size_t cap)
{
	size_t n = 0; out[0] = 0;
	for (const ArlKey &k : kKeys) {
		if (!r[k.pmc].valid) continue;
		bool met = (r[k.pmc].sts[k.map] >> k.bit) & 1;
		snAdd(n, cap, snprintf(out + n, cap - n, "%s%s %s", n ? ", " : "", k.label, met ? "ok" : "NO"));
	}
}

void S0ixStandby::arlPpfearOn(const ArlRegs *r, char *out, size_t cap)
{
	size_t n = 0; out[0] = 0;
	if (!r[1].valid) return;
	const uint8_t *b = reinterpret_cast<const uint8_t *>(r[1].ppfear);
	for (uint32_t i = 0; i < sizeof(kArlIoePfear) / sizeof(kArlIoePfear[0]) && i < kPpfearBytes[1] * 8; i++) {
		const char *nm = kArlIoePfear[i];
		if ((b[i / 8] >> (i % 8)) & 1) continue;                     // off / gated
		if (!strncmp(nm, "RSVD", 4) || !strncmp(nm, "PMC", 3) || !strncmp(nm, "SBR", 3) || !strncmp(nm, "PSF", 3) ||
		    !strncmp(nm, "RSF", 3) || !strncmp(nm, "IOE_D2D", 7) || !strcmp(nm, "OPI") || !strcmp(nm, "FUSE") || !strcmp(nm, "P2S"))
			continue;                                                   // fabric, normally on
		snAdd(n, cap, snprintf(out + n, cap - n, "%s%s", n ? " " : "", nm));
	}
	if (!n) snprintf(out, cap, "none");
}

void S0ixStandby::arlRaw(const ArlRegs &r, uint32_t pmc, char *out, size_t cap)
{
	size_t n = 0; out[0] = 0;
	for (uint32_t m = 0; m < kArlMaps; m++) snAdd(n, cap, snprintf(out + n, cap - n, "%s%08x", m ? " " : "", r.sts[m]));
	snAdd(n, cap, snprintf(out + n, cap - n, " | PPFEAR"));
	const uint8_t *b = reinterpret_cast<const uint8_t *>(r.ppfear);
	for (uint32_t i = 0; i < kPpfearBytes[pmc]; i++) snAdd(n, cap, snprintf(out + n, cap - n, " %02x", b[i]));
}

void S0ixStandby::arlPublishLive()
{
	if (!arlOn) return;
	ArlRegs now[kArlPmcs];
	arlCapture(now, false);
	OSArray *a = OSArray::withCapacity(8);
	if (!a) return;
	for (uint32_t i = 0; i < kArlPmcs; i++) if (now[i].valid) arlBlockers(i, now[i], a);
	setProperty("ARL blockers now (awake)", a);
	a->release();
	char k[1024];
	arlKeys(now, k, sizeof(k));
	setProperty("ARL key status now", k);
	char raw[200];
	for (uint32_t i = 0; i < kArlPmcs; i++) {
		if (!now[i].valid) continue;
		arlRaw(now[i], i, raw, sizeof(raw));
		setProperty(i == 0 ? "ARL SoC live raw" : "ARL IOE live raw", raw);
	}
	char on[256];
	arlPpfearOn(now, on, sizeof(on));
	if (now[1].valid) setProperty("ARL IOE IPs powered now", on);
}

void S0ixStandby::arlPublishSleep()
{
	if (!arlOn || !arlSnap.valid) return;
	arlSnap.valid = false;
	OSDictionary *d = OSDictionary::withCapacity(12);
	if (!d) return;
	char buf[1024];
	auto put = [&](const char *key, const char *val) {
		if (OSString *s = OSString::withCString(val)) { d->setObject(key, s); s->release(); }
	};
	snprintf(buf, sizeof(buf), "%u", arlSnap.sleepCount);
	put("Sleep #", buf);
	if (arlSnap.haltValid) {
		OSArray *a = OSArray::withCapacity(8);
		if (a) {
			for (uint32_t i = 0; i < kArlPmcs; i++) if (arlSnap.halt[i].valid) arlBlockers(i, arlSnap.halt[i], a);
			d->setObject("Blockers at halt (live status at the quiesce action)", a);
			a->release();
		}
		arlKeys(arlSnap.halt, buf, sizeof(buf));
		put("Key status at halt", buf);
		for (uint32_t i = 0; i < kArlPmcs; i++) {
			if (!arlSnap.halt[i].valid) continue;
			arlRaw(arlSnap.halt[i], i, buf, sizeof(buf));
			put(i == 0 ? "SoC raw at halt" : "IOE raw at halt", buf);
		}
		arlPpfearOn(arlSnap.halt, buf, sizeof(buf));
		if (arlSnap.halt[1].valid) put("IOE IPs powered at halt", buf);
	} else {
		put("Blockers at halt", "not captured (no quiesce action this sleep)");
	}
	if (arlSnap.latchValid) {
		OSArray *a = OSArray::withCapacity(8);
		if (a) {
			for (uint32_t i = 0; i < kArlPmcs; i++) if (arlSnap.latched[i].valid) arlBlockers(i, arlSnap.latched[i], a);
			d->setObject("Blockers latched (last C10 entry; stale if C10 never reached)", a);
			a->release();
		}
	}
	// Substate residency deltas (30.5 us per tick).
	size_t n = 0; buf[0] = 0;
	for (uint32_t i = 0; i < kArlPmcs; i++) {
		const ArlPmc &p = arl[i];
		if (!p.present) continue;
		snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, "%s%s:", n ? "; " : "", kPmcName[i]));
		for (uint32_t k = 0; k < p.nModes; k++) {
			uint8_t mode = p.modes[k];
			uint64_t ticks = (uint32_t)(arlSnap.resWake[i][mode] - arlSnap.resSleep[i][mode]);
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, " %s %llu ms", kModeName[mode], ticks * 61ULL / 2000ULL));
		}
		if (!p.nModes) snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, " no modes enabled"));
	}
	put("Substate residency this sleep", buf);
	setProperty("ARL last sleep", d);
	d->release();
	if (arlSnap.haltValid) {
		arlKeys(arlSnap.halt, buf, sizeof(buf));
		LOG("ARL sleep #%u key status at halt: %.90s", arlSnap.sleepCount, buf);
	}
}

void S0ixStandby::arlFree()
{
	arlOn = false;
	ioeLtrSet = false;
	OSSafeReleaseNULL(ioeLtrWMap);
	for (uint32_t i = 0; i < kArlPmcs; i++) {
		arl[i].page = nullptr;
		OSSafeReleaseNULL(arl[i].map);
	}
}

// ---------------------------------------------------------------------------
// HP patch 09: IOE PMC LTR. Same register layout as the SoC PMC (Linux mtl_ioep_ltr_show_map,
// ltr_ignore_offset 0x1B0C, ltr_ignore_max 23). Linux pmc_core ignores every LTR on every PMC
// during s2idle by default (ltr_ignore_all_suspend = true); this does the same for the IOE PMC,
// opt-in, only across the Deep Idle halt, restored at the wake action.
// ---------------------------------------------------------------------------
static const char *const kIoeLtrName[24] = {
	"SOUTHPORT_A", "SOUTHPORT_B", "SATA", "GIGABIT_ETHERNET", "XHCI", "SOUTHPORT_F", "ME", "SATA1",
	"SOUTHPORT_C", "HD_AUDIO", "CNV", "LPSS", "SOUTHPORT_D", "SOUTHPORT_E", "SATA2", "ESPI",
	"SCC", "Reserved", "UFSX2", "EMMC", "WIGIG", "THC0", "THC1", "SOUTHPORT_G" };
static const uint16_t kIoeLtrOff[24] = {
	0x1B60, 0x1B64, 0x1B68, 0x1B6C, 0x1B70, 0x1C00, 0x1B78, 0x1B7C,
	0x1B80, 0x1B84, 0x1BF0, 0x1B8C, 0x1B94, 0x1B98, 0x1B90, 0x1B9C,
	0x1BA0, 0x1BA4, 0x1BF8, 0x1BF4, 0x1BFC, 0x1C04, 0x1C08, 0x1B74 };

void S0ixStandby::ioeLtrSetup()
{
	if (!ioeLtrMask) return;
	if (!arl[1].present || !arl[1].pwrm) { setProperty("IOE LTR ignore", "s0ixioeltrignore set, but no IOE PMC (needs -s0ixssramen)"); ioeLtrMask = 0; return; }
	if (IOMemoryDescriptor *md = IOMemoryDescriptor::withPhysicalAddress(arl[1].pwrm + 0x1000, 0x1000, kIODirectionInOut)) {
		ioeLtrWMap = md->map(kIOMapInhibitCache);
		md->release();
	}
	char b[96];
	snprintf(b, sizeof(b), ioeLtrWMap ? "0x%06x for the Deep Idle halt" : "0x%06x: IOE PMC page not mappable", ioeLtrMask);
	if (!ioeLtrWMap) ioeLtrMask = 0;
	setProperty("IOE LTR ignore", b);
}

void S0ixStandby::ioeLtrSleep()
{
	ioeLtrSet = false;
	if (!ioeLtrMask || !ioeLtrWMap) return;
	volatile uint32_t *r = reinterpret_cast<volatile uint32_t *>(ioeLtrWMap->getVirtualAddress() + 0xB0C);
	ioeLtrSaved = *r;
	*r = ioeLtrSaved | ioeLtrMask;
	ioeLtrHalt = *r;
	ioeLtrSet = true;
	ioeLtrSleeps++;
}

void S0ixStandby::ioeLtrWake()
{
	if (!ioeLtrSet || !ioeLtrWMap) return;
	volatile uint32_t *r = reinterpret_cast<volatile uint32_t *>(ioeLtrWMap->getVirtualAddress() + 0xB0C);
	*r = ioeLtrSaved;
	ioeLtrSet = false;
}

// Quiesce action (interrupts off): MMIO reads only.
void S0ixStandby::ioeLtrCaptureHalt()
{
	ioeLtrHaltValid = false;
	if (!arl[1].present || !arl[1].page) return;
	for (uint32_t i = 0; i < (0x1C10 - 0x1B00) / 4; i++) ioeLtrAtHalt[i] = arl[1].page[(0x1B00 - 0x1000) / 4 + i];
	ioeLtrHaltValid = true;
}

void S0ixStandby::ioeLtrPublish()
{
	if (ioeLtrSleeps) {
		char b[128];
		snprintf(b, sizeof(b), "sleep: IOE LTR_IGNORE 0x%08x -> 0x%08x, restored at wake; %u sleeps", ioeLtrSaved, ioeLtrHalt, ioeLtrSleeps);
		if (OSString *s = OSString::withCString(b)) { setProperty("IOE LTR ignore last sleep", s); s->release(); }
	}
	if (!ioeLtrHaltValid) return;
	OSArray *arr = OSArray::withCapacity(26);
	if (!arr) return;
	auto at = [this](uint32_t off) { return ioeLtrAtHalt[(off - 0x1B00) / 4]; };
	char line[160];
	const uint32_t ign = at(0x1B0C);
	snprintf(line, sizeof(line), "LTR_IGNORE 0x%08x, CURRENT_PLATFORM 0x%08x, AGGREGATED_SYSTEM 0x%08x (raw)", ign, at(0x1B50), at(0x1B54));
	if (OSString *s = OSString::withCString(line)) { arr->setObject(s); s->release(); }
	for (uint32_t i = 0; i < 24; i++) {
		const uint32_t v = at(kIoeLtrOff[i]);
		if (!(v & 0x80008000u)) continue;   // only IPs with an active requirement
		auto ns = [](uint32_t h) { uint64_t n = h & 0x3FF; for (uint32_t k = 0, s = (h >> 10) & 7; k < s && k < 6; k++) n *= 32; return n; };
		snprintf(line, sizeof(line), "%u %s 0x%08x: snoop %llu ns%s, no-snoop %llu ns%s%s", i, kIoeLtrName[i], v,
		         ns(v & 0xFFFF), (v & 0x8000) ? " req" : "", ns(v >> 16), (v & 0x80000000u) ? " req" : "",
		         (ign >> i) & 1 ? " (ignored)" : "");
		if (OSString *s = OSString::withCString(line)) { arr->setObject(s); s->release(); }
	}
	setProperty("IOE PMC LTR at halt (IPs with a requirement)", arr);
	arr->release();
}
