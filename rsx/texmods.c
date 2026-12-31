#include "texmods.h"
#include "settings.h"
#include "tex_decode.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PATH_SIZE = 1024, FOLDER_DEPTH = 8, STAGE_ALIGN = 16 };
static const size_t FILE_LIMIT = (size_t)1 << 30, READY_LIMIT = (size_t)256 << 20, DUMP_LIMIT = (size_t)256 << 20;
static const uint64_t INSTANT_LIMIT = 8 << 20;

typedef struct {
    uint64_t hash, file_size;
    wchar_t* path;
    int order, queued, failed, announced;
} Entry;

typedef struct Load {
    struct Load* next;
    unsigned generation;
    int failed;
    TexmodsImage image;
    wchar_t path[];
} Load;

typedef struct Dump {
    struct Dump* next;
    uint64_t hash;
    TexmodsGuest guest;
    size_t size;
    uint8_t data[];
} Dump;

typedef struct {
    uint32_t size, flags, fourcc, bits, red, green, blue, alpha;
} DdsPixels;

typedef struct {
    uint32_t magic, size, flags, height, width, pitch, depth, levels, reserved[11];
    DdsPixels pixels;
    uint32_t caps[4], reserved2;
} DdsHeader;
_Static_assert(sizeof(DdsHeader) == 128, "DDS header size");

typedef struct {
    TexmodsFormat format;
    uint32_t width, height, levels;
    int source_bytes, swap, opaque;
    size_t start;
} Layout;

#define FOURCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
enum { DDS_ALPHA = 1, DDS_FOURCC = 4, DDS_RGB = 0x40, DDS_LUMINANCE = 0x20000 };
enum { DDS_CUBE = 0x200, DDS_VOLUME = 0x200000 };

static TexmodsHost host;
static wchar_t root[PATH_SIZE];
static Entry* entries;
static int entry_count, entry_capacity, replacing = -1, reload_wanted;
static unsigned generation;
static uint64_t instant_bytes;

static SRWLOCK load_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE load_wake = CONDITION_VARIABLE_INIT;
static Load *load_first, *load_last, *ready_first, *ready_last;
static size_t ready_bytes;
static int loader_started;

static SRWLOCK dump_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE dump_wake = CONDITION_VARIABLE_INIT;
static Dump *dump_first, *dump_last;
static size_t dump_bytes;
static int writer_started;

static TexmodsView* views;
static uint32_t* view_thumbs;
static int view_count, browse_wanted;
static uint64_t asked_dump;
static char message[160];
static unsigned revision;

static uint64_t read64(const uint8_t* p)
{
    uint64_t value;
    memcpy(&value, p, sizeof value);
    return value;
}

static uint64_t rotate(uint64_t value, int bits)
{
    return value << bits | value >> (64 - bits);
}

static const uint64_t PRIME1 = 0x9e3779b185ebca87ull, PRIME2 = 0xc2b2ae3d27d4eb4full, PRIME3 = 0x165667b19e3779f9ull,
                      PRIME4 = 0x85ebca77c2b2ae63ull, PRIME5 = 0x27d4eb2f165667c5ull;

static uint64_t hash_round(uint64_t lane, uint64_t input)
{
    return rotate(lane + input * PRIME2, 31) * PRIME1;
}

static uint64_t xxh64(const uint8_t* p, size_t size, uint64_t seed)
{
    const uint8_t* end = p + size;
    uint64_t hash = seed + PRIME5;
    if (size >= 32) {
        uint64_t lanes[4] = {seed + PRIME1 + PRIME2, seed + PRIME2, seed, seed - PRIME1};
        for (; end - p >= 32; p += 32)
            for (int i = 0; i < 4; i++) lanes[i] = hash_round(lanes[i], read64(p + i * 8));
        hash = rotate(lanes[0], 1) + rotate(lanes[1], 7) + rotate(lanes[2], 12) + rotate(lanes[3], 18);
        for (int i = 0; i < 4; i++) hash = (hash ^ hash_round(0, lanes[i])) * PRIME1 + PRIME4;
    }
    hash += size;
    for (; end - p >= 8; p += 8) hash = rotate(hash ^ hash_round(0, read64(p)), 27) * PRIME1 + PRIME4;
    if (end - p >= 4) {
        uint32_t word;
        memcpy(&word, p, sizeof word);
        hash = rotate(hash ^ word * PRIME1, 23) * PRIME2 + PRIME3;
        p += 4;
    }
    for (; p < end; p++) hash = rotate(hash ^ *p * PRIME5, 11) * PRIME1;
    hash = (hash ^ hash >> 33) * PRIME2;
    hash = (hash ^ hash >> 29) * PRIME3;
    return hash ^ hash >> 32;
}

