// IOKit side: find keyboards, seize (or listen to) every input interface of the chosen USB device, and feed the
// log. Seizing (kIOHIDOptionsTypeSeizeDevice) means macOS gets nothing from those interfaces: no keys, shortcuts,
// media or power keys reach the system until they are released.

import Foundation
import IOKit
import IOKit.hid

struct KeyboardChoice: Hashable {
    var vid: Int
    var pid: Int
    var name: String
    var label: String { String(format: "%@ (%04X:%04X)", name, vid, pid) }
}

private func intProp(_ d: IOHIDDevice, _ key: String) -> Int {
    (IOHIDDeviceGetProperty(d, key as CFString) as? NSNumber)?.intValue ?? 0
}

private func strProp(_ d: IOHIDDevice, _ key: String) -> String {
    IOHIDDeviceGetProperty(d, key as CFString) as? String ?? "?"
}

/// Interfaces worth reading: keyboards, mice, consumer and system controls. Vendor pages (0xFF00 bada-tide, 0xFF60
/// Vial) are left alone so other tools keep working.
private func isInputInterface(_ d: IOHIDDevice) -> Bool {
    let page = intProp(d, kIOHIDPrimaryUsagePageKey)
    return page == 0x01 || page == 0x0C
}

final class HIDReader {
    let log: EventLog
    var onStatus: ((String) -> Void)?
    var onChange: (() -> Void)?
    private let manager = IOHIDManagerCreate(kCFAllocatorDefault, IOOptionBits(kIOHIDOptionsTypeNone))
    private var opened: [IOHIDDevice] = []
    private var buffers: [UnsafeMutablePointer<UInt8>] = []
    private(set) var choice: KeyboardChoice?
    private(set) var swallow = true
    private var flushScheduled = false

    init(log: EventLog) {
        self.log = log
        IOHIDManagerSetDeviceMatching(manager, nil)
        let ctx = Unmanaged.passUnretained(self).toOpaque()
        IOHIDManagerRegisterDeviceMatchingCallback(manager, { ctx, _, _, device in
            let me = Unmanaged<HIDReader>.fromOpaque(ctx!).takeUnretainedValue()
            me.deviceAppeared(device)
        }, ctx)
        IOHIDManagerRegisterDeviceRemovalCallback(manager, { ctx, _, _, device in
            let me = Unmanaged<HIDReader>.fromOpaque(ctx!).takeUnretainedValue()
            me.deviceGone(device)
        }, ctx)
        IOHIDManagerScheduleWithRunLoop(manager, CFRunLoopGetMain(), CFRunLoopMode.defaultMode.rawValue)
        IOHIDManagerOpen(manager, IOOptionBits(kIOHIDOptionsTypeNone))
    }

    static func requestAccess() -> Bool { IOHIDRequestAccess(kIOHIDRequestTypeListenEvent) }

    func keyboards() -> [KeyboardChoice] {
        guard let set = IOHIDManagerCopyDevices(manager) as? Set<IOHIDDevice> else { return [] }
        var out = Set<KeyboardChoice>()
        for d in set where intProp(d, kIOHIDPrimaryUsagePageKey) == 0x01 && intProp(d, kIOHIDPrimaryUsageKey) == 0x06 {
            out.insert(KeyboardChoice(vid: intProp(d, kIOHIDVendorIDKey), pid: intProp(d, kIOHIDProductIDKey),
                                      name: strProp(d, kIOHIDProductKey)))
        }
        return out.sorted { $0.label < $1.label }
    }

    private func matches(_ d: IOHIDDevice) -> Bool {
        guard let c = choice else { return false }
        return intProp(d, kIOHIDVendorIDKey) == c.vid && intProp(d, kIOHIDProductIDKey) == c.pid && isInputInterface(d)
    }

    func select(_ c: KeyboardChoice?, swallow: Bool) {
        releaseAll()
        choice = c
        self.swallow = swallow
        guard c != nil, let set = IOHIDManagerCopyDevices(manager) as? Set<IOHIDDevice> else {
            onStatus?("No keyboard selected.")
            return
        }
        for d in set where matches(d) { open(d) }
        report()
    }

    private func report() {
        guard let c = choice else { return }
        if opened.isEmpty {
            onStatus?("Could not open \(c.label). Allow Input Monitoring (System Settings → Privacy & Security), then reopen the app.")
        } else if swallow {
            onStatus?("SWALLOWING \(c.label): macOS receives nothing from it (\(opened.count) interfaces). Release or quit to give it back.")
        } else {
            onStatus?("LISTENING to \(c.label) (\(opened.count) interfaces): keys still reach macOS.")
        }
        onChange?()
    }

