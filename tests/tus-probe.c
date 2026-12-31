#include "game_tus.h"
#include "config.h"
#include "rpcn.h"
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { USER=0x80, STATUS_ADDR=0x1000, INFO=0x1400, DATA=0x2000, BUF=0x5000, LEN=8193 };
static uint8_t mem[65536];
static uint32_t tx;

static uint32_t call(const char *op, uint32_t a, uint32_t b, uint32_t c, uint64_t d,
                     uint32_t e, uint32_t f, uint32_t g, uint32_t h)
{
    PPUContext ctx={0};
    ctx.r[1]=0x200;
    ctx.r[3]=a; ctx.r[4]=b; ctx.r[5]=c; ctx.r[6]=d;
    ctx.r[7]=e; ctx.r[8]=f; ctx.r[9]=g; ctx.r[10]=h;
    char name[96];
    snprintf(name,sizeof(name),"sceNpTus%s",op);
    assert(game_tus_hle(name,&ctx,mem,sizeof(mem)));
    return (uint32_t)ctx.r[3];
}

static uint32_t wait_result(void)
{
    assert(!call("WaitAsync",tx,0x100,0,0,0,0,0,0));
    return PPU_LW(mem,0x100);
}

int main(int argc, char **argv)
{
    assert(argc==2 && config_load());
    const char *user=config_get("RPCN","NpId");
    assert(!strcmp(config_get("RPCN","Host"),"127.0.0.1"));
    assert(!strcmp(config_get("RPCN","Port"),"43133") && !strncmp(user,"AciM",4));
    rpcn_start();
    for (int i=0;i<500 && rpcn_status()==RPCN_CONNECTING;i++) Sleep(20);
    assert(rpcn_status()==RPCN_ONLINE);
    memcpy(mem+0x40,"NPWR04428",9);
    strcpy((char*)mem+USER,user);
    uint32_t title=call("CreateTitleCtx",0x40,0,0,0,0,0,0,0);
    tx=call("CreateTransactionCtx",title,0,0,0,0,0,0,0);
    for (int i=0;i<LEN;i++) mem[DATA+i]=(uint8_t)(i*31+i/256);
    PPU_STW(mem,INFO,384);
    memcpy(mem+INFO+8,mem+DATA,384);
    int64_t values[]={-12,0,42};
    for (int i=0;i<3;i++) {
        PPU_STW(mem,0x400+i*4,i*5);
        PPU_STD(mem,0x500+i*8,values[i]);
    }
    if (!strcmp(argv[1],"write")) {
        assert(call("GetData",tx,USER,1,STATUS_ADDR,488,BUF,300,0)==0x8002a44a);
        assert(!call("SetData",tx,USER,1,LEN,4096,DATA,INFO,392));
        assert(!call("SetDataAsync",tx,USER,1,LEN,LEN-4096,DATA+4096,INFO,392));
        assert(!wait_result());
        PPU_STD(mem,0x270,0x300);
        PPU_STW(mem,0x300,12);
        PPU_STW(mem,0x304,0x320);
        PPU_STD(mem,0x320,1);
        assert(call("SetData",tx,USER,1,1,1,DATA,0,0)==0x8002a473);
        assert(call("GetData",tx,USER,1,STATUS_ADDR,488,BUF,LEN,0)==LEN);
        assert(!memcmp(mem+BUF,mem+DATA,LEN));
        uint64_t stamp=PPU_LD(mem,STATUS_ADDR+40);
        assert(stamp);
        PPU_STD(mem,0x320,stamp);
        PPU_STW(mem,0x308,USER);
        assert(!call("SetData",tx,USER,1,LEN,LEN,DATA,INFO,392));
        PPU_STD(mem,0x270,0);
        assert(!call("SetMultiSlotVariableAsync",tx,USER,0x400,0x500,3,0,0,0));
        assert(!wait_result());
        assert(!call("AddAndGetVariableAsync",tx,USER,10,-50,STATUS_ADDR,120,0,0));
        assert(!wait_result());
        assert((int64_t)PPU_LD(mem,STATUS_ADDR+88)==-8 && PPU_LD(mem,STATUS_ADDR+96)==42);
    }
    assert(!call("GetDataAsync",tx,USER,1,STATUS_ADDR,488,BUF,17,0));
    assert(wait_result()==17);
    assert(!call("AbortTransaction",tx,0,0,0,0,0,0,0));
    assert(wait_result()==0x8002a109);
    memset(mem+BUF,0xff,LEN);
    for (unsigned off=0;off<LEN;) {
        unsigned n=call("GetData",tx,USER,1,STATUS_ADDR,488,BUF+off,701,0);
        assert(n==(LEN-off<701?LEN-off:701));
        assert(PPU_LW(mem,STATUS_ADDR+88)==LEN && PPU_LW(mem,STATUS_ADDR+84)==BUF+off);
        assert(!strcmp((char*)mem+STATUS_ADDR,user) && !strcmp((char*)mem+STATUS_ADDR+48,user));
        assert(PPU_LW(mem,STATUS_ADDR+96)==384 && !memcmp(mem+STATUS_ADDR+104,mem+INFO+8,384));
        off+=n;
    }
    assert(!memcmp(mem+BUF,mem+DATA,LEN));
    assert(!call("GetMultiSlotVariableAsync",tx,USER,0x400,STATUS_ADDR,360,3,0,0));
    assert(wait_result()==3);
    values[2]=-8;
    for (int i=0;i<3;i++) {
        assert(PPU_LW(mem,STATUS_ADDR+i*120+36)==1);
        assert((int64_t)PPU_LD(mem,STATUS_ADDR+i*120+88)==values[i]);
    }
    assert(!call("DestroyTransactionCtx",tx,0,0,0,0,0,0,0));
    assert(!call("DestroyTitleCtx",title,0,0,0,0,0,0,0));
    assert(!call("Term",0,0,0,0,0,0,0,0));
    return 0;
}