uint64_t texmods_hash(const uint8_t* level, const TexmodsGuest* guest)
{
    uint32_t block = tex_is_dxt(guest->format) ? 4 : 1;
    uint32_t rows = (guest->height + block - 1) / block;
    size_t row = (size_t)((guest->width + block - 1) / block) * tex_bpp(guest->format);
    uint64_t hash = (uint64_t)guest->width << 32 | guest->height << 16 | (guest->format & 0xbf);
    if (!GCM_TEX_LN(guest->format) || !guest->pitch || guest->pitch == row) return xxh64(level, row * rows, hash);
    for (uint32_t y = 0; y < rows; y++) hash = xxh64(level + (size_t)y * guest->pitch, row, hash);
    return hash;
}

static void utf8(const wchar_t* text, char* out, int capacity)
{
    if (!WideCharToMultiByte(CP_UTF8, 0, text, -1, out, capacity, NULL, NULL)) snprintf(out, capacity, "?");
}

static const wchar_t* short_path(const wchar_t* path)
{
    size_t length = wcslen(root);
    return wcsncmp(path, root, length) ? path : path + length;
}

static int block_bytes(TexmodsFormat format)
{
    return format == TEXMODS_BC1 || format == TEXMODS_BC4 ? 8 : format < TEXMODS_BGRA8 ? 16 : 0;
}

static size_t level_bytes(TexmodsFormat format, uint32_t width, uint32_t height)
{
    int block = block_bytes(format);
    if (block) return (size_t)((width + 3) / 4) * ((height + 3) / 4) * block;
    return (size_t)width * height * (format == TEXMODS_BGRA8 ? 4 : 1);
}

static uint32_t halve(uint32_t size, uint32_t level)
{
    return size >> level ? size >> level : 1;
}

static uint32_t full_chain(uint32_t width, uint32_t height)
{
    uint32_t size = width > height ? width : height, levels = 1;
    while (size >>= 1) levels++;
    return levels;
}

static int parse_hash(const wchar_t* name, uint64_t* hash)
{
    *hash = 0;
    for (int i = 0; i < 17; i++) {
        wchar_t c = name[i];
        int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                  : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (i == 16) return digit < 0;
        if (digit < 0) return 0;
        *hash = *hash << 4 | (uint64_t)digit;
    }
    return 0;
}

static void add_entry(uint64_t hash, uint64_t file_size, const wchar_t* path)
{
    if (entry_count == entry_capacity) {
        int capacity = entry_capacity ? entry_capacity * 2 : 256;
        Entry* grown = realloc(entries, capacity * sizeof *entries);
        if (!grown) return;
        entries = grown;
        entry_capacity = capacity;
    }
    wchar_t* copy = _wcsdup(path);
    if (!copy) return;
    entries[entry_count] = (Entry){.hash = hash, .file_size = file_size, .path = copy, .order = entry_count};
    entry_count++;
}

