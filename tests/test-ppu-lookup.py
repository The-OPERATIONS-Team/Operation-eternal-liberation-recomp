"""Compile the generated PPU dispatch routines with a small adversarial table."""
from pathlib import Path
import subprocess
import sys
import tempfile

source = (Path(__file__).resolve().parents[1] / "src/recompile_main.cpp").read_text()
def routine(name):
    start = source.index("static PPCFunc* g_pages" if name == "ppu_lookup" else "PPCFunc " + name + "(")
    return source[start:source.index('\n)"', start)]

code = """
#include <stdint.h>
#include <stdlib.h>
#include <assert.h>
typedef void (*PPCFunc)(void);
typedef struct { uint32_t resume_pc; } PPUContext;
typedef struct { uint32_t a; PPCFunc f; } PPCEnt;
typedef struct { uint32_t a, e; PPCFunc f; } PPCExt;
static void first(void) {}
static void second(void) {}
static void sub_lookup_fallback(void) {}
static __thread uint32_t g_lookup_miss_ea;
static const PPCEnt g_tab[] = {{0, first}, {0x10004, second}};
static const PPCExt g_ext[] = {{0, 16, first}, {0x10004, 0x10010, second}};
enum { g_tab_n = 2, g_ext_n = 2 };
""" + routine("ppu_lookup") + routine("ppu_lookup_ex") + """
int main(void) {
    assert(ppu_lookup_init());
    assert(ppu_lookup(0)==first && ppu_lookup(0x10004)==second);
    assert(ppu_lookup(0x20000) == sub_lookup_fallback);
    PPUContext c = {0};
    for (int i = 0; i < 100; ++i) {
        // Exercise two pages, interior resumes and misaligned targets.
        uint32_t a = (i & 2) ? 0x10004 : 0;
        PPCFunc f = a ? second : first;
        c.resume_pc = 123;
        assert(ppu_lookup_ex(a, &c) == f && c.resume_pc == 123);
        assert(ppu_lookup_ex(a+4, &c) == f && c.resume_pc == a+4);
        assert(ppu_lookup_ex(a+1, &c) == sub_lookup_fallback && g_lookup_miss_ea == a+1);
        assert(ppu_lookup_ex(16, &c) == sub_lookup_fallback && g_lookup_miss_ea == 16);
    }
}
"""
with tempfile.TemporaryDirectory() as temp:
    path = Path(temp) / "test.c"
    path.write_text(code)
    exe = path.with_suffix(".exe")
    subprocess.run([sys.argv[1], "-O2", path, "-o", exe], check=True)
    subprocess.run([exe], check=True)
