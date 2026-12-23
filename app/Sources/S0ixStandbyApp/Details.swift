import Foundation
import IOKit
import SwiftUI

/// Everything s0ix-status.sh shows, grouped the same way: every property the
/// kext publishes, plus WhateverXe's retained-GT flag from the registry root.
enum DetailSections {
    struct Block: Identifiable {
        let id: String
        let keys: [String]
        let note: String?
    }

    static let all: [Block] = [
        Block(id: "Sleep measurement", keys: [
            "Last sleep type", "Sleep count", "Last DSM entry/exit", "Last LPM substates",
            "Last C-state percent", "Last halt C-state percent", "Last residency us", "Total residency us",
            "Last residency ticks", "Last TSC ticks", "Last halt TSC ticks", "Last action span ns",
            "Residency counter address", "Residency counter frequency", "Residency counter at start",
            "Residency counter at wake", "LPIT source", "LPIT status", "C-state meter"], note: nil),
        Block(id: "SLP_S0 blockers", keys: [
            "SLP_S0 blocker report", "Last SLP_S0 blockers at halt", "Live SLP_S0 blockers",
            "Last gating status at halt", "LTR ignore", "LTR ignore last sleep"],
                note: "Live blockers are taken every 10 s while awake, when many blocks are normally on."),
        Block(id: "Wake", keys: [
            "Last wake source", "Wake GPEs armed during halt", "PM1_EN during halt", "Power button",
            "Power button device", "Lid device", "EC wake", "EC GPE at last halt", "EC GPE now", "EC wakes",
            "AC RTC wake block", "AC RTC wake blocks", "On AC (last check)", "Battery full state"], note: nil),
        Block(id: "Devices", keys: [
            "Wi-Fi driver", "Wi-Fi PCI PM", "Wi-Fi PCI power state", "HDA PCI PM", "HDA PCI power state",
            "ISH PCI PM", "ISH PCI power state", "SOL PCI PM", "SOL PCI power state", "LAN PCI PM",
            "LAN PCI power state", "RTS522A PM", "RTS524A PM", "RTS525A PM", "D3 unbound devices", "D3 devices",
            "PCI-PM L1.2 (sleep)", "PCI-PM L1.2 last sleep"], note: nil),
        Block(id: "GPU", keys: [
            "GPU", "GPU state after sleep", "GPU reset", "GPU reset count", "GPU retained count",
            "GPU registers at sleep", "GPU registers at wake", "GPU NVRAM record"], note: nil),
        Block(id: "Display power (DMC / DC states)", keys: [
            "Display DMC firmware", "Display DMC at sleep", "Display DMC at wake action",
            "Display power at sleep", "Display power at wake", "Display power 15 s after wake",
            "Display power now", "Display refclk workaround"], note: nil),
        Block(id: "PCIe link PM and PMC LTR", keys: [
            "PCIe link PM (awake)", "PCIe link PM at sleep", "PMC LTR at halt (IPs with a requirement)",
            "PMC page address", "PMC page at boot", "PMC page at halt", "PMC page after halt"],
                note: "Filled with the -s0ixpcidump (links, LTR) and -s0ixpmcdump (PMC page) boot-args."),
        Block(id: "_DSM, CPU and HPET", keys: [
            "DSM enabled", "DSM function filter", "DSM Intel mask", "DSM Microsoft mask", "DSM AMD mask",
            "CPU model", "PKG_CST_CONFIG_CONTROL", "Last 0xE2 at sleep", "HPET comparator fix",
            "Deep Idle"], note: nil),
        Block(id: "Sleep trace", keys: ["Sleep trace", "Sleep trace now", "CMOS bytes reading 0x00"],
                note: "Set with s0ixtrace=0xNN; see docs/SLEEP-TRACE.md."),
        Block(id: "Recent log", keys: ["Recent log"], note: "The kext's last lines; -s0ixdbg adds per-sleep detail."),
    ]

    /// Keys that are IOKit plumbing or too big to show as text.
    static func hidden(_ key: String) -> Bool {
        key == "S0ixPlatforms" || key.hasPrefix("IO") || key.hasPrefix("CFBundle") || key.hasPrefix("OSBundle")
    }

    static func describe(_ value: Any) -> String {
        if let s = value as? String { return s }
        if let n = value as? NSNumber {
            if CFGetTypeID(n) == CFBooleanGetTypeID() { return n.boolValue ? "Yes" : "No" }
            return n.stringValue
        }
        if let a = value as? [Any] { return a.map(describe).joined(separator: "\n") }
        if let d = value as? [String: Any] {
            return d.keys.sorted().map { "\($0) = \(describe(d[$0]!))" }.joined(separator: ", ")
        }
        if let data = value as? Data { return data.map { String(format: "%02x", $0) }.joined() }
        return "\(value)"
    }

    /// WhateverXe publishes TGLS0SleepHookRouted on the registry root.
    static func whateverXeHook() -> String {
        let root = IORegistryGetRootEntry(kIOMainPortDefault)
        guard root != 0 else { return "not reported" }
        defer { IOObjectRelease(root) }
        guard let v = IORegistryEntryCreateCFProperty(root, "TGLS0SleepHookRouted" as CFString,
                                                      kCFAllocatorDefault, 0)?.takeRetainedValue() else {
            return "not reported"
        }
        return describe(v)
    }
}