static void scan_folder(const wchar_t* folder, int depth)
{
    wchar_t path[PATH_SIZE];
    WIN32_FIND_DATAW found;
    if (_snwprintf_s(path, PATH_SIZE, _TRUNCATE, L"%ls\\*", folder) < 0) return;
    HANDLE search = FindFirstFileExW(path, FindExInfoBasic, &found, FindExSearchNameMatch, NULL,
                                     FIND_FIRST_EX_LARGE_FETCH);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        if (found.cFileName[0] == '.' ||
            _snwprintf_s(path, PATH_SIZE, _TRUNCATE, L"%ls\\%ls", folder, found.cFileName) < 0) continue;
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth) scan_folder(path, depth - 1);
            continue;
        }
        const wchar_t* extension = wcsrchr(found.cFileName, L'.');
        uint64_t hash;
        if (extension && !_wcsicmp(extension, L".dds") && parse_hash(found.cFileName, &hash))
            add_entry(hash, (uint64_t)found.nFileSizeHigh << 32 | found.nFileSizeLow, path);
    } while (FindNextFileW(search, &found));
    FindClose(search);
}

static int compare_names(const void* a, const void* b)
{
    return _wcsicmp(*(const wchar_t* const*)a, *(const wchar_t* const*)b);
}

static int compare_entries(const void* a, const void* b)
{
    const Entry *x = a, *y = b;
    if (x->hash != y->hash) return x->hash < y->hash ? -1 : 1;
    return x->order - y->order;
}

static void clear_entries(void)
{
    for (int i = 0; i < entry_count; i++) free(entries[i].path);
    entry_count = 0;
}

static void scan_mods(void)
{
    wchar_t path[PATH_SIZE], **mods = NULL;
    WIN32_FIND_DATAW found;
    int count = 0;
    clear_entries();
    _snwprintf_s(path, PATH_SIZE, _TRUNCATE, L"%lsmods\\*", root);
    HANDLE search = FindFirstFileW(path, &found);
    if (search != INVALID_HANDLE_VALUE) {
        do {
            if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || found.cFileName[0] == '.') continue;
            wchar_t** grown = realloc(mods, (count + 1) * sizeof *mods);
            if (!grown) break;
            mods = grown;
            if ((mods[count] = _wcsdup(found.cFileName))) count++;
        } while (FindNextFileW(search, &found));
        FindClose(search);
    }
    if (count) qsort(mods, count, sizeof *mods, compare_names);
    for (int i = 0; i < count; i++) {
        if (_snwprintf_s(path, PATH_SIZE, _TRUNCATE, L"%lsmods\\%ls\\textures", root, mods[i]) >= 0)
            scan_folder(path, FOLDER_DEPTH);
        free(mods[i]);
    }
    free(mods);
    if (entry_count) qsort(entries, entry_count, sizeof *entries, compare_entries);
    int kept = 0, files = entry_count;
    for (int i = 0; i < files; i++) {
        if (kept && entries[kept - 1].hash == entries[i].hash) free(entries[i].path);
        else entries[kept++] = entries[i];
    }
    entry_count = kept;
    if (files > kept)
        fprintf(stderr, "[TEXMODS] %d file(s) ignored, an earlier mod or file replaces the same texture\n", files - kept);
}

static Entry* find_entry(uint64_t hash)
{
    int low = 0, high = entry_count;
    while (low < high) {
        int middle = (low + high) / 2;
        if (entries[middle].hash < hash) low = middle + 1;
        else high = middle;
    }
    return low < entry_count && entries[low].hash == hash ? &entries[low] : NULL;
}

