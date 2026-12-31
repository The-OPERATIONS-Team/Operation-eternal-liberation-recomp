#pragma once
#include <stdint.h>

enum { PAC_FLAT, PAC_CUBE, PAC_SHADOW };

typedef struct {
    int       fragment;
    uint32_t  nwords;
    uint32_t* words;
    uint32_t  ctrl;
    uint32_t  textures;
    uint8_t   kinds[16];
} PacProgram;

int  pac_programs(const char* path, PacProgram** out, volatile long* stop);
void pac_free(PacProgram* programs, int n);
