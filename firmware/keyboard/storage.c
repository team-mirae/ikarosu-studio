#include "storage.h"

#include <string.h>

#include "../../common/crc32.h"

static const uint8_t magic[4] = {'I', 'K', 'P', '1'};

static uint16_t slot_addr(unsigned profile, unsigned slot)
{
    return (uint16_t)(IK_STORE_BASE + (2u * profile + slot) * IK_SLOT_SIZE);
}

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put_le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24); }

static void to_bytes(const ik_keymap *km, uint8_t out[IK_SLOT_DATA])
{
    unsigned n = 0;
    for (unsigned l = 0; l < KM_LAYERS; l++)
        for (unsigned r = 0; r < KM_ROWS; r++)
            for (unsigned c = 0; c < KM_COLS; c++) {
                out[n++] = (uint8_t)((*km)[l][r][c] >> 8);
                out[n++] = (uint8_t)(*km)[l][r][c];
            }
}

static void from_bytes(const uint8_t in[IK_SLOT_DATA], ik_keymap *km)
{
    unsigned n = 0;
    for (unsigned l = 0; l < KM_LAYERS; l++)
        for (unsigned r = 0; r < KM_ROWS; r++)
            for (unsigned c = 0; c < KM_COLS; c++, n += 2)
                (*km)[l][r][c] = (uint16_t)(in[n] << 8 | in[n + 1]);
}

static int read_all(uint16_t addr, uint8_t *buf, unsigned n)
{
    while (n) {
        unsigned k = n > 32u ? 32u : n;
        int tries = 3;
        while (ee_read(addr, buf, k) != 0)
            if (--tries == 0)
                return -1;
        addr = (uint16_t)(addr + k), buf += k, n -= k;
    }
    return 0;
}

static int write_all(uint16_t addr, const uint8_t *buf, unsigned n)
{
    while (n) {
        unsigned room = IK_WRITE_CHUNK - (addr % IK_WRITE_CHUNK), k = n < room ? n : room;
        if (ee_write(addr, buf, k) != 0)
            return -1;
        addr = (uint16_t)(addr + k), buf += k, n -= k;
    }
    return 0;
}

/* Reads and checks one slot; on success fills data and the generation. */
static bool slot_ok(unsigned profile, unsigned slot, uint8_t data[IK_SLOT_DATA], uint32_t *gen, bool *io_error)
{
    uint8_t h[IK_SLOT_HEADER];
    uint16_t a = slot_addr(profile, slot);
    if (read_all(a, h, sizeof h)) {
        *io_error = true;
        return false;
    }
    if (memcmp(h, magic, 4) != 0 || h[4] != profile || h[5] != 1 || h[6] || h[7])
        return false;
    if (read_all((uint16_t)(a + IK_SLOT_HEADER), data, IK_SLOT_DATA)) {
        *io_error = true;
        return false;
    }
    if (ik_crc32(data, IK_SLOT_DATA) != le32(h + 12))
        return false;
    *gen = le32(h + 8);
    return true;
}

void ik_store_load(ik_store *s, ik_keymap profiles[4])
{
    static uint8_t data[2][IK_SLOT_DATA];
    memset(s, 0, sizeof *s);
    for (unsigned p = 0; p < 4; p++) {
        uint32_t g[2];
        bool ok[2];
        for (unsigned k = 0; k < 2; k++)
            ok[k] = slot_ok(p, k, data[k], &g[k], &s->load_error);
        int best = -1;
        if (ok[0] && ok[1])
            best = (int32_t)(g[1] - g[0]) > 0 ? 1 : 0; /* newer generation, wrap-safe */
        else if (ok[0] || ok[1])
            best = ok[1];
        if (best < 0)
            continue;
        from_bytes(data[best], &profiles[p]);
        s->valid[p] = true;
        s->slot[p] = (uint8_t)best;
        s->gen[p] = g[best];
    }
}

int ik_store_save(ik_store *s, unsigned profile, const ik_keymap *km)
{
    static uint8_t data[IK_SLOT_DATA], check[IK_SLOT_DATA];
    uint8_t h[IK_SLOT_HEADER];
    unsigned slot = s->valid[profile] ? 1u - s->slot[profile] : 0u;
    uint32_t gen = s->valid[profile] ? s->gen[profile] + 1u : 1u;
    uint16_t a = slot_addr(profile, slot);
    to_bytes(km, data);
    memcpy(h, magic, 4);
    h[4] = (uint8_t)profile, h[5] = 1, h[6] = h[7] = 0;
    put_le32(h + 8, gen);
    put_le32(h + 12, ik_crc32(data, IK_SLOT_DATA));
    /* Invalidate the target's header first, then data, then the header: a cut-off save leaves an invalid slot and
     * the other slot (the previous copy) in charge. */
    static const uint8_t blank[4] = {0, 0, 0, 0};
    if (write_all(a, blank, 4) || write_all((uint16_t)(a + IK_SLOT_HEADER), data, IK_SLOT_DATA) ||
        write_all(a, h, IK_SLOT_HEADER))
        return -1;
    uint32_t g;
    bool io = false;
    if (!slot_ok(profile, slot, check, &g, &io) || g != gen || memcmp(check, data, IK_SLOT_DATA) != 0)
        return -1;
    s->valid[profile] = true;
    s->slot[profile] = (uint8_t)slot;
    s->gen[profile] = gen;
    return 0;
}
