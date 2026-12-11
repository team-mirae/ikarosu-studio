// KeyLog: swallow a keyboard and log every event it sends (host tool for ikarosu-studio, any keyboard works).

import AppKit

func selfTest() -> Int32 {
    var fails = 0
    func check(_ c: Bool, _ what: String) { if !c { fails += 1; print("FAIL: \(what)") } }
    let log = EventLog(start: 0)
    // one report: A alone
    log.add(HIDValue(time: 1_000_000, page: 7, usage: 0x04, value: 1, device: "t"))
    log.flush()
    check(!log.lines.contains { $0.contains("⚠") }, "a single key is not flagged")
    check(log.heldSummary == "A", "A held")
    // one report pressing a whole column: flagged
    for u: UInt32 in [0x1E, 0x14, 0x1D, 0x35] {
        log.add(HIDValue(time: 2_000_000, page: 7, usage: u, value: 1, device: "t"))
    }
    log.flush()
    check(log.lines.last?.contains("⚠ 4 keys went down in one report") == true, "column spill flagged")
    // releases, repeated values, consumer and modifier names
    log.add(HIDValue(time: 3_000_000, page: 7, usage: 0x04, value: 0, device: "t"))
    log.add(HIDValue(time: 3_000_000, page: 7, usage: 0x04, value: 0, device: "t"))
    check(log.lines.filter { $0.contains("↑ A ") }.count == 1, "one release logged once")
    log.add(HIDValue(time: 4_000_000, page: 0x0C, usage: 0xE9, value: 1, device: "t"))
    check(log.lines.last?.contains("Volume Up  0x0C:0xE9") == true, "consumer name")
    check(usageLabel(page: 7, usage: 0x91) == "LANG2 (英数)  0x07:0x91", "JIS name")
    check(usageLabel(page: 7, usage: 0xE3) == "Left GUI/Command  0x07:0xE3", "modifier name")
    check(usageLabel(page: 0x0C, usage: 0x183) == "Media Select  0x0C:0x183", "3-digit consumer usage")
    log.add(HIDValue(time: 5_000_000, page: 1, usage: 0x30, value: -3, device: "t"))
    check(log.lines.last?.contains("X  0x01:0x30 -3") == true, "relative value")
    print("selftest: \(fails == 0 ? "ok" : "\(fails) failed")")
    return fails == 0 ? 0 : 1
}

if CommandLine.arguments.contains("--selftest") { exit(selfTest()) }

final class AppDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate {
    var window: NSWindow!
    let text = NSTextView()
    let status = NSTextField(labelWithString: "")
    let held = NSTextField(labelWithString: "")
    let picker = NSPopUpButton()
    let swallowBox = NSButton(checkboxWithTitle: "Swallow (seize: nothing reaches macOS)", target: nil, action: nil)
    let rawBox = NSButton(checkboxWithTitle: "Raw reports", target: nil, action: nil)
    var log: EventLog!
    var reader: HIDReader!
    var choices: [KeyboardChoice] = []

    func applicationDidFinishLaunching(_ n: Notification) {
        log = EventLog(start: clock_gettime_nsec_np(CLOCK_UPTIME_RAW))
        reader = HIDReader(log: log)
        buildWindow()
        log.onLine = { [weak self] line in self?.append(line) }
        reader.onStatus = { [weak self] s in self?.status.stringValue = s }
        reader.onChange = { [weak self] in self?.refresh() }
        if !HIDReader.requestAccess() {
            log.note("Input Monitoring not allowed yet: System Settings → Privacy & Security → Input Monitoring, allow KeyLog, then quit and reopen it.")
        }
        log.note("KeyLog started. Pick a keyboard; with Swallow on, it types nothing into macOS while this runs.")
        log.note("Each ↓/↑ line: report number, usage name and code. ⚠ marks a report that pressed several keys at once.")
        refresh()
        let studio = choices.first { $0.vid == 0x1209 && $0.pid == 0x494C }
        if let s = studio { select(s) }
    }

