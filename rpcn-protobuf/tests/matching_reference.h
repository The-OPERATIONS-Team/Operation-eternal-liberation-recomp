// Frozen C reference from f7a251a for differential tests only.
#include "wire_reference.h"

static unsigned collect(PbView view, unsigned id, PbView* items, unsigned capacity)
{
    unsigned count = 0;
    while (view.size) {
        PbField field;
        if (!pb_field(&view, &field)) return capacity + 1;
        if (field.id == id && field.wire == 2) {
            if (count == capacity) return capacity + 1;
            items[count++] = field.bytes;
        }
    }
    return count;
}

static int user(EventData* data, uint32_t at, PbView msg)
{
    PbField fields[4];
    if (!pb_record(msg, fields, 4) || !fields[1].bytes.size ||
        fields[1].bytes.size >= RPCN_NPID_SIZE || data->error) return 0;
    memcpy(data->bytes + at, fields[1].bytes.data, fields[1].bytes.size);
    copy_string(data, at + 36, fields[2].bytes, 52);
    copy_string(data, at + 40, fields[3].bytes, 128);
    return !data->error;
}

enum AttrKind { INTEGER, BINARY, ROOM_BINARY, MEMBER_BINARY };

static int attrs(EventData* data, uint32_t field, PbView msg, unsigned id, enum AttrKind kind)
{
    PbView items[MAX_ITEMS];
    unsigned count = collect(msg, id, items, MAX_ITEMS);
    if (count > MAX_ITEMS) return 0;
    uint32_t stride = kind == INTEGER ? 8 : kind == BINARY ? 12 : 24;
    uint32_t at = array(data, field, field + 4, count, stride, stride == 24 ? 8 : 4);
    for (unsigned i = 0; i < count && !data->error; i++, at += stride) {
        PbField f[4], inner[3];
        if (!pb_record(items[i], f, 4)) return 0;
        uint32_t entry = at;
        PbField* values = f;
        if (kind == ROOM_BINARY || kind == MEMBER_BINARY) {
            PPU_STD(data->bytes, at, f[1].number);
            if (kind == ROOM_BINARY) {
                PPU_STH(data->bytes, at + 8, (uint16_t)pb_unwrap(f[2]));
                entry += 12;
            } else entry += 8;
            if (!pb_record(f[kind == ROOM_BINARY ? 3 : 2].bytes, inner, 3)) return 0;
            values = inner;
        }
        PPU_STH(data->bytes, entry, (uint16_t)pb_unwrap(values[1]));
        if (kind == INTEGER) PPU_STW(data->bytes, entry + 4, (uint32_t)values[2].number);
        else {
            PPU_STW(data->bytes, entry + 8, (uint32_t)values[2].bytes.size);
            copy_bytes(data, entry + 4, values[2].bytes, 1024);
        }
    }
    return !data->error;
}

static int group(EventData* data, uint32_t at, PbView msg)
{
    PbField f[6];
    if (data->error || !pb_record(msg, f, 6) || f[3].bytes.size > 8) return 0;
    data->bytes[at] = (uint8_t)pb_unwrap(f[1]);
    data->bytes[at + 1] = !!f[2].number;
    data->bytes[at + 2] = f[3].bytes.size != 0;
    if (f[3].bytes.size) memcpy(data->bytes + at + 4, f[3].bytes.data, f[3].bytes.size);
    PPU_STW(data->bytes, at + 12, (uint32_t)f[4].number);
    PPU_STW(data->bytes, at + 16, (uint32_t)f[5].number);
    return 1;
}

static int groups(EventData* data, uint32_t field, PbView msg, unsigned id)
{
    PbView items[MAX_ITEMS];
    unsigned count = collect(msg, id, items, MAX_ITEMS);
    if (count > MAX_ITEMS) return 0;
    uint32_t at = array(data, field, field + 4, count, 20, 4);
    for (unsigned i = 0; i < count; i++)
        if (!group(data, at + 20 * i, items[i])) return 0;
    return !data->error;
}