static const char* parse_dds(const uint8_t* data, size_t size, Layout* out)
{
    DdsHeader header;
    if (size < sizeof header) return "the file is too short";
    memcpy(&header, data, sizeof header);
    if (header.magic != FOURCC('D', 'D', 'S', ' ') || header.size != 124) return "not a DDS file";
    if (header.caps[1] & (DDS_CUBE | DDS_VOLUME)) return "cube maps and volumes are not supported";
    const DdsPixels* pixels = &header.pixels;
    *out = (Layout){.width = header.width, .height = header.height, .start = sizeof header, .source_bytes = 4};
    if (pixels->flags & DDS_FOURCC) {
        uint32_t extra[5];
        switch (pixels->fourcc) {
        case FOURCC('D', 'X', 'T', '1'): out->format = TEXMODS_BC1; break;
        case FOURCC('D', 'X', 'T', '2'): case FOURCC('D', 'X', 'T', '3'): out->format = TEXMODS_BC2; break;
        case FOURCC('D', 'X', 'T', '4'): case FOURCC('D', 'X', 'T', '5'): out->format = TEXMODS_BC3; break;
        case FOURCC('A', 'T', 'I', '1'): case FOURCC('B', 'C', '4', 'U'): out->format = TEXMODS_BC4; break;
        case FOURCC('A', 'T', 'I', '2'): case FOURCC('B', 'C', '5', 'U'): out->format = TEXMODS_BC5; break;
        case FOURCC('D', 'X', '1', '0'):
            if (size < sizeof header + sizeof extra) return "the file is too short";
            memcpy(extra, data + sizeof header, sizeof extra);
            out->start += sizeof extra;
            if (extra[1] != 3 || extra[2] & 4 || extra[3] > 1) return "only single 2D textures are supported";
            switch (extra[0]) {
            case 70: case 71: case 72: out->format = TEXMODS_BC1; break;
            case 73: case 74: case 75: out->format = TEXMODS_BC2; break;
            case 76: case 77: case 78: out->format = TEXMODS_BC3; break;
            case 79: case 80: out->format = TEXMODS_BC4; break;
            case 82: case 83: out->format = TEXMODS_BC5; break;
            case 97: case 98: case 99: out->format = TEXMODS_BC7; break;
            case 27: case 28: case 29: out->format = TEXMODS_BGRA8; out->swap = 1; break;
            case 87: case 90: case 91: out->format = TEXMODS_BGRA8; break;
            case 88: case 92: case 93: out->format = TEXMODS_BGRA8; out->opaque = 1; break;
            case 60: case 61: out->format = TEXMODS_R8; out->source_bytes = 1; break;
            default: return "this DXGI format is not supported (use BC1 to BC5, BC7 or 8-bit RGBA)";
            }
            break;
        default: return "this compression is not supported (use BC1 to BC5, BC7 or 8-bit RGBA)";
        }
    } else if (pixels->flags & DDS_RGB && (pixels->bits == 32 || pixels->bits == 24) && pixels->green == 0xff00 &&
               (pixels->red == 0xff || pixels->red == 0xff0000)) {
        out->format = TEXMODS_BGRA8;
        out->source_bytes = pixels->bits / 8;
        out->swap = pixels->red == 0xff;
        out->opaque = pixels->bits == 24 || !(pixels->flags & DDS_ALPHA) || !pixels->alpha;
    } else if (pixels->flags & DDS_LUMINANCE && pixels->bits == 8) {
        out->format = TEXMODS_R8;
        out->source_bytes = 1;
    } else return "this pixel format is not supported (use BC1 to BC5, BC7 or 8-bit RGBA)";
    if (block_bytes(out->format) && !host.compressed) return "the graphics card does not support compressed textures";
    if (!out->width || !out->height) return "the texture is empty";
    if (out->width > host.max_size || out->height > host.max_size) return "the texture is larger than the graphics card allows";
    uint32_t most = full_chain(out->width, out->height), wanted = header.levels ? header.levels : 1;
    if (most > TEXMODS_LEVELS) most = TEXMODS_LEVELS;
    if (wanted > most) wanted = most;
    size_t at = out->start;
    while (out->levels < wanted) {
        uint32_t width = halve(out->width, out->levels), height = halve(out->height, out->levels);
        size_t bytes = block_bytes(out->format) ? level_bytes(out->format, width, height)
                                                : (size_t)width * height * out->source_bytes;
        if (bytes > size - at) break;
        at += bytes;
        out->levels++;
    }
    return out->levels ? NULL : "the file is too short";
}

static void convert(uint8_t* to, const uint8_t* from, size_t pixels, const Layout* layout)
{
    if (layout->source_bytes == 1 || (layout->source_bytes == 4 && !layout->swap && !layout->opaque)) {
        memcpy(to, from, pixels * layout->source_bytes);
        return;
    }
    int first = layout->swap ? 2 : 0;
    for (size_t i = 0; i < pixels; i++, to += 4, from += layout->source_bytes) {
        to[0] = from[first];
        to[1] = from[1];
        to[2] = from[2 - first];
        to[3] = layout->opaque ? 255 : from[3];
    }
}

