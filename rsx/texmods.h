#pragma once
#include <stddef.h>
#include <stdint.h>

enum { TEXMODS_LEVELS = 16 };

typedef enum {
    TEXMODS_BC1, TEXMODS_BC2, TEXMODS_BC3, TEXMODS_BC4, TEXMODS_BC5, TEXMODS_BC7, TEXMODS_BGRA8, TEXMODS_R8
} TexmodsFormat;

typedef struct {
    uint8_t* data;
    uint64_t buffer, memory;
} TexmodsStage;

typedef struct {
    uint64_t hash;
    TexmodsFormat format;
    uint32_t width, height, levels;
    size_t offsets[TEXMODS_LEVELS], size;
    TexmodsStage stage;
} TexmodsImage;

typedef struct {
    int (*open_stage)(size_t size, TexmodsStage* stage);
    void (*close_stage)(const TexmodsStage* stage);
    uint32_t max_size;
    int compressed;
} TexmodsHost;

typedef struct {
    uint32_t format, width, height, levels, pitch;
} TexmodsGuest;

typedef struct {
    uint64_t hash;
    TexmodsGuest guest;
    int replaced, dumped;
    uint32_t thumb_width, thumb_height;
    const uint32_t* thumb;
} TexmodsView;

void texmods_start(const TexmodsHost* host);
int texmods_update(void);
void texmods_reload(void);

int texmods_dumping(void);
int texmods_count(void);

uint64_t texmods_hash(const uint8_t* level, const TexmodsGuest* guest);
int texmods_find(uint64_t hash);
int texmods_fetch(uint64_t hash, TexmodsImage* image);
int texmods_take(TexmodsImage* image);

int texmods_dumped(uint64_t hash);
int texmods_dump(uint64_t hash, const TexmodsGuest* guest, const uint8_t* source, size_t size);

void texmods_browse(void);
int texmods_browse_wanted(void);
void texmods_show(TexmodsView* views, int count, uint32_t* thumbs);
const TexmodsView* texmods_views(int* count);
void texmods_ask_dump(int view);
uint64_t texmods_asked_dump(void);
void texmods_answer_dump(uint64_t hash, int saved);
const char* texmods_message(void);
unsigned texmods_revision(void);