static int member(EventData* data, uint32_t at, PbView msg, int internal)
{
    PbField f[9];
    if (data->error || !pb_record(msg, f, 9) || !user(data, at + 4, f[1].bytes)) return 0;
    PPU_STD(data->bytes, at + 48, f[2].number);
    if (!internal) {
        data->bytes[at + 56] = (uint8_t)pb_unwrap(f[3]);
        return 1;
    }
    PPU_STH(data->bytes, at + 56, (uint16_t)f[3].number);
    data->bytes[at + 58] = (uint8_t)pb_unwrap(f[4]);
    if (f[5].bytes.size) {
        uint32_t at_group = allocate(data, 20, 4);
        point(data, at + 60, at_group);
        if (!group(data, at_group, f[5].bytes)) return 0;
    }
    data->bytes[at + 64] = (uint8_t)pb_unwrap(f[6]);
    PPU_STW(data->bytes, at + 68, (uint32_t)f[7].number);
    return attrs(data, at + 72, msg, 8, MEMBER_BINARY);
}

static int internal_room(EventData* data, uint32_t at, PbView msg)
{
    PbField f[12];
    PbView members[MAX_ITEMS];
    unsigned count = collect(msg, 7, members, MAX_ITEMS);
    if (data->error || count > MAX_ITEMS || !pb_record(msg, f, 12) || !f[4].number) return 0;
    PPU_STH(data->bytes, at, (uint16_t)pb_unwrap(f[1]));
    PPU_STW(data->bytes, at + 4, (uint32_t)f[2].number);
    PPU_STD(data->bytes, at + 8, f[3].number);
    PPU_STD(data->bytes, at + 16, f[4].number);
    PPU_STD(data->bytes, at + 24, f[5].number);
    PPU_STW(data->bytes, at + 32, (uint32_t)f[6].number);
    uint32_t cur = array(data, at + 36, at + 40, count, 80, 8);
    uint64_t owner = pb_unwrap(f[8]);
    for (unsigned i = 0; i < count; i++, cur += 80) {
        if (!member(data, cur, members[i], 1)) return 0;
        if (i + 1 < count) point(data, cur, cur + 80);
        if (!_stricmp((const char*)data->bytes + cur + 4, context.npid))
            point(data, at + 44, cur);
        if (PPU_LH(data->bytes, cur + 56) == owner) point(data, at + 48, cur);
    }
    if (data->error) return 0;
    PPU_STW(data->bytes, at + 60, (uint32_t)f[10].number);
    return groups(data, at + 52, msg, 9) && attrs(data, at + 64, msg, 11, ROOM_BINARY);
}

static int external_room(EventData* data, uint32_t at, PbView msg)
{
    PbField f[18];
    if (data->error || !pb_record(msg, f, 18) || !f[6].number) return 0;
    static const unsigned short_fields[][2] =
        {{4,1},{12,3},{14,4},{32,7},{34,8},{36,9},{38,10}};
    for (unsigned i = 0; i < ARRAYSIZE(short_fields); i++)
        PPU_STH(data->bytes, at + short_fields[i][0], (uint16_t)pb_unwrap(f[short_fields[i][1]]));
    PPU_STW(data->bytes, at + 8, (uint32_t)f[2].number);
    PPU_STD(data->bytes, at + 16, f[5].number);
    PPU_STD(data->bytes, at + 24, f[6].number);
    PPU_STD(data->bytes, at + 40, f[11].number);
    PPU_STW(data->bytes, at + 60, (uint32_t)f[14].number);
    if (f[12].bytes.size) {
        uint32_t owner = allocate(data, 44, 4);
        point(data, at + 48, owner);
        if (!user(data, owner, f[12].bytes)) return 0;
    }
    return groups(data, at + 52, msg, 13) &&
           attrs(data, at + 64, msg, 15, INTEGER) &&
           attrs(data, at + 72, msg, 16, BINARY) &&
           attrs(data, at + 80, msg, 17, BINARY);
}