    func buildWindow() {
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 980, height: 680),
                          styleMask: [.titled, .closable, .resizable, .miniaturizable], backing: .buffered, defer: false)
        window.title = "KeyLog"
        window.delegate = self
        let v = NSView()
        window.contentView = v

        picker.target = self
        picker.action = #selector(pick)
        swallowBox.state = .on
        swallowBox.target = self
        swallowBox.action = #selector(toggleSwallow)
        rawBox.state = .on
        rawBox.target = self
        rawBox.action = #selector(toggleRaw)
        let release = NSButton(title: "Release", target: self, action: #selector(releaseKeyboard))
        let clear = NSButton(title: "Clear", target: self, action: #selector(clearLog))
        let copy = NSButton(title: "Copy log", target: self, action: #selector(copyLog))
        let save = NSButton(title: "Save…", target: self, action: #selector(saveLog))
        let bar = NSStackView(views: [picker, swallowBox, rawBox, release, clear, copy, save])
        bar.spacing = 10

        status.font = .boldSystemFont(ofSize: 12)
        status.lineBreakMode = .byTruncatingTail
        held.font = .monospacedSystemFont(ofSize: 12, weight: .regular)

        let scroll = NSScrollView()
        scroll.hasVerticalScroller = true
        scroll.documentView = text
        text.isEditable = false
        text.isSelectable = true
        text.font = .monospacedSystemFont(ofSize: 11, weight: .regular)
        text.autoresizingMask = [.width]
        text.isVerticallyResizable = true
        text.textContainer?.widthTracksTextView = true

        for w in [bar, status, held, scroll] as [NSView] {
            w.translatesAutoresizingMaskIntoConstraints = false
            v.addSubview(w)
        }
        NSLayoutConstraint.activate([
            bar.topAnchor.constraint(equalTo: v.topAnchor, constant: 10),
            bar.leadingAnchor.constraint(equalTo: v.leadingAnchor, constant: 10),
            bar.trailingAnchor.constraint(lessThanOrEqualTo: v.trailingAnchor, constant: -10),
            status.topAnchor.constraint(equalTo: bar.bottomAnchor, constant: 8),
            status.leadingAnchor.constraint(equalTo: v.leadingAnchor, constant: 12),
            status.trailingAnchor.constraint(equalTo: v.trailingAnchor, constant: -12),
            held.topAnchor.constraint(equalTo: status.bottomAnchor, constant: 4),
            held.leadingAnchor.constraint(equalTo: v.leadingAnchor, constant: 12),
            held.trailingAnchor.constraint(equalTo: v.trailingAnchor, constant: -12),
            scroll.topAnchor.constraint(equalTo: held.bottomAnchor, constant: 8),
            scroll.leadingAnchor.constraint(equalTo: v.leadingAnchor),
            scroll.trailingAnchor.constraint(equalTo: v.trailingAnchor),
            scroll.bottomAnchor.constraint(equalTo: v.bottomAnchor),
        ])
        window.center()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }

    func append(_ line: String) {
        let attrs: [NSAttributedString.Key: Any] = [
            .font: NSFont.monospacedSystemFont(ofSize: 11, weight: .regular),
            .foregroundColor: line.contains("⚠") ? NSColor.systemOrange :
                line.contains(" raw id ") ? NSColor.secondaryLabelColor : NSColor.labelColor,
        ]
        text.textStorage?.append(NSAttributedString(string: line + "\n", attributes: attrs))
        text.scrollToEndOfDocument(nil)
    }

    func refresh() {
        let current = reader.choice
        choices = reader.keyboards()
        picker.removeAllItems()
        picker.addItem(withTitle: "— choose a keyboard —")
        for c in choices { picker.addItem(withTitle: c.label) }
        if let c = current, let i = choices.firstIndex(of: c) { picker.selectItem(at: i + 1) }
        held.stringValue = "Held now: " + (log.heldSummary.isEmpty ? "nothing" : log.heldSummary)
    }

    func select(_ c: KeyboardChoice?) {
        reader.select(c, swallow: swallowBox.state == .on)
        refresh()
    }

    @objc func pick() {
        let i = picker.indexOfSelectedItem
        select(i >= 1 && i - 1 < choices.count ? choices[i - 1] : nil)
    }
    @objc func toggleSwallow() { select(reader.choice) }
    @objc func toggleRaw() { reader.showRaw = rawBox.state == .on }
    @objc func releaseKeyboard() {
        reader.select(nil, swallow: false)
        status.stringValue = "Released: no keyboard is being read."
        refresh()
    }
    @objc func clearLog() {
        log.clear()
        text.string = ""
    }
    @objc func copyLog() {
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(log.lines.joined(separator: "\n"), forType: .string)
        log.note("— log copied to the clipboard")
    }
    @objc func saveLog() {
        let p = NSSavePanel()
        p.nameFieldStringValue = "keylog.txt"
        if p.runModal() == .OK, let url = p.url {
            try? log.lines.joined(separator: "\n").write(to: url, atomically: true, encoding: .utf8)
        }
    }

    func windowWillClose(_ n: Notification) {
        reader.releaseAll()
        NSApp.terminate(nil)
    }
    func applicationWillTerminate(_ n: Notification) { reader.releaseAll() }
}

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.setActivationPolicy(.regular)
let menu = NSMenu()
let appItem = NSMenuItem()
menu.addItem(appItem)
let appMenu = NSMenu()
appMenu.addItem(withTitle: "Quit KeyLog (releases the keyboard)", action: #selector(NSApplication.terminate(_:)),
                keyEquivalent: "q")
appItem.submenu = appMenu
app.mainMenu = menu
app.run()
