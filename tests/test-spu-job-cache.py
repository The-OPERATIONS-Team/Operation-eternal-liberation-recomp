"""Run from a Windows developer shell with python tests/test-spu-job-cache.py CLANG."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "gen/ppu_rt.c").read_text()
diff = source[source.index("static uint32_t jobimg_diff("):source.index("static __thread struct { const uint8_t* ls; uint32_t base, moff;")]
cache = source[source.index("#define JOBFP_LEN"):source.index("typedef struct { SpuBodyFn fn; uint32_t ea, img_off")]
code = r"""
#include <windows.h>
#include <stdint.h>
#include <assert.h>
#include <string.h>
#include "spu_runtime.h"
static uint8_t g_base[0x4000];
static size_t g_size = sizeof g_base;
static void first(SPUContext* c) { c->pc = 1; }
static void second(SPUContext* c) { c->pc = 2; }
const SpuJobGuest g_spu_job_guest[] = {{first,0x1000,0},{second,0x2000,0}};
const unsigned g_spu_njob_guest = 2;
""" + diff + cache + r"""
enum { WORKERS = 8 };
static HANDLE start;
static LONG ready;
static uintptr_t slots[WORKERS], cursors[WORKERS];
static DWORD WINAPI worker(void* arg) {
    unsigned id = (unsigned)(uintptr_t)arg;
    uint8_t ls[0x8000] = {0};
    slots[id] = (uintptr_t)g_jobfp;
    cursors[id] = (uintptr_t)&g_jobfp_next;
    assert(!g_jobfp_next);
    InterlockedIncrement(&ready);
    WaitForSingleObject(start, INFINITE);
    unsigned seed = id+1;
    for(unsigned i=0;i<50000;i++){
        seed = seed * 1664525u + 1013904223u;
        unsigned base=0x4c00 + ((seed>>16)%3)*0x400;
        unsigned which = seed>>31;
        uint8_t* p=ls+base;
        memcpy(p,g_base+0x1000*(1+which),512);
        // Force collisions, negative entries, eviction and restoration.
        int changed = (seed & 7) < 3;
        if(changed) p[0x80+(seed>>10)%200] ^= 1;
        SpuBodyFn yes = which ? second : first;
        SpuBodyFn no = which ? first : second;
        assert(!spu_jobbody_verify(no,ls,base));
        assert(spu_jobbody_verify(yes,ls,base)==!changed);
        assert(spu_jobbody_verify(yes,ls,base)==!changed);
    }
    assert(g_jobfp_next > JOBFP_N);
    // All slots have been reused. Each must appear only in its current bucket.
    for(unsigned i=0;i<JOBFP_N;i++){
        unsigned bucket = jobfp_bucket(g_jobfp[i].fp, g_jobfp[i].base);
        for(unsigned j=0;j<256;j++)
            assert(((g_jobfp_mask[j][i/64] >> (i%64)) & 1) == (j==bucket));
    }
    return 0;
}
int main(void){
    for(unsigned i=0;i<2;i++){
        uint8_t* p=g_base+0x1000*(1+i);
        memcpy(p+0x30,"JOBCRT",6);
        p[0x42]=2;
        p[0x60]=i;
    }
    start=CreateEventW(NULL,TRUE,FALSE,NULL);
    HANDLE h[WORKERS];
    for(unsigned i=0;i<WORKERS;i++){
        h[i]=CreateThread(NULL,0,worker,(void*)(uintptr_t)i,0,NULL);
        assert(h[i]);
    }
    while(InterlockedCompareExchange(&ready,0,0)<WORKERS) Sleep(1);
    SetEvent(start);
    assert(WaitForMultipleObjects(WORKERS,h,TRUE,30000)==WAIT_OBJECT_0);
    for(unsigned i=0;i<WORKERS;i++) {
        for(unsigned j=0;j<i;j++)
            assert(slots[i]!=slots[j] && cursors[i]!=cursors[j]);
        CloseHandle(h[i]);
    }
    assert(!g_jobfp_next);
    CloseHandle(start);
}
"""
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory) / "check.c"
    path.write_text(code)
    exe = path.with_suffix(".exe")
    subprocess.run([sys.argv[1], "-O2", "-march=x86-64-v3", "-I", root / "gen",
                    path, "-o", exe], check=True)
    subprocess.run([exe], check=True, timeout=45)