static int list_reply(EventData* data, unsigned command, PbView view)
{
    int search = command == SEARCH_ROOM, members = command == EXTERNAL_MEMBERS;
    PbView records[MAX_ITEMS];
    unsigned count = collect(view, search ? 3 : 1, records, MAX_ITEMS);
    if (count > MAX_ITEMS) return 0;
    allocate(data, search ? 16 : 8, 4);
    if (data->error) return 0;
    if (search) {
        PbField f[4];
        if (!pb_record(view, f, 4)) return 0;
        PPU_STW(data->bytes, 0, (uint32_t)f[1].number);
        PPU_STW(data->bytes, 4, (uint32_t)f[2].number);
    }
    uint32_t stride = members ? 64 : 88;
    uint32_t at = array(data, search ? 12 : 0, search ? 8 : 4, count, stride, 8);
    for (unsigned i = 0; i < count; i++, at += stride) {
        if (members ? !member(data, at, records[i], 0) : !external_room(data, at, records[i]))
            return 0;
        if (i + 1 < count) point(data, at, at + stride);
    }
    return !data->error;
}

static void guest_bytes(PbWriter* w, unsigned tag, Guest g, uint32_t addr, uint32_t size)
{
    if (!size) return;
    if (!range(g.size, addr, size)) w->error = 1;
    else pb_bytes(w, tag, g.base + addr, size);
}

static void write_attr(PbWriter* w, Guest g, uint32_t at, int binary)
{
    pb_wrapped(w, 1, half(g, at));
    if (!binary) pb_number(w, 2, word(g, at + 4));
    else if (word(g, at + 8) > 1024) w->error = 1;
    else guest_bytes(w, 2, g, word(g, at + 4), word(g, at + 8));
}

/* Each guest list consists of a pointer and a 32-bit element count. */
static void write_attrs(PbWriter* w, unsigned tag, Guest g, uint32_t pair,
                        int binary, int filter)
{
    uint32_t addr = word(g, pair), count = word(g, pair + 4);
    uint32_t stride = (binary ? 12 : 8) + (filter ? 4 : 0);
    if (!span(g, addr, count, stride)) {
        w->error = 1;
        return;
    }
    for (uint32_t i = 0; i < count && !w->error; i++, addr += stride) {
        uint8_t attr[1048], cond[1080];
        PbWriter a = {attr, 0, sizeof(attr)}, f = {cond, 0, sizeof(cond)};
        write_attr(&a, g, addr + (filter ? 4 : 0), binary);
        if (!filter) pb_message(w, tag, &a);
        else {
            pb_wrapped(&f, 1, g.base[addr]);
            pb_message(&f, 2, &a);
            pb_message(w, tag, &f);
        }
    }
}

static void write_list(PbWriter* w, unsigned tag, Guest g, uint32_t pair, unsigned stride)
{
    uint32_t addr = word(g, pair), count = word(g, pair + 4);
    if (!span(g, addr, count, stride)) {
        w->error = 1;
        return;
    }
    for (uint32_t i = 0; i < count && !w->error; i++, addr += stride) {
        if (stride == 2) pb_wrapped(w, tag, half(g, addr));
        else if (stride == 8) {
            pb_varint(w, tag * 8);
            pb_varint(w, quad(g, addr));
        } else {
            const uint8_t* id = g.base + addr;
            const uint8_t* end = memchr(id, 0, RPCN_NPID_SIZE);
            if (!end || end == id) w->error = 1;
            else pb_bytes(w, tag, id, (size_t)(end - id));
        }
    }
}

static void optional_bytes(PbWriter* w, unsigned tag, Guest g, uint32_t pair)
{
    uint32_t addr = word(g, pair);
    if (addr) guest_bytes(w, tag, g, addr, 8);
}

static void presence(PbWriter* w, unsigned tag, Guest g, uint32_t at)
{
    uint32_t size = word(g, at + 16);
    if (size > 16) { w->error = 1; return; }
    if (!size) return;
    uint8_t option[24];
    PbWriter p = {option, 0, sizeof(option)};
    guest_bytes(&p, 1, g, at, size);
    pb_number(&p, 2, size);
    pb_message(w, tag, &p);
}

