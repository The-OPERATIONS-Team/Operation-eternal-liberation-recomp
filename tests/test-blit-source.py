"""Run python tests/test-blit-source.py CLANG from a developer shell."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'rsx/vk_xfer.inc').read_text()
lookup = source[source.index('static Surf* surf_find('):source.index('static void surf_to_layout(')]
fixture = r"""
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
typedef struct {
    uint32_t ea,w,h;
    int img,inited,hnext;
    uint64_t last_frame,cver;
} Surf;
#define NSURF 4
static Surf g_surf[NSURF];
static int g_surfhead[1];
static uint64_t g_frame=7;
static uint32_t surf_hkey(uint32_t ea){return 0;}
"""
cases = r"""
int main(void){
    uint32_t base=0x22870000, off=0;
    // Same-frame aliases from the flight capture, with the small one first.
    g_surf[0]=(Surf){base,256,256,1,1,2,7,211};
    g_surf[1]=(Surf){base,1152,648,1,1,3,7,463};
    g_surf[2]=(Surf){base,288,162,1,1,0,6,100};
    g_surfhead[0]=1;
    assert(surf_find(base,1024,648,&off)==g_surf+1 && off==0);
    assert(surf_find(base+4096,128,648,&off)==g_surf+1 && off==4096);
    assert(surf_find(base,256,256,&off)==g_surf && off==0);
    assert(surf_find(base,0,0,&off)==g_surf && off==0);
    assert(surf_find(base+4096,0,0,&off)==g_surf && off==4096);
    // A newer alias contains the first byte but crosses a row or bottom.
    g_surf[0].cver=500;
    assert(surf_find(base+240*4,32,1,&off)==g_surf+1 && off==960);
    assert(surf_find(base+255*1024,1,2,&off)==g_surf+1);
    assert(surf_find(base+240*4,16,1,&off)==g_surf);
    // No full candidate: leave clipping to the transfer path.
    g_surf[1].inited=0;
    assert(surf_find(base+4096,128,648,&off)==g_surf && off==4096);
    assert(!surf_find(base-4,1,1,&off) && off==0);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    c = Path(tmp) / 'lookup.c'
    exe = c.with_suffix('.exe')
    c.write_text(fixture + lookup + cases)
    subprocess.run([sys.argv[1], '-std=c11', '-O2', str(c), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