static void shrink(uint8_t* to, const uint8_t* from, uint32_t width, uint32_t height, int bytes)
{
    uint32_t across = halve(width, 1), down = halve(height, 1);
    size_t right = width > 1 ? bytes : 0, below = height > 1 ? (size_t)width * bytes : 0;
    for (uint32_t y = 0; y < down; y++) {
        const uint8_t* row = from + (size_t)y * 2 * width * bytes;
        for (uint32_t x = 0; x < across; x++, row += 2 * bytes)
            for (int c = 0; c < bytes; c++)
                *to++ = (uint8_t)((row[c] + row[c + right] + row[c + below] + row[c + below + right] + 2) / 4);
    }
}

static const char* unpack(const uint8_t* data, size_t size, TexmodsImage* image)
{
    Layout layout;
    const char* error = parse_dds(data, size, &layout);
    if (error) return error;
    int block = block_bytes(layout.format), pixel_bytes = layout.format == TEXMODS_R8 ? 1 : 4;
    image->format = layout.format;
    image->width = layout.width;
    image->height = layout.height;
    image->levels = layout.levels;
    int make_levels = !block && layout.levels == 1;
    if (make_levels) image->levels = full_chain(layout.width, layout.height);
    if (image->levels > TEXMODS_LEVELS) image->levels = TEXMODS_LEVELS;
    image->size = 0;
    for (uint32_t i = 0; i < image->levels; i++) {
        image->offsets[i] = image->size;
        size_t bytes = level_bytes(image->format, halve(image->width, i), halve(image->height, i));
        image->size += (bytes + STAGE_ALIGN - 1) & ~(size_t)(STAGE_ALIGN - 1);
    }
    uint8_t* made = make_levels ? malloc(image->size) : NULL;
    if (make_levels && !made) return "out of memory";
    if (!host.open_stage(image->size, &image->stage)) {
        free(made);
        return "out of memory";
    }
    uint8_t* to = made ? made : image->stage.data;
    data += layout.start;
    for (uint32_t i = 0; i < layout.levels; i++) {
        uint32_t width = halve(layout.width, i), height = halve(layout.height, i);
        size_t bytes = level_bytes(layout.format, width, height);
        if (block) memcpy(to + image->offsets[i], data, bytes);
        else {
            bytes = (size_t)width * height * layout.source_bytes;
            convert(to + image->offsets[i], data, (size_t)width * height, &layout);
        }
        data += bytes;
    }
    if (!made) return NULL;
    for (uint32_t i = 1; i < image->levels; i++)
        shrink(made + image->offsets[i], made + image->offsets[i - 1], halve(image->width, i - 1),
               halve(image->height, i - 1), pixel_bytes);
    memcpy(image->stage.data, made, image->size);
    free(made);
    return NULL;
}

static int load_file(const wchar_t* path, TexmodsImage* image)
{
    const char* error = "the file could not be read";
    uint8_t* data = NULL;
    LARGE_INTEGER size = {0};
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                              OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD got = 0;
        if (GetFileSizeEx(file, &size) && (size_t)size.QuadPart > FILE_LIMIT) error = "the file is larger than 1 GB";
        else if (size.QuadPart && (data = malloc((size_t)size.QuadPart)) &&
                 ReadFile(file, data, (DWORD)size.QuadPart, &got, NULL) && got == size.QuadPart)
            error = unpack(data, got, image);
        CloseHandle(file);
        free(data);
    }
    if (!error) return 1;
    char name[PATH_SIZE];
    utf8(short_path(path), name, sizeof name);
    fprintf(stderr, "[TEXMODS] %s: %s\n", name, error);
    return 0;
}

