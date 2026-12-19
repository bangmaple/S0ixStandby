import Foundation

/// Runs a command and returns its combined output. Called off the main thread.
enum Shell {
    struct Result {
        let status: Int32
        let output: String
    }

    private final class Buffer {
        var data = Data()
    }

    static func run(_ path: String, _ arguments: [String] = [],
                    environment: [String: String] = [:], timeout: TimeInterval = 60) -> Result {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: path)
        process.arguments = arguments
        var env = ProcessInfo.processInfo.environment
        for (key, value) in environment { env[key] = value }
        process.environment = env

        let pipe = Pipe()
        process.standardOutput = pipe
        process.standardError = pipe
        do {
            try process.run()
        } catch {
            return Result(status: -1, output: "\(error.localizedDescription)")
        }

        // Read on another thread so a full pipe can't block the child.
        let buffer = Buffer()
        let done = DispatchSemaphore(value: 0)
        let handle = pipe.fileHandleForReading
        DispatchQueue.global(qos: .utility).async {
            buffer.data = handle.readDataToEndOfFile()
            done.signal()
        }
        if done.wait(timeout: .now() + timeout) == .timedOut {
            process.terminate()
            _ = done.wait(timeout: .now() + 2)
        }
        process.waitUntilExit()
        return Result(status: process.terminationStatus,
                      output: String(decoding: buffer.data, as: UTF8.self))
    }

    /// First regex match's capture groups (group 0 = whole match).
    // kext-audit: compiled patterns are cached (PmsetLog compiled one per line of a ~76k-line log every refresh).
    private static let reLock = NSLock()
    nonisolated(unsafe) private static var reCache: [String: NSRegularExpression] = [:]
    static func regex(_ pattern: String) -> NSRegularExpression? {
        reLock.lock(); defer { reLock.unlock() }
        if let r = reCache[pattern] { return r }
        guard let r = try? NSRegularExpression(pattern: pattern) else { return nil }
        reCache[pattern] = r
        return r
    }

    static func match(_ pattern: String, in text: String) -> [String]? {
        guard let re = regex(pattern),
              let m = re.firstMatch(in: text, range: NSRange(text.startIndex..., in: text)) else { return nil }
        return (0..<m.numberOfRanges).map { i in
            guard let r = Range(m.range(at: i), in: text) else { return "" }
            return String(text[r])
        }
    }

    static func sysctlString(_ name: String) -> String? {
        var size = 0
        guard sysctlbyname(name, nil, &size, nil, 0) == 0, size > 0 else { return nil }
        var buf = [CChar](repeating: 0, count: size)
        guard sysctlbyname(name, &buf, &size, nil, 0) == 0 else { return nil }
        return String(cString: buf)
    }

    static func bootTime() -> Date? {
        var tv = timeval()
        var size = MemoryLayout<timeval>.size
        guard sysctlbyname("kern.boottime", &tv, &size, nil, 0) == 0, tv.tv_sec > 0 else { return nil }
        return Date(timeIntervalSince1970: TimeInterval(tv.tv_sec))
    }

    static func sysctlUInt64(_ name: String) -> UInt64? {
        var value: UInt64 = 0
        var size = MemoryLayout<UInt64>.size
        guard sysctlbyname(name, &value, &size, nil, 0) == 0 else { return nil }
        return value
    }
}
