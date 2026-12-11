// The log model, kept free of IOKit and AppKit so the self-test can drive it.
//
// macOS hands over a report as a series of element values that share one timestamp. Values are grouped by
// timestamp into "reports"; a report that presses more than one key is flagged: on a keyboard that should send one
// key per press, that is the spill this tool is for.

import Foundation

struct HIDValue {
    var time: UInt64 // nanoseconds
    var page: UInt32
    var usage: UInt32
    var value: Int
    var device: String
}

final class EventLog {
    private(set) var lines: [String] = []
    private(set) var down: [String: (page: UInt32, usage: UInt32)] = [:] // key -> usage, for "held now"
    private var groupTime: UInt64?
    private var groupDowns: [String] = []
    private var groupStartLine = 0
    private var reportNo = 0
    private let start: UInt64
    var onLine: ((String) -> Void)?

    init(start: UInt64) { self.start = start }

    private func stamp(_ t: UInt64) -> String {
        let ms = Double(t &- start) / 1_000_000
        return String(format: "%10.3f", ms / 1000)
    }

    func note(_ s: String, time: UInt64? = nil) {
        let line = "\(stamp(time ?? start))  \(s)"
        lines.append(line)
        onLine?(line)
    }

    /// Closes the current report group, flagging it if it pressed more than one key.
    func flush() {
        if groupDowns.count > 1 {
            note("⚠ \(groupDowns.count) keys went down in one report: \(groupDowns.joined(separator: ", "))",
                 time: groupTime)
        }
        groupTime = nil
        groupDowns = []
    }

    func add(_ v: HIDValue) {
        let isKeyish = v.page == 0x07 || v.page == 0x09 || v.page == 0x0C ||
            (v.page == 0x01 && (0x81...0x83).contains(v.usage))
        if v.page == 0x07 && v.usage < 0x04 && v.usage != 0x01 { return } // reserved slots
        if v.page == 0x07 && v.usage == 0xFFFF_FFFF { return }
        if groupTime != v.time {
            flush()
            groupTime = v.time
            reportNo += 1
        }
        let key = "\(v.page):\(v.usage)"
        if isKeyish {
            if v.value != 0 {
                if down[key] != nil { return }
                down[key] = (v.page, v.usage)
                groupDowns.append(usageName(page: v.page, usage: v.usage))
                note(String(format: "#%-5d ↓ %@   %@", reportNo, usageLabel(page: v.page, usage: v.usage), v.device),
                     time: v.time)
            } else {
                if down.removeValue(forKey: key) == nil { return }
                note(String(format: "#%-5d ↑ %@", reportNo, usageLabel(page: v.page, usage: v.usage)), time: v.time)
            }
        } else if v.value != 0 {
            note(String(format: "#%-5d %@ %+d", reportNo, usageLabel(page: v.page, usage: v.usage), v.value),
                 time: v.time)
        }
    }

    func raw(_ bytes: [UInt8], reportID: UInt32, time: UInt64, device: String) {
        let hex = bytes.map { String(format: "%02x", $0) }.joined(separator: " ")
        note("   raw id \(reportID) [\(bytes.count)] \(hex)   \(device)", time: time)
    }

    var heldSummary: String {
        down.values.sorted { ($0.page, $0.usage) < ($1.page, $1.usage) }
            .map { usageName(page: $0.page, usage: $0.usage) }.joined(separator: " + ")
    }

    func clear() {
        lines = []
        groupTime = nil
        groupDowns = []
    }
}
