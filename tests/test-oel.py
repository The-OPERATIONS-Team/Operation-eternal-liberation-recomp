"""Run test-oel.py GENERATED_DIR CLANG in a Windows developer shell."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
runtime = (root / 'gen/ppu_rt.c').read_text(encoding='utf-8')
code = r"""
#include <assert.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "ppu_runtime.h"
#include "settings.h"
#include "config.h"
#include "menu.h"
"""
code += runtime[runtime.index('int ppu_oel_debug('):runtime.index('int ppu_acipatch(')]
matching = (root / 'gen/game_matching.c').read_text()
code += 'enum { CREATE_ROOM, JOIN_ROOM, GET_INTERNAL }; static struct { uint64_t room; } context;\n'
code += matching[matching.index('static volatile LONG solo_sortie'):matching.index('// The game resolves')]
# Exercise the actual lifted instructions without loading the game or any save.
blocks = {}
for path in Path(sys.argv[1]).glob('ppc_func_*.c'):
    source = path.read_text()
    if not any(s in source for s in ('ppu_solo_sortie(', 'ppu_oel_debug(', 'ppu_campaign_cleared(', 'ppu_long_missions(', 'ppu_allow_room_rejoin(')):
        continue
    for match in re.finditer(r'^loc_([a-f0-9]+):\n +/\* [^\n]+\*/\n(.*?)(?=^loc_|^})', source, re.M | re.S):
        blocks[match[1]] = match[2]

code += r"""
static double timer(int alternate, int flag) {
    PPUContext state = {0}, *ctx = &state;
    uint8_t base[128] = {0};
    PPU_STFS(base,84,360.f);
    ctx->f[0]=10;
    ctx->f[13]=60;
    ppu_setcrf_s(ctx,7,flag,0);
"""
code += blocks['2a33ac'] + 'if (alternate) {\n' + blocks['2a36f4']
code += '} else {\n' + blocks['2a33d0'] + '} return ctx->f[31]; loc_2a3674: return -1; }\n'
for pc in ('e19f0','e1190','e1bb4','e1a6c','127530','12759c','127640'):
    # Original guest calls return a sentinel when overrides are disabled.
    block = re.sub(r'sub_\w+\(ctx, base\);', 'ctx->r[3]=0;', blocks[pc])
    code += 'static int check_'+pc+'(void){PPUContext state={0}, *ctx=&state;\n'
    code += block+'return (int)ctx->r[3];}\n'
# Count dispatches to the original AddLeftRoomParam helper.
assert 'sub_97288(ctx, base);' in blocks['f0b7c']
code += 'static int records_departure(void){PPUContext state={0}, *ctx=&state; int calls=0;\n'
code += blocks['f0b7c'].replace('sub_97288(ctx, base);', '++calls;') + 'return calls;}\n'
solo = {pc for pc, body in blocks.items() if 'ppu_solo_sortie(' in body}
assert len(solo) == 22, solo
code += 'static int minimum(void){PPUContext state={0}, *ctx=&state;\n'
code += blocks['3c4428'] + 'return (int)ctx->r[3];}\n'
code += r"""
static void check_solo(int enabled) {
    uint8_t b[80] = {0};
    PPU_STD(b,16,123);
    PPU_STW(b,40,1);
    PPU_STW(b,44,80);
    PPU_STW(b,48,80);
    assert(minimum()==2);
    observe_room(JOIN_ROOM,b,0);
    assert(minimum()==2);
    observe_room(CREATE_ROOM,b,0);
    assert(minimum()==2-enabled);
    PPU_STW(b,40,2);
    PPU_STD(b,16,456);
    observe_room(GET_INTERNAL,b,0);
    assert(minimum()==2-enabled);
    PPU_STD(b,16,123);
    observe_room(GET_INTERNAL,b,0);
    assert(minimum()==2);
    PPU_STW(b,40,1);
    observe_room(GET_INTERNAL,b,0);
    assert(minimum()==2);
    PPU_STW(b,48,160);
    observe_room(CREATE_ROOM,b,0);
    assert(minimum()==2);
    PPU_STW(b,48,80);
    observe_room(CREATE_ROOM,b,0);
    assert(minimum()==2-enabled);
    end_room();
    assert(minimum()==2 && !context.room);
}
"""
code += r"""
int main(int argc, char** argv) {
    assert(config_load());
    int first=argc==1;
    assert(check_e19f0()==first && check_e1190()==first);
    assert(check_e1bb4()==first && check_e1a6c()==first);
    assert(check_127530()==8*first && check_12759c()==first && check_127640()==first);
    assert(settings_get(SETTING_LONG_MISSIONS)==!first);
    assert(records_departure()==!first);
    check_solo(first);
    if(!first) return 0;
    assert(timer(0,0)==360 && timer(1,0)==600 && timer(0,1)==-1);
    menu_init();
    menu_input(MENU_TOGGLE);
    menu_input(MENU_PREVIOUS);
    assert(settings_get(SETTING_TEXTURE_REPLACEMENTS) && !settings_get(SETTING_TEXTURE_DUMP));
    assert(menu_image(MENU_FOR_WINDOW,720)->pixels);
    menu_input(MENU_LEFT);
    assert(!settings_get(SETTING_TEXTURE_REPLACEMENTS));
    menu_input(MENU_RIGHT);
    assert(settings_get(SETTING_TEXTURE_REPLACEMENTS));
    menu_input(MENU_PREVIOUS);
    assert(menu_image(MENU_FOR_WINDOW,720)->pixels);
    menu_input(MENU_SELECT);
    assert(timer(0,0)==1800 && timer(1,0)==1800 && timer(0,1)==1800);
    menu_input(MENU_LEFT);
    assert(timer(0,0)==360 && timer(1,0)==600);
    menu_input(MENU_RIGHT);
    menu_input(MENU_DOWN);
    menu_input(MENU_DOWN);
    menu_input(MENU_DOWN);
    menu_input(MENU_LEFT);
    assert(records_departure()==1 && settings_get(SETTING_IGNORE_PENALTY_FILTER));
    menu_input(MENU_RIGHT);
    assert(records_departure()==0);
    menu_input(MENU_LEFT);
    menu_input(MENU_CLOSE);
    assert(!menu_is_open());
}
"""
with tempfile.TemporaryDirectory() as temp:
    folder = Path(temp)
    src, exe, ini = folder/'probe.c', folder/'probe.exe', folder/'config.ini'
    src.write_text(code)
    subprocess.run([sys.argv[2], '-Igen', '-Irsx', '-march=x86-64-v3', src,
                    'gen/config.c', 'gen/settings.c', 'rsx/menu.c', 'rsx/texmods.c',
                    'rsx/tex_decode.c', '-lgdi32', '-luser32',
                    '-o', exe], cwd=root, check=True)
    initial = '[Game]\nFuel = 6\n[Video]\nShowFps = 1\n'
    ini.write_text(initial)
    subprocess.run([exe], cwd=folder, check=True)
    ini.write_text(initial.replace('[Game]', '[Game]\nSoloSortie ='))
    subprocess.run([exe], cwd=folder, check=True)
    saved = ini.read_text().replace('SoloSortie =\n', '')
    assert 'ShowFps = 1' in saved and 'Fuel = 6' in saved
    assert 'AllowRoomRejoin = 0' in saved
    ini.write_text(saved.replace('[Game]', '[Game]\nSoloSortie = 0\nCampaignCleared = 0\nOelDebug = 0'))
    subprocess.run([exe, 'reload'], cwd=folder, check=True)
    print('OEL solo room guards, rejoin, callbacks, timer paths, F4 controls and config persistence passed')