    private func open(_ d: IOHIDDevice) {
        if opened.contains(where: { $0 === d }) { return }
        var rc = IOHIDDeviceOpen(d, IOOptionBits(swallow ? kIOHIDOptionsTypeSeizeDevice : kIOHIDOptionsTypeNone))
        let page = intProp(d, kIOHIDPrimaryUsagePageKey), usage = intProp(d, kIOHIDPrimaryUsageKey)
        if rc != kIOReturnSuccess && swallow {
            log.note(String(format: "⚠ could not seize interface %02X:%02X (IOReturn 0x%08X)%@", page, usage, rc,
                            rc == kIOReturnExclusiveAccess ? ": another program (Karabiner-Elements?) holds it" : ""))
            rc = IOHIDDeviceOpen(d, IOOptionBits(kIOHIDOptionsTypeNone))
            if rc == kIOReturnSuccess { log.note("   listening to it instead: its keys still reach macOS") }
        }
        guard rc == kIOReturnSuccess else {
            log.note(String(format: "⚠ could not open interface %02X:%02X (IOReturn 0x%08X)", page, usage, rc))
            return
        }
        opened.append(d)
        let ctx = Unmanaged.passUnretained(self).toOpaque()
        IOHIDDeviceRegisterInputValueCallback(d, { ctx, _, sender, value in
            let me = Unmanaged<HIDReader>.fromOpaque(ctx!).takeUnretainedValue()
            me.value(value)
        }, ctx)
        let size = max(intProp(d, kIOHIDMaxInputReportSizeKey), 64)
        let buf = UnsafeMutablePointer<UInt8>.allocate(capacity: size)
        buffers.append(buf)
        IOHIDDeviceRegisterInputReportWithTimeStampCallback(d, buf, size, { ctx, _, sender, _, id, report, len, ts in
            let me = Unmanaged<HIDReader>.fromOpaque(ctx!).takeUnretainedValue()
            let bytes = Array(UnsafeBufferPointer(start: report, count: len))
            me.rawReport(bytes, id: id, time: ts)
        }, ctx)
        IOHIDDeviceScheduleWithRunLoop(d, CFRunLoopGetMain(), CFRunLoopMode.defaultMode.rawValue)
        log.note(String(format: "%@ interface %02X:%02X (%@)", swallow && rc == kIOReturnSuccess ? "seized" : "opened",
                        page, usage, page == 0x01 && usage == 0x06 ? "keyboard" :
                            page == 0x0C ? "consumer" : page == 0x01 && usage == 0x02 ? "mouse" : "other"))
    }

    var showRaw = true
    private var timebase: mach_timebase_info_data_t = {
        var t = mach_timebase_info_data_t()
        mach_timebase_info(&t)
        return t
    }()

    private func ns(_ abs: UInt64) -> UInt64 { abs * UInt64(timebase.numer) / UInt64(timebase.denom) }

    private func value(_ v: IOHIDValue) {
        let e = IOHIDValueGetElement(v)
        let page = IOHIDElementGetUsagePage(e), usage = IOHIDElementGetUsage(e)
        let len = IOHIDValueGetLength(v)
        guard len <= 4 else { return } // byte-buffer elements (vendor data) are only in the raw line
        let val = IOHIDValueGetIntegerValue(v)
        let dev = choice.map { String(format: "%04X:%04X", $0.vid, $0.pid) } ?? ""
        log.add(HIDValue(time: ns(IOHIDValueGetTimeStamp(v)), page: page, usage: usage, value: val, device: dev))
        scheduleFlush()
    }

    private func rawReport(_ bytes: [UInt8], id: UInt32, time: UInt64) {
        guard showRaw else { return }
        let dev = choice.map { String(format: "%04X:%04X", $0.vid, $0.pid) } ?? ""
        log.raw(bytes, reportID: id, time: ns(time), device: dev)
    }

    private func scheduleFlush() {
        if flushScheduled { return }
        flushScheduled = true
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            self.flushScheduled = false
            self.log.flush()
            self.onChange?()
        }
    }

    func releaseAll() {
        for d in opened {
            IOHIDDeviceUnscheduleFromRunLoop(d, CFRunLoopGetMain(), CFRunLoopMode.defaultMode.rawValue)
            IOHIDDeviceClose(d, IOOptionBits(kIOHIDOptionsTypeNone))
        }
        if !opened.isEmpty { log.note("released \(opened.count) interfaces: the keyboard types into macOS again") }
        opened = []
        for b in buffers { b.deallocate() }
        buffers = []
    }

    private func deviceAppeared(_ d: IOHIDDevice) {
        onChange?()
        if matches(d) {
            log.note("+ \(choice!.label) connected")
            open(d)
            report()
        }
    }

    private func deviceGone(_ d: IOHIDDevice) {
        if let i = opened.firstIndex(where: { $0 === d }) {
            opened.remove(at: i)
            log.note("− \(choice?.label ?? "device") interface removed")
            report()
        }
        onChange?()
    }
}