static void write_groups(PbWriter* w, Guest g, uint32_t addr, uint32_t count, int passwords)
{
    unsigned stride = passwords ? 3 : 16;
    if (!span(g, addr, count, stride)) { w->error = 1; return; }
    for (uint32_t i = 0; i < count; i++, addr += stride) {
        uint8_t group[32];
        PbWriter config = {group, 0, sizeof(group)};
        if (passwords) {
            pb_wrapped(&config, 1, g.base[addr]);
            pb_number(&config, 2, !!g.base[addr + 1]);
        } else {
            pb_number(&config, 1, word(g, addr));
            if (g.base[addr + 4]) pb_bytes(&config, 2, g.base + addr + 5, 8);
            pb_number(&config, 3, !!g.base[addr + 13]);
        }
        pb_message(w, passwords ? 5 : 10, &config);
    }
}

static void write_mask(PbWriter* w, unsigned tag, Guest g, uint32_t field, int repeated)
{
    uint32_t ptr = word(g, field);
    if (!ptr) return;
    if (!range(g.size, ptr, 8)) w->error = 1;
    else if (repeated) {
        pb_varint(w, tag * 8);
        pb_varint(w, quad(g, ptr));
    } else pb_number(w, tag, quad(g, ptr));
}

// Team Deathmatch can pass zero or a stale world ID on single-world RPCN.
// RPCN rejects such creates and returns no search results for that scope.
static void write_create(PbWriter* w, Guest g, uint32_t p)
{
    pb_number(w, 1, room_world(word(g, p), quad(g, p + 8)));
    pb_number(w, 2, quad(g, p + 8));
    pb_number(w, 3, word(g, p + 16));
    pb_number(w, 4, word(g, p + 20));
    write_attrs(w, 5, g, p + 24, 1, 0);
    write_attrs(w, 6, g, p + 32, 0, 0);
    write_attrs(w, 7, g, p + 40, 1, 0);
    write_attrs(w, 8, g, p + 48, 1, 0);
    optional_bytes(w, 9, g, p + 56);
    write_groups(w, g, word(g, p + 60), word(g, p + 64), 0);
    write_mask(w, 11, g, p + 68, 0);
    write_list(w, 12, g, p + 72, 36);
    write_list(w, 13, g, p + 80, 36);
    optional_bytes(w, 14, g, p + 88);
    write_attrs(w, 15, g, p + 92, 1, 0);
    pb_wrapped(w, 16, g.base[p + 100]);
    uint32_t opt = word(g, p + 104);
    // RPCN omits endpoints without a topology. Default to mesh only when
    // the game registered for signaling and omitted its options.
    if (opt || context.signal_callback) {
        if (opt && !range(g.size, opt, 8)) { w->error = 1; return; }
        uint8_t bytes[24];
        PbWriter sig = {bytes, 0, sizeof(bytes)};
        pb_wrapped(&sig, 1, opt ? g.base[opt] : 1);
        pb_wrapped(&sig, 2, opt ? g.base[opt + 1] : 0);
        pb_wrapped(&sig, 3, opt ? half(g, opt + 2) : 0);
        pb_message(w, 17, &sig);
    }
}

