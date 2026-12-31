#include "pac.h"
#include "fp_decode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEAD = 20, ENTRY = 72, PIECE = 12, BLOCK = 16, CONTAINER = 32, DESCRIPTION = 32,
       MAX_TABLE = 32 << 20, MAX_BLOCK = 1 << 20, MAX_ENTRY = 64 << 20, MAX_PROGRAMS = 1 << 16, EMPTY_RUN = 24 };

typedef struct { const uint8_t* in; size_t n, at; uint8_t* out; size_t cap, to; uint64_t bits; unsigned have; int ended; } Inflate;
typedef struct { uint16_t fast[1024], count[16], symbol[288]; } Code;
typedef struct { uint8_t* data; size_t n, cap; } Bytes;
typedef struct { PacProgram* list; int n, cap; uint64_t* seen; int nseen; } Programs;

static uint32_t be32(const uint8_t* p){ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }

static void pi_divide(const uint32_t* from, uint32_t by, uint32_t* to, int first, int n){
    uint64_t rest=0;
    for(int i=first;i<n;i++){ uint64_t part=rest<<32|from[i]; to[i]=(uint32_t)(part/by); rest=part%by; }
}
static void pi_arctan(uint32_t* sum, int n, uint32_t times, uint32_t x, int subtract){
    uint32_t power[517]={0}, term[517]={0};
    power[0]=times;
    pi_divide(power,x,power,0,n);
    int first=0;
    for(uint32_t odd=1;;odd+=2){
        while(first<n&&!power[first]) term[first++]=0;
        if(first==n) return;
        pi_divide(power,odd,term,first,n);
        uint64_t carry=subtract?1:0;
        for(int i=n-1;i>=0;i--){ carry+=(uint64_t)sum[i]+(subtract?~term[i]:term[i]); sum[i]=(uint32_t)carry; carry>>=32; }
        subtract=!subtract;
        pi_divide(power,x*x,power,first,n);
    }
}
static void block_key(uint32_t number, uint8_t key[8]){
    uint32_t sum[517]={0};
    pi_arctan(sum,517,16,5,0);
    pi_arctan(sum,517,4,239,1);
    for(int i=0;i<8;i++) key[i]=(uint8_t)(sum[1+(number&0xff)*2+1+i/4]>>(24-8*(i%4)));
}

static uint32_t block_crc(const uint8_t* p, size_t n){
    uint32_t table[256], v=0xffffffffu;
    for(uint32_t i=0;i<256;i++){ uint32_t c=i<<24; for(int b=0;b<8;b++) c=c<<1^(c>>31?0x04c11db7u:0); table[i]=c; }
    while(n--) v=v<<8^table[v>>24^*p++];
    return ~v;
}

