#include "../gen/ppu_runtime.h"
#include <assert.h>

int main(void){
    _Alignas(16) uint8_t bytes[16];
    for(int i=0;i<16;i++) bytes[i]=(uint8_t)(i*11+3);
    PPUVec out;
    for(int n=0;n<16;n++){
        PPU_LVLX(&out,bytes,n);
        for(int i=0;i<16;i++)
            assert(ppu_vb(&out,i)==(i+n<16?bytes[i+n]:0));
        PPU_LVRX(&out,n?bytes:NULL,n);
        PPUVec waited;
        PPU_LVRX_V(&waited,n?bytes:NULL,n);
        assert(!memcmp(&out,&waited,sizeof out));
        for(int i=0;i<16;i++)
            assert(ppu_vb(&out,i)==(i+n>=16?bytes[i+n-16]:0));
    }
    for(int s=0;s<256;s++){
        PPUVec v[4]={0};
        for(int i=0;i<16;i++){
            ppu_vsb(v,i,i+1);
            ppu_vsb(v+1,i,i+17);
            ppu_vsb(v+2,i,(uint8_t)(s+i));
        }
        for(int alias=0;alias<4;alias++){
            PPUVec tmp[4];
            memcpy(tmp,v,sizeof(v));
            switch(s&15){
            case 0: ppu_vsldoi(tmp+alias,tmp,tmp+1,0); break;
            case 1: ppu_vsldoi(tmp+alias,tmp,tmp+1,1); break;
            case 2: ppu_vsldoi(tmp+alias,tmp,tmp+1,2); break;
            case 3: ppu_vsldoi(tmp+alias,tmp,tmp+1,3); break;
            case 4: ppu_vsldoi(tmp+alias,tmp,tmp+1,4); break;
            case 5: ppu_vsldoi(tmp+alias,tmp,tmp+1,5); break;
            case 6: ppu_vsldoi(tmp+alias,tmp,tmp+1,6); break;
            case 7: ppu_vsldoi(tmp+alias,tmp,tmp+1,7); break;
            case 8: ppu_vsldoi(tmp+alias,tmp,tmp+1,8); break;
            case 9: ppu_vsldoi(tmp+alias,tmp,tmp+1,9); break;
            case 10: ppu_vsldoi(tmp+alias,tmp,tmp+1,10); break;
            case 11: ppu_vsldoi(tmp+alias,tmp,tmp+1,11); break;
            case 12: ppu_vsldoi(tmp+alias,tmp,tmp+1,12); break;
            case 13: ppu_vsldoi(tmp+alias,tmp,tmp+1,13); break;
            case 14: ppu_vsldoi(tmp+alias,tmp,tmp+1,14); break;
            case 15: ppu_vsldoi(tmp+alias,tmp,tmp+1,15); break;
            }
            for(int i=0;i<16;i++)
                assert(ppu_vb(tmp+alias,i)==1+(s&15)+i);
            memcpy(tmp,v,sizeof(v));
            ppu_vperm(tmp+alias,tmp,tmp+1,tmp+2);
            for(int i=0;i<16;i++)
                assert(ppu_vb(tmp+alias,i)==1+((s+i)&31));
        }
    }
    return 0;
}