static void write_request(PbWriter* w, unsigned command, Guest g, uint32_t p)
{
    switch (command) {
    case CREATE_ROOM: write_create(w, g, p); break;
    case SEARCH_ROOM:
        pb_number(w, 1, (uint64_t)(int64_t)(int32_t)word(g, p));
        pb_number(w, 2, room_world(word(g, p + 4), quad(g, p + 8)));
        pb_number(w, 3, quad(g, p + 8));
        for (unsigned i = 0; i < 4; i++) pb_number(w, 4 + i, word(g, p + 16 + i * 4));
        write_attrs(w, 8, g, p + 32, 0, 1);
        write_attrs(w, 9, g, p + 40, 1, 1);
        write_list(w, 10, g, p + 48, 2);
        break;
    case JOIN_ROOM:
        pb_number(w, 1, quad(g, p));
        optional_bytes(w, 2, g, p + 8);
        optional_bytes(w, 3, g, p + 12);
        write_attrs(w, 4, g, p + 16, 1, 0);
        presence(w, 5, g, p + 24);
        pb_wrapped(w, 6, g.base[p + 44]);
        break;
    case LEAVE_ROOM:
        pb_number(w, 1, quad(g, p));
        presence(w, 2, g, p + 8);
        break;
    case EXTERNAL_LIST:
        write_list(w, 1, g, p, 8);
        write_list(w, 2, g, p + 8, 2);
        break;
    case SET_USER:
        pb_wrapped(w, 1, half(g, p));
        write_attrs(w, 2, g, p + 4, 1, 0);
        break;
    case SET_EXTERNAL:
        pb_number(w, 1, quad(g, p));
        write_attrs(w, 2, g, p + 8, 0, 0);
        write_attrs(w, 3, g, p + 16, 1, 0);
        write_attrs(w, 4, g, p + 24, 1, 0);
        break;
    case GET_INTERNAL:
        pb_number(w, 1, quad(g, p));
        write_list(w, 2, g, p + 8, 2);
        break;
    case SET_INTERNAL:
        pb_number(w, 1, quad(g, p));
        pb_number(w, 2, word(g, p + 8));
        pb_number(w, 3, word(g, p + 12));
        write_attrs(w, 4, g, p + 16, 1, 0);
        write_groups(w, g, word(g, p + 24), word(g, p + 28), 1);
        write_mask(w, 6, g, p + 32, 1);
        write_list(w, 7, g, p + 36, 2);
        break;
    case GET_MEMBER:
        pb_number(w, 1, quad(g, p));
        pb_wrapped(w, 2, half(g, p + 8));
        write_list(w, 3, g, p + 16, 2);
        break;
    case SET_MEMBER:
        pb_number(w, 1, quad(g, p));
        pb_wrapped(w, 2, half(g, p + 8));
        pb_wrapped(w, 3, g.base[p + 10]);
        write_attrs(w, 4, g, p + 24, 1, 0);
        break;
    }
}

static int legacy_notice(EventData* data, unsigned type, PbView msg, PbView* address)
{
    PbField f[6];
    if (!pb_record(msg, f, 6)) return 0;
    if (type == 0 && f[1].number != context.room) return 0;
    *address = f[3].bytes;
    if (type == 0) {
        msg = f[2].bytes;
        if (!pb_record(msg, f, 6)) return 0;
    }
    int success = 1;
    if (type == 2) {
        allocate(data, 28, 4);
        data->bytes[0] = (uint8_t)pb_unwrap(f[1]);
        PPU_STW(data->bytes, 4, (uint32_t)f[2].number);
    } else if (type <= 1) {
        allocate(data, 28, 4);
        uint32_t at = allocate(data, 80, 8);
        point(data, 0, at);
        success = member(data, at, f[1].bytes, 1);
        data->bytes[4] = (uint8_t)pb_unwrap(f[2]);
    } else {
        allocate(data, type == 3 ? 36 : 24, 4);
        uint32_t at = allocate(data, type == 3 ? 72 : 80, 8);
        point(data, 0, at);
        success = type == 3 ? internal_room(data, at, f[1].bytes)
                            : member(data, at, f[1].bytes, 1);
    }
    if (!success || data->error) return 0;
    if (type <= 2 && f[3].bytes.size) {
        PbField opt[3];
        unsigned at = 8;
        if (!pb_record(f[3].bytes, opt, 3) || opt[2].number > 16 ||
            opt[1].bytes.size < opt[2].number) return 0;
        if (opt[2].number) memcpy(data->bytes + at, opt[1].bytes.data, (size_t)opt[2].number);
        PPU_STW(data->bytes, at + 16, (uint32_t)opt[2].number);
    }
    return 1;
}
