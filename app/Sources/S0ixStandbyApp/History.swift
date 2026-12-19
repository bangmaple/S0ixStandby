import Foundation
import os

let historyLog = Logger(subsystem: "com.labrouss.S0ixStandbyApp", category: "history")

/// One user sleep (from the sleep to the full wake), recorded by the app.
/// macOS keeps no per-sleep SLP_S0 figures, so History only covers sleeps
/// taken while the app was running.
struct SleepRecord: Codable, Identifiable, Hashable {
    var id: String
    var start: Date
    var end: Date
    var onAC: Bool
    var darkWakes: Int?
    /// SLP_S0 over the whole sleep: the kext's "Total residency us" at the
    /// sleep and after the wake, so every Deep Idle stretch counts.
    var slpS0Percent: Double?
    /// From the kext's last Deep Idle stretch (after the last dark wake).
    var pc10: Int?
    var s0i2: Double?
    var s0i3: Double?
    var wake: String?
    /// Battery percent before the sleep and two minutes after the wake (the
    /// value on pmset's wake line is the one from before the sleep).
    var batteryStart: Double?
    var batteryEnd: Double?
    /// Taken from pmset's log (a sleep the app didn't see): no SLP_S0 or
    /// substate figures, no drain.
    var fromLog: Bool?

    var hours: Double { end.timeIntervalSince(start) / 3600 }

    var deepest: String {
        if let s3 = s0i3, s3 > 0 { return "S0i3.0" }
        if let s2 = s0i2, s2 > 0 { return "S0i2.0" }
        if let p = slpS0Percent, p > 0 { return "SLP_S0" }
        if let pc = pc10, pc >= 90 { return "PC10" }
        if pc10 == nil { return "–" }
        return "shallow"
    }

    /// %/h, only on battery and for sleeps of an hour or more.
    var drainPerHour: Double? {
        guard !onAC, hours >= 1, let a = batteryStart, let b = batteryEnd, a >= b else { return nil }
        return (a - b) / hours
    }
}

/// What the app noted when the sleep began.
struct PendingSleep {
    var start: Date
    var totalResidencyUs: Double?
    var battery: Double?
    var onAC: Bool
}

/// pmset's log: sleeps since boot (for the status line) and the user sleeps
/// of the last two weeks (to backfill History).
enum PmsetLog {
    struct Result {
        var sinceBoot: SinceBoot?
        var sleeps: [SleepRecord] = []
    }

    // kext-audit: pmset's log only changes on power events, and reading it costs ~3 s CPU in pmset plus the
    // parse. The result is reused until a sleep/wake (invalidate()) or 15 min have passed.
    // `defaults write <app bundle id> legacyRefresh -bool YES` = old behaviour (re-read on every refresh).
    private static let cacheLock = NSLock()
    nonisolated(unsafe) private static var cached: (Result, Date)?
    static var legacy: Bool { UserDefaults.standard.bool(forKey: "legacyRefresh") }
    static func invalidate() { cacheLock.lock(); cached = nil; cacheLock.unlock() }

    static func read(days: Double = 14) -> Result {
        if !legacy {
            cacheLock.lock()
            let c = cached
            cacheLock.unlock()
            if let (r, t) = c, Date().timeIntervalSince(t) < 900 { return r }
        }
        let r = readNow(days: days)
        cacheLock.lock(); cached = (r, Date()); cacheLock.unlock()
        return r
    }