static int code_build(Code* c, const uint8_t* lengths, int n){
    uint16_t place[17]={0}; uint32_t next[17]={0};
    memset(c,0,sizeof *c);
    for(int i=0;i<n;i++) c->count[lengths[i]]++;
    int used=n-c->count[0], left=1;
    c->count[0]=0;
    for(int l=1;l<=15;l++){
        left=left*2-c->count[l];
        if(left<0) return 0;
        place[l+1]=(uint16_t)(place[l]+c->count[l]);
        next[l+1]=(next[l]+c->count[l])<<1;
    }
    if(left>0&&used>1) return 0;
    for(int i=0;i<n;i++){
        unsigned l=lengths[i];
        if(!l) continue;
        c->symbol[place[l]++]=(uint16_t)i;
        uint32_t code=next[l]++, turned=0;
        if(l>10) continue;
        for(unsigned b=0;b<l;b++) turned|=(code>>b&1)<<(l-1-b);
        for(uint32_t at=turned;at<1024;at+=1u<<l) c->fast[at]=(uint16_t)(i<<4|l);
    }
    return 1;
}
static void bits_fill(Inflate* z){ while(z->have<=56&&z->at<z->n){ z->bits|=(uint64_t)z->in[z->at++]<<z->have; z->have+=8; } }
static void bits_drop(Inflate* z, unsigned n){
    if(n>z->have){ z->ended=1; z->have=0; z->bits=0; return; }
    z->bits>>=n; z->have-=n;
}
static uint32_t bits_take(Inflate* z, unsigned n){
    if(z->have<n) bits_fill(z);
    uint32_t v=(uint32_t)(z->bits&((1ull<<n)-1));
    bits_drop(z,n);
    return v;
}
static uint32_t code_next(Inflate* z, const Code* c){
    if(z->have<15) bits_fill(z);
    uint16_t found=c->fast[z->bits&1023];
    if(found){ bits_drop(z,found&15); return found>>4; }
    int value=0, first=0, index=0;
    for(unsigned l=1;l<=15;l++){
        value|=(int)(z->bits>>(l-1)&1);
        int count=c->count[l];
        if(value-count<first){ bits_drop(z,l); return c->symbol[index+(value-first)]; }
        index+=count; first=(first+count)<<1; value<<=1;
    }
    return 0xffff;
}
static int inflate_codes(Inflate* z, Code* lit, Code* dist){
    static const uint8_t order[19]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    uint8_t lengths[320]={0};
    uint32_t nlit=bits_take(z,5)+257, ndist=bits_take(z,5)+1, some=bits_take(z,4)+4;
    if(z->ended||nlit>286||ndist>30) return 0;
    for(uint32_t i=0;i<some;i++) lengths[order[i]]=(uint8_t)bits_take(z,3);
    if(z->ended||!code_build(lit,lengths,19)) return 0;
    memset(lengths,0,sizeof lengths);
    for(uint32_t i=0;i<nlit+ndist;){
        uint32_t s=code_next(z,lit);
        if(z->ended||s>18||(s==16&&!i)) return 0;
        if(s<16){ lengths[i++]=(uint8_t)s; continue; }
        uint8_t v=s==16?lengths[i-1]:0;
        uint32_t times=s==16?3+bits_take(z,2):s==17?3+bits_take(z,3):11+bits_take(z,7);
        if(z->ended||times>nlit+ndist-i) return 0;
        memset(lengths+i,v,times); i+=times;
    }
    return lengths[256]&&code_build(lit,lengths,(int)nlit)&&code_build(dist,lengths+nlit,(int)ndist);
}
static int inflate_block(Inflate* z, const Code* lit, const Code* dist){
    static const uint16_t length[29]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const uint8_t length_bits[29]={0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t distance[30]={1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const uint8_t distance_bits[30]={0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    for(;;){
        uint32_t s=code_next(z,lit);
        if(z->ended||s>285) return 0;
        if(s==256) return 1;
        if(s<256){ if(z->to==z->cap) return 0; z->out[z->to++]=(uint8_t)s; continue; }
        size_t n=length[s-257]+bits_take(z,length_bits[s-257]);
        uint32_t f=code_next(z,dist);
        if(z->ended||f>29) return 0;
        size_t back=distance[f]+bits_take(z,distance_bits[f]);
        if(z->ended||back>z->to||n>z->cap-z->to) return 0;
        for(size_t i=0;i<n;i++) z->out[z->to+i]=z->out[z->to+i-back];
        z->to+=n;
    }
}
static int inflate_all(const uint8_t* in, size_t n, uint8_t* out, size_t cap){
    Inflate z={.in=in,.n=n,.out=out,.cap=cap};
    Code lit, dist;
    for(;;){
        uint32_t last=bits_take(&z,1), kind=bits_take(&z,2);
        if(z.ended||kind==3) return 0;
        if(!kind){
            bits_drop(&z,z.have%8);
            uint32_t size=bits_take(&z,16), check=bits_take(&z,16);
            if(z.ended||(size^check)!=0xffff) return 0;
            z.at-=z.have/8; z.bits=0; z.have=0;
            if(z.n-z.at<size||z.cap-z.to<size) return 0;
            memcpy(z.out+z.to,z.in+z.at,size); z.at+=size; z.to+=size;
        } else {
            if(kind==1){
                uint8_t l[288];
                for(int i=0;i<288;i++) l[i]=i<144?8:i<256?9:i<280?7:8;
                code_build(&lit,l,288); memset(l,5,32); code_build(&dist,l,32);
            } else if(!inflate_codes(&z,&lit,&dist)) return 0;
            if(!inflate_block(&z,&lit,&dist)) return 0;
        }
        if(last) return z.to==z.cap;
    }
}

static int read_at(FILE* f, uint64_t at, void* to, size_t n){ return !_fseeki64(f,(long long)at,SEEK_SET)&&fread(to,1,n,f)==n; }

static int unpack(FILE* f, const uint8_t* e, const uint8_t key[8], int whole, Bytes* out){
    uint64_t at=be32(e+52), end=at+be32(e+56);
    uint32_t size=be32(e+20), number=0;
    uint8_t* packed=(uint8_t*)malloc(MAX_BLOCK);
    int ok=packed!=0;
    out->n=0;
    while(ok&&at<end&&out->n<size&&(whole||!number)){
        uint8_t h[BLOCK];
        if(!read_at(f,at,h,BLOCK)){ ok=0; break; }
        uint32_t kind=be32(h), check=be32(h+4), n=be32(h+8), np=be32(h+12);
        int stored=kind>>16==0x4302;
        ok=(stored||kind>>16==0x4301)&&(kind&0xffff)==(number&0xffff)&&n&&n<=MAX_BLOCK&&n<=size-out->n&&
           np&&np<=MAX_BLOCK&&(!stored||n==np)&&fread(packed,1,np,f)==np;
        if(!ok) break;
        if(out->n+n>out->cap){
            size_t cap=whole?size:out->n+n;
            uint8_t* p=(uint8_t*)realloc(out->data,cap);
            if(!p){ ok=0; break; }
            out->data=p; out->cap=cap;
        }
        for(uint32_t i=0;i<np;i++) packed[i]^=key[i&7];
        if(stored) memcpy(out->data+out->n,packed,n);
        else ok=inflate_all(packed,np,out->data+out->n,n);
        ok=ok&&block_crc(out->data+out->n,n)==check;
        out->n+=n; at+=BLOCK+(uint64_t)np; number++;
    }
    free(packed);
    return ok&&out->n&&(!whole||out->n==size);
}

static int holds_programs(const uint8_t* d, size_t n, size_t at, int depth){
    if(depth>8||at>n||n-at<4) return 0;
    uint32_t count=be32(d+at);
    if(count>(n-at-4)/8) count=(uint32_t)((n-at-4)/8);
    for(uint32_t i=0;i<count;i++){
        uint32_t kind=be32(d+at+4+i*8), where=be32(d+at+8+i*8);
        if(kind==1){ if(holds_programs(d,n,at+where,depth+1)) return 1; continue; }
        if(kind||where>n-at||n-at-where<16) continue;
        size_t file=at+be32(d+at+where+8);
        if(file<=n&&n-file>=4&&!memcmp(d+file,"NSP3",4)) return 1;
    }
    return 0;
}

static void find_kinds(PacProgram* p){
    uint32_t writer[128][4]={0}, number=0;
    uint8_t moved[128][4]={0};
    for(uint32_t at=0;at+4<=p->nwords;at+=4){
        const uint32_t* w=p->words+at;
        uint32_t op=(w[0]>>24&63)|(w[2]>>31)<<6, unit=w[0]>>17&15, x=w[1]>>9&3, y=w[1]>>11&3, z=w[1]>>13&3;
        int reads=op==0x17||op==0x2f||op==0x31, three=x!=y&&y!=z&&x!=z;
        number++;
        if(reads||op==0x18) p->textures|=1u<<unit;
        if(op==0x18) p->kinds[unit]=PAC_SHADOW;
        else if(reads&&three&&p->kinds[unit]==PAC_FLAT){
            if((w[1]&3)==1&&w[3]>>31) p->kinds[unit]=PAC_CUBE;
            else if(!(w[1]&3)){
                uint32_t r=(w[1]>>2&63)+(w[1]&0x100?64:0), *by=writer[r], last=by[x]>by[y]?by[x]:by[y];
                if(by[x]&&by[y]&&by[z]&&(by[z]>=last||(moved[r][z]&&last-by[z]<=2))) p->kinds[unit]=PAC_CUBE;
            }
        }
        if(op<0x40&&!(w[0]&1u<<30)){
            uint32_t r=(w[0]>>1&63)+(w[0]&0x80?64:0);
            for(int c=0;c<4;c++) if(w[0]&1u<<(9+c)){ writer[r][c]=number; moved[r][c]=op==1; }
        }
        if(op<0x40&&((w[1]&3)==2||(w[2]&3)==2||(w[3]&3)==2)) at+=4;
        if(w[0]&1) break;
    }
}

static uint64_t words_hash(const uint32_t* w, uint32_t n, uint64_t h){
    for(uint32_t i=0;i<n;i++) h=(h^w[i])*0x100000001b3ull;
    return h?h:1;
}
static int take(Programs* all, const uint8_t* d, size_t n){
    if(n<CONTAINER+DESCRIPTION+16) return 0;
    uint32_t profile=be32(d), total=be32(d+8), params=be32(d+12), desc=be32(d+20), size=be32(d+24), code=be32(d+28);
    if((profile!=7003&&profile!=7004)||be32(d+4)!=6||total>n||total>1u<<20||params>4096||desc%4||
       desc<CONTAINER+params*16||desc>=total||code!=desc+DESCRIPTION||code>=total||!size||size%16||size!=total-code) return 0;
    PacProgram p={.fragment=profile==7004,.nwords=size/4};
    const uint8_t* about=d+desc;
    if(p.fragment?size>65536:size>512*16) return 0;
    p.words=(uint32_t*)malloc(size);
    if(!p.words) return 0;
    for(uint32_t i=0;i<p.nwords;i++) p.words[i]=p.fragment?fp_word(d+code+4*i):be32(d+code+4*i);
    if(p.fragment){
        p.ctrl=(uint32_t)(about[18]<2?2:about[18])<<24|0x400|(about[19]?0:0x40)|(about[20]?0xe:0)|(about[21]?0x80:0);
        find_kinds(&p);
    }
    uint64_t h=words_hash(p.words,p.nwords,p.fragment?p.ctrl:~0ull);
    for(int i=0;i<all->n;i++) if(all->seen[i]==h){ free(p.words); return (int)total; }
    if(all->n==all->cap){
        int cap=all->cap?all->cap*2:1024;
        PacProgram* list=(PacProgram*)realloc(all->list,(size_t)cap*sizeof *list);
        if(list) all->list=list;
        uint64_t* seen=(uint64_t*)realloc(all->seen,(size_t)cap*8);
        if(seen) all->seen=seen;
        if(!list||!seen){ free(p.words); return (int)total; }
        all->cap=cap;
    }
    if(all->n>=MAX_PROGRAMS){ free(p.words); return (int)total; }
    all->seen[all->n]=h; all->list[all->n++]=p;
    return (int)total;
}

int pac_programs(const char* path, PacProgram** out, volatile long* stop){
    Programs all={0}; Bytes bytes={0};
    uint8_t head[HEAD], *table=0;
    *out=0;
    FILE* f=fopen(path,"rb");
    if(!f) return 0;
    uint32_t size=0, count=0;
    if(fread(head,1,HEAD,f)==HEAD&&be32(head)==0x44504c01){ count=be32(head+12); size=be32(head+16); }
    if(size&&size<=MAX_TABLE) table=(uint8_t*)malloc(size);
    if(table&&fread(table,1,size,f)==size){
        int empty=0;
        size_t at=0;
        for(uint32_t i=0;i<count&&empty<EMPTY_RUN&&!(stop&&*stop);i++){
            if(size-at<ENTRY||be32(table+at)!=0x46484d01) break;
            const uint8_t* e=table+at;
            uint32_t pieces=be32(e+12), unpacked=be32(e+20);
            if(pieces>(size-at-ENTRY)/PIECE) break;
            at+=ENTRY+(size_t)pieces*PIECE;
            if(!unpacked||unpacked>MAX_ENTRY) continue;
            uint8_t key[8]; block_key(be32(e+68)>>16,key);
            empty++;
            if(!unpack(f,e,key,0,&bytes)||!holds_programs(bytes.data,bytes.n,0,0)||!unpack(f,e,key,1,&bytes)) continue;
            empty=0;
            for(size_t k=0;k+CONTAINER<=bytes.n;){
                int used=0;
                if(!bytes.data[k]&&!bytes.data[k+1]&&bytes.data[k+2]==0x1b) used=take(&all,bytes.data+k,bytes.n-k);
                k+=used?(size_t)used:4;
            }
        }
    }
    free(table); free(bytes.data); free(all.seen);
    fclose(f);
    *out=all.list;
    return all.n;
}
void pac_free(PacProgram* programs, int n){
    for(int i=0;i<n;i++) free(programs[i].words);
    free(programs);
}