struct DetailsView: View {
    @EnvironmentObject private var model: AppModel
    @State private var filter = ""
    @State private var collapsed: Set<String> = ["Sleep trace", "_DSM, CPU and HPET"]

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Details").font(.largeTitle.bold())
            Text("Everything the kext reports, as in s0ix-status.sh. Values are selectable for copying.")
                .foregroundStyle(.secondary)
            TextField("Filter properties", text: $filter)
                .textFieldStyle(.roundedBorder)
                .frame(maxWidth: 360)

            if model.props.isEmpty {
                Label("S0ixStandby isn't loaded, so there is nothing to show.", systemImage: "exclamationmark.triangle")
                    .foregroundStyle(Theme.warn)
            }

            ForEach(sections) { section in
                let rows = rowsFor(section)
                if !rows.isEmpty {
                    GroupBox {
                        DisclosureGroup(isExpanded: binding(section.id)) {
                            VStack(alignment: .leading, spacing: 8) {
                                if let n = section.note {
                                    Text(n).font(.caption).foregroundStyle(.secondary)
                                }
                                ForEach(rows, id: \.0) { row in
                                    PropertyRow(key: row.0, value: row.1)
                                }
                            }
                            .padding(.top, 6)
                        } label: {
                            Text(section.id).font(.headline)
                        }
                        .padding(4)
                    }
                }
            }
        }
    }

    /// The fixed sections plus "Other properties" for anything new.
    private var sections: [DetailSections.Block] {
        let known = Set(DetailSections.all.flatMap { $0.keys })
        let other = model.props.keys.filter { !known.contains($0) && !DetailSections.hidden($0) }.sorted()
        var s = DetailSections.all
        if !other.isEmpty { s.append(.init(id: "Other properties", keys: other, note: nil)) }
        return s
    }

    private func rowsFor(_ section: DetailSections.Block) -> [(String, String)] {
        var rows: [(String, String)] = []
        for key in section.keys {
            var text: String?
            if key == "Deep Idle" {
                text = model.setup.deepIdleSupported
                    ? "supported (sleep type \(model.setup.sleepType.map { String($0) } ?? "?"))" : "not supported"
            } else if let v = model.props[key] {
                text = DetailSections.describe(v)
            }
            guard let t = text else { continue }
            if !filter.isEmpty && !key.localizedCaseInsensitiveContains(filter)
                && !t.localizedCaseInsensitiveContains(filter) { continue }
            rows.append((key, t))
        }
        if section.id == "GPU" {
            let hook = model.gpuHook
            if filter.isEmpty || "TGLS0SleepHookRouted".localizedCaseInsensitiveContains(filter) {
                rows.append(("WhateverXe retained-GT hook (TGLS0SleepHookRouted)", hook))
            }
        }
        return rows
    }

    private func binding(_ id: String) -> Binding<Bool> {
        Binding(get: { !collapsed.contains(id) || !filter.isEmpty },
                set: { open in if open { collapsed.remove(id) } else { collapsed.insert(id) } })
    }
}

struct PropertyRow: View {
    let key: String
    let value: String

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(key).font(.caption).foregroundStyle(.secondary)
            Text(value)
                .font(.system(.callout, design: value.contains("\n") || value.count > 60 ? Font.Design.monospaced : Font.Design.default))
                .textSelection(.enabled)
                .fixedSize(horizontal: false, vertical: true)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

/// Package and core C-states of the last sleep, as bars.
struct CStatesPanel: View {
    let props: [String: Any]

    private static let order = ["PC10", "PC9", "PC8", "PC7", "PC6", "PC3", "PC2"]

    var body: some View {
        let pkg = props["Last C-state percent"] as? [String: Any] ?? [:]
        let halt = props["Last halt C-state percent"] as? [String: Any] ?? [:]
        GroupBox {
            VStack(alignment: .leading, spacing: 10) {
                Text("C-states").font(.headline)
                if pkg.isEmpty && halt.isEmpty {
                    Text("No C-state figures yet.").font(.callout).foregroundStyle(.secondary)
                } else {
                    Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 6) {
                        GridRow {
                            Text("Package, % of sleep").font(.caption).foregroundStyle(.secondary)
                            Text("")
                            Text("Boot core, % of halt").font(.caption).foregroundStyle(.secondary)
                        }
                        GridRow {
                            VStack(alignment: .leading, spacing: 4) {
                                ForEach(Self.order, id: \.self) { k in
                                    if let v = (pkg[k] as? NSNumber)?.doubleValue { PercentBar(label: k, value: v) }
                                }
                            }
                            Divider()
                            VStack(alignment: .leading, spacing: 4) {
                                ForEach(["CC7 (boot core)", "CC6 (boot core)"], id: \.self) { k in
                                    if let v = (halt[k] as? NSNumber)?.doubleValue {
                                        PercentBar(label: String(k.prefix(3)), value: v)
                                    }
                                }
                            }
                        }
                    }
                }
            }
            .padding(6)
            .frame(maxWidth: .infinity, alignment: .leading)
        }
    }
}

struct PercentBar: View {
    let label: String
    let value: Double

    var body: some View {
        HStack(spacing: 8) {
            Text(label).font(.caption.monospacedDigit()).frame(width: 40, alignment: .leading)
            GeometryReader { g in
                ZStack(alignment: .leading) {
                    Capsule().fill(Color.secondary.opacity(0.18))
                    Capsule().fill(Theme.s0i3).frame(width: g.size.width * min(1, max(0, value / 100)))
                }
            }
            .frame(width: 140, height: 8)
            Text("\(Int(value.rounded())) %").font(.caption.monospacedDigit()).frame(width: 44, alignment: .trailing)
        }
        .accessibilityElement(children: .combine)
    }
}
