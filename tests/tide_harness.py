"""A bada-tide v2.1 harness written from team-mirae/ikarosu docs/tide.md with the Python standard library only,
driving the firmware's tide core (tests/build/tide_cli). Independent of the C code: its own ChaCha20 (RFC 8439),
hashlib's SHA-256 and hmac. Run: python3 -I tide_harness.py build/tide_cli"""
import hashlib, hmac, os, struct, subprocess, sys

fails = checks = 0
def check(cond, what):
    global fails, checks
    checks += 1
    if not cond:
        fails += 1
        print("FAIL:", what)

def rotl(x, n): return ((x << n) | (x >> (32 - n))) & 0xffffffff
def chacha20(key, nonce, data, counter=0):
    def qr(s, a, b, c, d):
        s[a] = (s[a] + s[b]) & 0xffffffff; s[d] = rotl(s[d] ^ s[a], 16)
        s[c] = (s[c] + s[d]) & 0xffffffff; s[b] = rotl(s[b] ^ s[c], 12)
        s[a] = (s[a] + s[b]) & 0xffffffff; s[d] = rotl(s[d] ^ s[a], 8)
        s[c] = (s[c] + s[d]) & 0xffffffff; s[b] = rotl(s[b] ^ s[c], 7)
    out = bytearray()
    for blk in range((len(data) + 63) // 64):
        st = [0x61707865, 0x3320646e, 0x79622d32, 0x6b206574] + list(struct.unpack("<8I", key)) + \
             [counter + blk] + list(struct.unpack("<3I", nonce))
        x = st[:]
        for _ in range(10):
            qr(x, 0, 4, 8, 12); qr(x, 1, 5, 9, 13); qr(x, 2, 6, 10, 14); qr(x, 3, 7, 11, 15)
            qr(x, 0, 5, 10, 15); qr(x, 1, 6, 11, 12); qr(x, 2, 7, 8, 13); qr(x, 3, 4, 9, 14)
        ks = struct.pack("<16I", *[(a + b) & 0xffffffff for a, b in zip(x, st)])
        chunk = data[blk * 64:(blk + 1) * 64]
        out += bytes(a ^ b for a, b in zip(chunk, ks))
    return bytes(out)

# RFC 8439 2.4.2 self-check of the harness's own ChaCha20
_k = bytes(range(32)); _n = bytes.fromhex("000000000000004a00000000")
check(chacha20(_k, _n, b"Ladies and Gentlemen", 1).hex().startswith("6e2e359a2568f980"), "harness chacha20")

def H(key, *parts): return hmac.new(key, b"".join(parts), hashlib.sha256).digest()

cli = subprocess.Popen([sys.argv[1]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
def cmd(s):
    cli.stdin.write(s + "\n"); cli.stdin.flush()
    return cli.stdout.readline().strip()
def req(sub, payload=b""):
    r = cmd("REQ " + (bytes([0xAA, 0xAA, 0xF1, sub, len(payload)]) + payload).hex())
    if r == "NONE":
        return None
    b = bytes.fromhex(r)
    check(b[:3] == b"\x55\x55\xf1" and b[4] == sub, "reply framing for sub %02x" % sub)
    return b[3], b[6:6 + b[5]]

t = 1000
cmd("TIME %d" % t)
K = os.urandom(32)

# --- pair: presence needed first, then granted
cmd("PRESENCE 0")
st, d = req(0x20, K); check(st == 5 and d == b"", "pair needs the presence chord")
cmd("PRESENCE 1")
st, d = req(0x20, K); check(st == 0 and d == b"\x00", "pair -> slot 0")
st, d = req(0x20, K); check(st == 0 and d == b"\x00", "pair again -> same slot")
st, d = req(0x20, bytes(32)); check(st == 3, "all-zero key refused")
cmd("PRESENCE 0")

# --- hello / auth
nk = os.urandom(16); nh = os.urandom(16)
cmd("RANDOM " + nk.hex())
st, d = req(0x01, bytes([2, 1]) + nh)
check(st == 0 and len(d) == 25, "hello ok")
check(d[:3] == bytes([2, 1, 0x71]) and struct.unpack("<H", d[3:5])[0] == 3000, "hello major/minor/features/lease")
check(d[5:21] == nk and d[21:25] == nh[:4], "hello Nk and Nh echo")
st, d = req(0x01, bytes([3, 0]) + nh); check(st == 1 and len(d) == 5, "hello with another major -> 1, 5 bytes")
cmd("RANDOM ")
st, d = req(0x01, bytes([2, 1]) + nh); check(st == 1, "hello without randomness -> 1")
cmd("RANDOM " + nk.hex())
st, d = req(0x01, bytes([2, 1]) + nh); check(st == 0, "hello again")
bad = H(K, b"tide-auth", nk, nh)[:15] + b"\x00"
st, d = req(0x02, b"\x00" + bad); check(st == 6, "auth with a wrong tag -> 6")
st, d = req(0x02, b"\x00" + H(K, b"tide-auth", nk, nh)[:16]); check(st == 2, "one try per challenge -> 2")
cmd("RANDOM " + nk.hex())
req(0x01, bytes([2, 1]) + nh)
st, d = req(0x02, b"\x01" + H(K, b"tide-auth", nk, nh)[:16]); check(st == 6, "empty slot -> 6")
cmd("RANDOM " + nk.hex())
req(0x01, bytes([2, 1]) + nh)
st, d = req(0x02, b"\x00" + H(K, b"tide-auth", nk, nh)[:16])
check(st == 0 and struct.unpack("<H", d)[0] == 3000, "auth ok, 3000 ms")
kmac = H(K, b"tide-mac", nk, nh); kenc = H(K, b"tide-enc", nk, nh)
check(cmd("ACTIVE") == "1", "session active")

def state(ctr, mode=0, profile=0xFF, caps=0, take=0, tag=None):
    body = struct.pack("<I", ctr) + bytes([mode, profile, caps, take])
    tag = tag if tag is not None else H(kmac, b"\x03", body)[:12]
    return req(0x03, body + tag)

st, d = state(1, 1, 2, 1, 0x7F)
check(st == 0 and len(d) == 6, "state ok")
plain = chacha20(kenc, b"R\0\0\0" + struct.pack("<I", 1) + b"\0\0\0\0", d)
check(plain[:4] == bytes([1, 2, 1, 0x7F]) and struct.unpack("<H", plain[4:])[0] == 3000, "state reply decrypts")
st, d = state(1); check(st == 6, "counter replay -> 6")
st, d = state(2, tag=bytes(12)); check(st == 6, "bad state tag -> 6")
st, d = state(2, mode=2); check(st == 3, "bad mode -> 3")
st, d = state(2, take=0x80); check(st == 3, "take bit 7 -> 3")
st, d = state(2, caps=2); check(st == 3, "caps bits -> 3")
st, d = state(5, take=0x10 | 0x01); check(st == 0, "state with take 英数 + 半角/全角")
check(cmd("TAKES 91") == "1" and cmd("TAKES 35") == "1" and cmd("TAKES 90") == "0", "take applied")
check(cmd("TAKES 04") == "0", "letters never taken")

# --- events
cmd("KEY 91 1 02"); cmd("KEY 04 1 00"); cmd("KEY 91 0 00")
evs = []
while True:
    r = cmd("EVENT")
    if r == "NONE": break
    evs.append(bytes.fromhex(r))
check(len(evs) == 2, "two language-key events, letters ignored")
for i, e in enumerate(evs):
    check(e[:6] == bytes([0x55, 0x55, 0xF1, 0x00, 0x10, 0x0C]), "event framing")
    seq = struct.unpack("<I", e[6:10])[0]
    check(seq == i, "event seq %d" % i)
    p = chacha20(kenc, b"E\0\0\0" + struct.pack("<I", seq) + b"\0\0\0\0", e[10:18])
    check(p[0] == 0x91 and p[1] == (1 if i == 0 else 0) and p[2] == (2 if i == 0 else 0) and p[7] == 0,
          "event %d decrypts" % i)
for i in range(8):
    cmd("KEY 90 %d 00" % (1 - i % 2))
r = bytes.fromhex(cmd("EVENT"))
p = chacha20(kenc, b"E\0\0\0" + struct.pack("<I", 2) + b"\0\0\0\0", r[10:18])
check(p[7] & 1 == 1, "dropped flag after overflow")
n = 1
while cmd("EVENT") != "NONE": n += 1
check(n == 6, "queue holds 6")

# --- lease: renewals keep it, silence ends it
t += 2500; cmd("TIME %d" % t)
st, d = state(6); check(st == 0, "renewal inside the lease")
t += 3001; cmd("TIME %d" % t)
check(cmd("ACTIVE") == "0" and cmd("TAKES 91") == "0", "lease ran out: take ends")
st, d = state(7); check(st == 2, "state after expiry -> 2")

# --- refusal (ANSI mode) and backstop
cmd("RANDOM " + nk.hex()); req(0x01, bytes([2, 1]) + nh)
req(0x02, b"\x00" + H(K, b"tide-auth", nk, nh)[:16])
check(cmd("ACTIVE") == "1", "new session")
cmd("REFUSE 1")
check(cmd("ACTIVE") == "0", "refusal ends the lease")
st, d = req(0x01, bytes([2, 1]) + nh); check(st == 4 and len(d) == 5, "hello refused -> 4 with 5 bytes")
cmd("REFUSE 0")
check(cmd("REQ " + bytes([0xAA, 0xAA, 0x10, 0x00, 0x00]).hex()) == "NONE", "foreign command: no reply")
st, d = req(0x01, bytes([2, 1]) + nh); check(st == 4, "backstop blocks hello")
t += 10001; cmd("TIME %d" % t)
cmd("RANDOM " + nk.hex())
st, d = req(0x01, bytes([2, 1]) + nh); check(st == 0, "backstop over after 10 s")

# --- unknown sub, wrong length, length past the report
st, d = req(0x7F); check(st == 1, "unknown sub -> 1")
st, d = req(0x01, b"\x02"); check(st == 1, "wrong length -> 1")
r = bytes.fromhex(cmd("REQ " + bytes([0xAA, 0xAA, 0xF1, 0x03, 0x60]).hex()))
check(r[3] == 3, "length past the report -> 3")

# --- unpair one (challenge, no chord), then unpair all (chord)
cmd("RANDOM " + nk.hex()); req(0x01, bytes([2, 1]) + nh)
st, d = req(0x22, b"\x00" + H(K, b"tide-unpair", nk, nh)[:16]); check(st == 0, "unpair one")
cmd("RANDOM " + nk.hex()); req(0x01, bytes([2, 1]) + nh)
st, d = req(0x02, b"\x00" + H(K, b"tide-auth", nk, nh)[:16]); check(st == 6, "slot gone after unpair")
cmd("PRESENCE 1")
for i in range(4):
    st, d = req(0x20, os.urandom(32)); check(st == 0 and d[0] == i, "fill slot %d" % i)
st, d = req(0x20, os.urandom(32)); check(st == 3, "five keys -> 3")
cmd("PRESENCE 0")
st, d = req(0x21); check(st == 5, "unpair all needs the chord")
cmd("PRESENCE 1")
st, d = req(0x21); check(st == 0, "unpair all")
st, d = req(0x20, K); check(st == 0 and d[0] == 0, "slot 0 free again")

cli.stdin.close(); cli.wait()
print("%-16s %d checks, %d failed" % ("tide_harness", checks, fails))
sys.exit(1 if fails else 0)