static DWORD WINAPI loader_main(LPVOID argument)
{
    (void)argument;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        AcquireSRWLockExclusive(&load_lock);
        while (!load_first || ready_bytes > READY_LIMIT)
            SleepConditionVariableSRW(&load_wake, &load_lock, INFINITE, 0);
        Load* load = load_first;
        load_first = load->next;
        if (!load_first) load_last = NULL;
        ReleaseSRWLockExclusive(&load_lock);
        load->next = NULL;
        load->failed = !load_file(load->path, &load->image);
        AcquireSRWLockExclusive(&load_lock);
        if (ready_last) ready_last->next = load;
        else ready_first = load;
        ready_last = load;
        if (!load->failed) ready_bytes += load->image.size;
        ReleaseSRWLockExclusive(&load_lock);
    }
}

static void announce(Entry* entry, const TexmodsImage* image)
{
    if (entry->announced) return;
    entry->announced = 1;
    char name[PATH_SIZE];
    utf8(short_path(entry->path), name, sizeof name);
    fprintf(stderr, "[TEXMODS] %016llX replaced by %s (%ux%u, %u level(s))\n", (unsigned long long)entry->hash, name,
            image->width, image->height, image->levels);
}

int texmods_find(uint64_t hash)
{
    const Entry* entry = find_entry(hash);
    return entry && !entry->failed;
}

int texmods_fetch(uint64_t hash, TexmodsImage* image)
{
    Entry* entry = find_entry(hash);
    if (!entry || entry->failed || entry->queued) return 0;
    if (instant_bytes + entry->file_size <= INSTANT_LIMIT) {
        instant_bytes += entry->file_size;
        *image = (TexmodsImage){.hash = hash};
        entry->failed = !load_file(entry->path, image);
        if (entry->failed) return 0;
        announce(entry, image);
        return 1;
    }
    size_t length = wcslen(entry->path) + 1;
    Load* load = calloc(1, sizeof *load + length * sizeof *load->path);
    if (!load) return 0;
    memcpy(load->path, entry->path, length * sizeof *load->path);
    load->generation = generation;
    load->image.hash = hash;
    AcquireSRWLockExclusive(&load_lock);
    if (!loader_started) {
        HANDLE thread = CreateThread(NULL, 0, loader_main, NULL, 0, NULL);
        loader_started = thread != NULL;
        if (thread) CloseHandle(thread);
    }
    if (load_last) load_last->next = load;
    else load_first = load;
    load_last = load;
    ReleaseSRWLockExclusive(&load_lock);
    WakeConditionVariable(&load_wake);
    entry->queued = 1;
    return 0;
}

int texmods_take(TexmodsImage* image)
{
    for (;;) {
        AcquireSRWLockExclusive(&load_lock);
        Load* load = ready_first;
        if (load) {
            ready_first = load->next;
            if (!ready_first) ready_last = NULL;
            if (!load->failed) ready_bytes -= load->image.size;
        }
        ReleaseSRWLockExclusive(&load_lock);
        if (!load) return 0;
        WakeConditionVariable(&load_wake);
        int current = load->generation == generation, failed = load->failed;
        *image = load->image;
        free(load);
        if (!current) {
            if (!failed) host.close_stage(&image->stage);
            continue;
        }
        Entry* entry = find_entry(image->hash);
        if (entry) {
            entry->queued = 0;
            entry->failed = failed;
            if (!failed) announce(entry, image);
        }
        if (!failed) return 1;
    }
}

static void drop_queue(void)
{
    AcquireSRWLockExclusive(&load_lock);
    Load* load = load_first;
    load_first = load_last = NULL;
    ReleaseSRWLockExclusive(&load_lock);
    while (load) {
        Load* next = load->next;
        free(load);
        load = next;
    }
}

int texmods_update(void)
{
    instant_bytes = 0;
    int wanted = settings_get(SETTING_TEXTURE_REPLACEMENTS);
    if (!host.open_stage || (wanted == replacing && !reload_wanted)) return 0;
    int had = entry_count;
    replacing = wanted;
    reload_wanted = 0;
    generation++;
    drop_queue();
    if (replacing) scan_mods();
    else clear_entries();
    if (replacing) fprintf(stderr, "[TEXMODS] %d replacement(s) in the mods folder\n", entry_count);
    else fprintf(stderr, "[TEXMODS] texture replacements are off\n");
    revision++;
    return had || entry_count;
}

void texmods_reload(void)
{
    reload_wanted = 1;
}

