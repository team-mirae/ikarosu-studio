// Names of the HID usages a keyboard sends (HID Usage Tables: Keyboard/Keypad 0x07, Consumer 0x0C, Generic
// Desktop 0x01, Button 0x09). JIS keys carry their legend as well.

let keyboardNames: [UInt32: String] = {
    var n: [UInt32: String] = [:]
    let letters = Array("ABCDEFGHIJKLMNOPQRSTUVWXYZ")
    for (i, c) in letters.enumerated() { n[UInt32(0x04 + i)] = String(c) }
    let digits = ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0"]
    for (i, d) in digits.enumerated() { n[UInt32(0x1E + i)] = d }
    let rest: [(UInt32, String)] = [
        (0x01, "ErrorRollOver"), (0x02, "POSTFail"), (0x03, "ErrorUndefined"),
        (0x28, "Enter"), (0x29, "Esc"), (0x2A, "Backspace"), (0x2B, "Tab"), (0x2C, "Space"),
        (0x2D, "- (JIS -)"), (0x2E, "= (JIS ^)"), (0x2F, "[ (JIS @)"), (0x30, "] (JIS [)"), (0x31, "\\"),
        (0x32, "Non-US # (JIS ])"), (0x33, "; (JIS ;)"), (0x34, "' (JIS :)"), (0x35, "` (JIS 半角/全角)"),
        (0x36, ","), (0x37, "."), (0x38, "/"), (0x39, "Caps Lock"),
        (0x46, "Print Screen"), (0x47, "Scroll Lock"), (0x48, "Pause"), (0x49, "Insert"), (0x4A, "Home"),
        (0x4B, "Page Up"), (0x4C, "Delete"), (0x4D, "End"), (0x4E, "Page Down"), (0x4F, "→"), (0x50, "←"),
        (0x51, "↓"), (0x52, "↑"), (0x53, "Num Lock"), (0x64, "Non-US \\"), (0x65, "Application"),
        (0x66, "Power"), (0x67, "Keypad ="),
        (0x7F, "Mute"), (0x80, "Volume Up"), (0x81, "Volume Down"),
        (0x87, "International1 (JIS ろ)"), (0x88, "International2 (JIS カタカナ)"), (0x89, "International3 (JIS ¥)"),
        (0x8A, "International4 (JIS 変換)"), (0x8B, "International5 (JIS 無変換)"),
        (0x90, "LANG1 (かな)"), (0x91, "LANG2 (英数)"),
        (0xE0, "Left Control"), (0xE1, "Left Shift"), (0xE2, "Left Alt/Option"), (0xE3, "Left GUI/Command"),
        (0xE4, "Right Control"), (0xE5, "Right Shift"), (0xE6, "Right Alt/Option"), (0xE7, "Right GUI/Command"),
    ]
    for (u, s) in rest { n[u] = s }
    for i in 0..<12 { n[UInt32(0x3A + i)] = "F\(i + 1)" }
    for i in 0..<12 { n[UInt32(0x68 + i)] = "F\(i + 13)" }
    let keypad = ["Keypad /", "Keypad *", "Keypad -", "Keypad +", "Keypad Enter", "Keypad 1", "Keypad 2",
                  "Keypad 3", "Keypad 4", "Keypad 5", "Keypad 6", "Keypad 7", "Keypad 8", "Keypad 9", "Keypad 0",
                  "Keypad ."]
    for (i, s) in keypad.enumerated() { n[UInt32(0x54 + i)] = s }
    return n
}()

let consumerNames: [UInt32: String] = [
    0x6F: "Brightness Up", 0x70: "Brightness Down", 0xB3: "Fast Forward", 0xB4: "Rewind", 0xB5: "Next Track",
    0xB6: "Previous Track", 0xB7: "Stop", 0xB8: "Eject", 0xCD: "Play/Pause", 0xE2: "Mute", 0xE9: "Volume Up",
    0xEA: "Volume Down", 0x183: "Media Select", 0x18A: "Mail", 0x192: "Calculator", 0x194: "My Computer",
    0x221: "WWW Search", 0x223: "WWW Home", 0x224: "WWW Back", 0x225: "WWW Forward", 0x226: "WWW Stop",
    0x227: "WWW Refresh", 0x22A: "WWW Favorites",
]

let desktopNames: [UInt32: String] = [
    0x30: "X", 0x31: "Y", 0x38: "Wheel", 0x81: "System Power Down", 0x82: "System Sleep", 0x83: "System Wake Up",
]

func usageName(page: UInt32, usage: UInt32) -> String {
    switch page {
    case 0x07: return keyboardNames[usage] ?? "Key"
    case 0x0C: return usage == 0x238 ? "AC Pan" : (consumerNames[usage] ?? "Consumer")
    case 0x01: return desktopNames[usage] ?? "Desktop"
    case 0x09: return "Button \(usage)"
    default: return "Usage"
    }
}

func usageLabel(page: UInt32, usage: UInt32) -> String {
    let code = page == 0x0C && usage > 0xFF ? String(format: "0x%02X:0x%03X", page, usage)
                                            : String(format: "0x%02X:0x%02X", page, usage)
    return "\(usageName(page: page, usage: usage))  \(code)"
}