    private static func readNow(days: Double) -> Result {
        let out = Shell.run("/usr/bin/pmset", ["-g", "log"], timeout: 30)
        guard out.status == 0 else { return Result() }
        let f = DateFormatter()
        f.locale = Locale(identifier: "en_US_POSIX")
        f.dateFormat = "yyyy-MM-dd HH:mm:ss Z"
        let boot = Shell.bootTime()
        let since = Date().addingTimeInterval(-days * 86400)
        var sb = SinceBoot()
        var sleeps: [SleepRecord] = []
        var current: SleepRecord?
        var dark = 0

        let lg = legacy
        for raw in out.output.split(separator: "\n") {
            // every line used below has "Sleep" or "Wake" in it: skip the rest before the regex
            if !lg && !(raw.contains("Sleep") || raw.contains("Wake")) { continue }
            let line = String(raw)
            guard line.count > 26,
                  let m = Shell.match(#"^([0-9]{4}-[0-9]{2}-[0-9]{2} [0-9:]{8} [+-][0-9]{4})\s+(\S+)\s+(.*)$"#, in: line),
                  let t = f.date(from: m[1]) else { continue }
            let type = m[2], msg = m[3]

            if let b = boot, t >= b {
                if type == "Sleep" && msg.contains("Entering Sleep state") {
                    sb.sleeps += 1
                    if let s = Shell.match(#"([0-9]+) secs *$"#, in: msg), let v = Double(s[1]) { sb.hoursAsleep += v / 3600 }
                }
                if msg.contains("DarkWake from") { sb.darkWakes += 1 }
            }

            // One user sleep: from the first "Entering Sleep" after a full
            // wake to the next full wake; maintenance re-sleeps and dark
            // wakes in between belong to it.
            if type == "Sleep" && msg.contains("Entering Sleep state") {
                if current == nil {
                    current = SleepRecord(id: ISO8601DateFormatter().string(from: t), start: t, end: t,
                                          onAC: msg.contains("Using AC"))
                    current?.fromLog = true
                    dark = 0
                }
            } else if msg.contains("DarkWake from") {
                if current != nil { dark += 1 }
            } else if type == "Wake" && (msg.hasPrefix("Wake from") || msg.hasPrefix("DarkWake to FullWake")) {
                if var c = current {
                    c.end = t
                    c.darkWakes = dark
                    c.wake = Shell.match(#"due to ([^ ]+)"#, in: msg)?[1]
                    if c.start >= since && c.end > c.start { sleeps.append(c) }
                    current = nil
                }
            }
        }
        return Result(sinceBoot: boot == nil ? nil : sb, sleeps: sleeps)
    }
}

enum Battery {
    /// (percent, on AC) from AppleSmartBattery; nil on a desktop.
    static func read() -> (percent: Double, onAC: Bool)? {
        let p = KextReader.properties(ofClass: "AppleSmartBattery")
        guard !p.isEmpty else { return nil }
        let ac = (p["ExternalConnected"] as? Bool) ?? false
        if let raw = (p["AppleRawCurrentCapacity"] as? NSNumber)?.doubleValue,
           let max = (p["AppleRawMaxCapacity"] as? NSNumber)?.doubleValue, max > 0 {
            return (100 * raw / max, ac)
        }
        if let cur = (p["CurrentCapacity"] as? NSNumber)?.doubleValue,
           let max = (p["MaxCapacity"] as? NSNumber)?.doubleValue, max > 0 {
            return (max <= 100 ? cur : 100 * cur / max, ac)
        }
        return nil
    }
}

enum HistoryStore {
    static var url: URL {
        let base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        return base.appendingPathComponent("S0ixStandby", isDirectory: true)
            .appendingPathComponent("history.json")
    }

    static func load() -> [SleepRecord] {
        guard let data = try? Data(contentsOf: url) else { return [] }
        let d = JSONDecoder()
        d.dateDecodingStrategy = .iso8601
        return (try? d.decode([SleepRecord].self, from: data)) ?? []
    }

    static func save(_ records: [SleepRecord]) {
        let e = JSONEncoder()
        e.dateEncodingStrategy = .iso8601
        e.outputFormatting = [.prettyPrinted, .sortedKeys]
        guard let data = try? e.encode(Array(records.suffix(500))) else { return }
        try? FileManager.default.createDirectory(at: url.deletingLastPathComponent(),
                                                 withIntermediateDirectories: true)
        try? data.write(to: url, options: .atomic)
    }

    /// Dark wakes between two times, from pmset's log.
    static func darkWakes(from start: Date, to end: Date) -> Int? {
        let f = DateFormatter()
        f.locale = Locale(identifier: "en_US_POSIX")
        f.dateFormat = "yyyy-MM-dd HH:mm:ss"
        let a = f.string(from: start), b = f.string(from: end)
        let log = Shell.run("/usr/bin/pmset", ["-g", "log"], timeout: 30)
        guard log.status == 0 else { return nil }
        var n = 0
        for line in log.output.split(separator: "\n") where line.count >= 19 && line.contains("DarkWake from") {
            let t = String(line.prefix(19))
            if t >= a && t <= b { n += 1 }
        }
        return n
    }

    /// Adds sleeps from pmset's log the app didn't record itself (a record
    /// within 90 s of the same start counts as the same sleep).
    static func merge(_ records: [SleepRecord], with logged: [SleepRecord]) -> [SleepRecord] {
        var out = records
        for l in logged where !out.contains(where: { abs($0.start.timeIntervalSince(l.start)) < 90 }) {
            out.append(l)
        }
        return out.sorted { $0.start < $1.start }
    }

    /// Builds the record of a sleep that just ended.
    static func finish(_ p: PendingSleep, end: Date) -> SleepRecord {
        let k = KextReader.read()
        let s = SleepSummary.from(k, tscFrequency: Shell.sysctlUInt64("machdep.tsc.frequency"))
        var r = SleepRecord(id: ISO8601DateFormatter().string(from: p.start), start: p.start, end: end,
                            onAC: p.onAC)
        r.darkWakes = darkWakes(from: p.start, to: end)
        if let before = p.totalResidencyUs, let after = k.number("Total residency us"), after >= before {
            let span = end.timeIntervalSince(p.start)
            if span > 0 { r.slpS0Percent = min(100, 100 * (after - before) / 1_000_000 / span) }
        }
        r.pc10 = s.pc10
        r.s0i2 = s.s0i2
        r.s0i3 = s.s0i3
        r.wake = s.wake
        r.batteryStart = p.battery
        r.batteryEnd = Battery.read()?.percent
        return r
    }
}