void texmods_start(const TexmodsHost* wanted)
{
    DWORD length = GetModuleFileNameW(NULL, root, PATH_SIZE);
    wchar_t* name = length && length < PATH_SIZE ? wcsrchr(root, L'\\') : NULL;
    if (!name) {
        fprintf(stderr, "[TEXMODS] could not locate the folder of the executable\n");
        return;
    }
    name[1] = L'\0';
    host = *wanted;
    texmods_update();
}

int texmods_dumping(void)
{
    return host.open_stage && settings_get(SETTING_TEXTURE_DUMP);
}

int texmods_count(void)
{
    return entry_count;
}

static int dump_path(uint64_t hash, const wchar_t* suffix, wchar_t* path)
{
    return _snwprintf_s(path, PATH_SIZE, _TRUNCATE, L"%lsdump\\textures\\%016llX.dds%ls", root,
                        (unsigned long long)hash, suffix) >= 0;
}

int texmods_dumped(uint64_t hash)
{
    wchar_t path[PATH_SIZE];
    return dump_path(hash, L"", path) && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static int write_all(HANDLE file, const void* data, size_t size)
{
    DWORD written;
    return WriteFile(file, data, (DWORD)size, &written, NULL) && written == size;
}

static int write_levels(HANDLE file, const Dump* dump)
{
    const TexmodsGuest* guest = &dump->guest;
    int compressed = tex_is_dxt(guest->format), single = GCM_TEX_FMT(guest->format) == 0x81;
    uint32_t* pixels = compressed ? NULL : malloc((size_t)guest->width * guest->height * 4);
    if (!compressed && !pixels) return 0;
    const uint8_t* source = dump->data;
    int ok = 1;
    for (uint32_t i = 0; i < guest->levels && ok; i++) {
        uint32_t width = halve(guest->width, i), height = halve(guest->height, i);
        size_t count = (size_t)width * height;
        if (compressed) ok = write_all(file, source, (size_t)((width + 3) / 4) * ((height + 3) / 4) * tex_bpp(guest->format));
        else if ((ok = tex_decode_level(source, pixels, guest->format, width, height, guest->pitch))) {
            if (single)
                for (size_t p = 0; p < count; p++) ((uint8_t*)pixels)[p] = (uint8_t)pixels[p];
            ok = write_all(file, pixels, single ? count : count * 4);
        }
        source += tex_level_bytes(guest->format, width, height, 1, guest->pitch);
    }
    free(pixels);
    return ok;
}

static int write_dump(const Dump* dump)
{
    const TexmodsGuest* guest = &dump->guest;
    uint32_t format = GCM_TEX_FMT(guest->format);
    int compressed = tex_is_dxt(guest->format), single = format == 0x81;
    DdsHeader header = {.magic = FOURCC('D', 'D', 'S', ' '), .size = 124, .flags = 0x1007 | (compressed ? 0x80000 : 8),
                        .height = guest->height, .width = guest->width, .levels = guest->levels,
                        .pixels = {.size = 32}, .caps = {0x1000}};
    if (guest->levels > 1) {
        header.flags |= 0x20000;
        header.caps[0] |= 0x400008;
    }
    if (compressed) {
        header.pitch = ((guest->width + 3) / 4) * ((guest->height + 3) / 4) * tex_bpp(guest->format);
        header.pixels.flags = DDS_FOURCC;
        header.pixels.fourcc = format == 0x86 ? FOURCC('D', 'X', 'T', '1') : format == 0x87 ? FOURCC('D', 'X', 'T', '3')
                                                                                         : FOURCC('D', 'X', 'T', '5');
    } else if (single) {
        header.pitch = guest->width;
        header.pixels = (DdsPixels){.size = 32, .flags = DDS_LUMINANCE, .bits = 8, .red = 0xff};
    } else {
        header.pitch = guest->width * 4;
        header.pixels = (DdsPixels){.size = 32, .flags = DDS_RGB | DDS_ALPHA, .bits = 32, .red = 0xff0000,
                                    .green = 0xff00, .blue = 0xff, .alpha = 0xff000000};
    }
    wchar_t folder[PATH_SIZE], path[PATH_SIZE], part[PATH_SIZE];
    if (!dump_path(dump->hash, L"", path) || !dump_path(dump->hash, L".part", part)) return 0;
    for (int i = 0; i < 2; i++) {
        _snwprintf_s(folder, PATH_SIZE, _TRUNCATE, i ? L"%lsdump\\textures" : L"%lsdump", root);
        CreateDirectoryW(folder, NULL);
    }
    HANDLE file = CreateFileW(part, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    int ok = write_all(file, &header, sizeof header) && write_levels(file, dump);
    CloseHandle(file);
    ok = ok && MoveFileExW(part, path, MOVEFILE_REPLACE_EXISTING);
    if (!ok) DeleteFileW(part);
    return ok;
}

static DWORD WINAPI writer_main(LPVOID argument)
{
    (void)argument;
    int warned = 0;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        AcquireSRWLockExclusive(&dump_lock);
        while (!dump_first) SleepConditionVariableSRW(&dump_wake, &dump_lock, INFINITE, 0);
        Dump* dump = dump_first;
        dump_first = dump->next;
        if (!dump_first) dump_last = NULL;
        ReleaseSRWLockExclusive(&dump_lock);
        if (!texmods_dumped(dump->hash) && !write_dump(dump) && !warned++)
            fprintf(stderr, "[TEXMODS] could not save %016llX.dds in dump\\textures\n", (unsigned long long)dump->hash);
        AcquireSRWLockExclusive(&dump_lock);
        dump_bytes -= dump->size;
        ReleaseSRWLockExclusive(&dump_lock);
        free(dump);
    }
}

int texmods_dump(uint64_t hash, const TexmodsGuest* guest, const uint8_t* source, size_t size)
{
    AcquireSRWLockShared(&dump_lock);
    int busy = dump_bytes && dump_bytes + size > DUMP_LIMIT;
    ReleaseSRWLockShared(&dump_lock);
    Dump* dump = busy ? NULL : malloc(sizeof *dump + size);
    if (!dump) return 0;
    dump->next = NULL;
    dump->hash = hash;
    dump->guest = *guest;
    dump->size = size;
    memcpy(dump->data, source, size);
    AcquireSRWLockExclusive(&dump_lock);
    if (!writer_started) {
        HANDLE thread = CreateThread(NULL, 0, writer_main, NULL, 0, NULL);
        writer_started = thread != NULL;
        if (thread) CloseHandle(thread);
    }
    if (dump_last) dump_last->next = dump;
    else dump_first = dump;
    dump_last = dump;
    dump_bytes += size;
    ReleaseSRWLockExclusive(&dump_lock);
    WakeConditionVariable(&dump_wake);
    return 1;
}

void texmods_browse(void)
{
    browse_wanted = 1;
    message[0] = '\0';
}

int texmods_browse_wanted(void)
{
    int wanted = browse_wanted;
    browse_wanted = 0;
    return wanted;
}

void texmods_show(TexmodsView* shown, int count, uint32_t* thumbs)
{
    free(views);
    free(view_thumbs);
    views = shown;
    view_thumbs = thumbs;
    view_count = count;
    revision++;
}

const TexmodsView* texmods_views(int* count)
{
    *count = view_count;
    return views;
}

void texmods_ask_dump(int view)
{
    if (view >= 0 && view < view_count) asked_dump = views[view].hash;
}

uint64_t texmods_asked_dump(void)
{
    uint64_t asked = asked_dump;
    asked_dump = 0;
    return asked;
}

void texmods_answer_dump(uint64_t hash, int saved)
{
    for (int i = 0; i < view_count; i++)
        if (saved && views[i].hash == hash) views[i].dumped = 1;
    snprintf(message, sizeof message, saved ? "Saved to dump/textures/%016llX.dds."
                                            : "%016llX is no longer in memory. Refresh the list.", (unsigned long long)hash);
    revision++;
}

const char* texmods_message(void)
{
    return message;
}

unsigned texmods_revision(void)
{
    return revision;
}
