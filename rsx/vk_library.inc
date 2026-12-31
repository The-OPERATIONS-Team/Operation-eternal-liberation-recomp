#include "pac.h"

typedef struct { uint64_t key; VkPipeline part; } LibraryPart;
typedef struct { uint64_t hash; uint32_t* words; uint32_t n; int vertex; } LibraryCode;
typedef struct { PipeDesc desc; uint32_t *vs, *fs; uint32_t nvs, nfs; VkPipeline volatile made; } LibraryJob;
typedef struct { AheadHead head; int32_t complete, scale; uint64_t bytes, sum; } LibraryHead;

enum { LIBRARY_PARTS = 8192, LIBRARY_JOBS = 4096 };
#define LIBRARY_MAGIC 0x3130424c41484153ull

static LibraryPart     g_library[LIBRARY_PARTS];
static int             g_library_n;
static VkPipelineCache g_library_cache;
static volatile LONG   g_library_ready, g_library_unsaved, g_library_complete;
static LibraryJob      g_library_job[LIBRARY_JOBS];
static int             g_library_njob;
static HANDLE          g_library_wake;
static LibraryCode*    g_library_code;
static int             g_library_ncode, g_library_cap;
static volatile LONG   g_library_next, g_library_left;
static uint64_t*       g_library_seen;
static char            g_library_path[MAX_PATH];

static uint64_t code_hash(const uint32_t* words, uint32_t n){ return hash_wide(words,(size_t)n*4,AHEAD_SEED)|1; }

static VkPipeline library_part(const PipeDesc* d, int part, uint64_t key, const uint32_t* words, uint32_t n){
    key=(key^(uint64_t)part*0xff51afd7ed558ccdull)|1;
    uint32_t s=(uint32_t)(key>>32)&(LIBRARY_PARTS-1);
    while(g_library[s].key&&g_library[s].key!=key) s=(s+1)&(LIBRARY_PARTS-1);
    if(g_library[s].key) return g_library[s].part;
    if(g_library_n>=LIBRARY_PARTS*3/4) return VK_NULL_HANDLE;
    VkShaderModule m=VK_NULL_HANDLE;
    if(words&&!(m=make_module(words,(int)n))) return VK_NULL_HANDLE;
    VkPipeline made=VK_NULL_HANDLE;
    uint64_t t=words?dp_now():0;
    VkResult r=pipe_part(d,part,m,m,0,g_library_cache,&made);
    if(m) vkDestroyShaderModule(g_dev,m,NULL);
    if(r) return VK_NULL_HANDLE;
    if(words){
        LARGE_INTEGER f; QueryPerformanceFrequency(&f);
        if((dp_now()-t)*1000/(uint64_t)f.QuadPart>=4){
            static int said;
            if(g_library_complete&&said++<64) fprintf(stderr,"[RSXD] %s shader %016llx was not prepared\n",
                                  part==PART_VERTEX?"vertex":"fragment",(unsigned long long)code_hash(words,n));
        }
    }
    g_library[s]=(LibraryPart){key,made}; g_library_n++;
    return made;
}

static DWORD WINAPI library_optimizer(LPVOID arg){
    (void)arg;
    for(int i=0;i<LIBRARY_JOBS;i++){
        WaitForSingleObject(g_library_wake,INFINITE);
        LibraryJob* j=&g_library_job[i];
        VkShaderModule vm=make_module(j->vs,(int)j->nvs), fm=make_module(j->fs,(int)j->nfs);
        VkPipeline made=VK_NULL_HANDLE;
        if(vm&&fm&&pipe_make(&j->desc,vm,fm,&made)==VK_SUCCESS){
            InterlockedExchangePointer((void* volatile*)&j->made,(void*)made);
            InterlockedIncrement(&g_pcache_new);
        }
        if(vm) vkDestroyShaderModule(g_dev,vm,NULL);
        if(fm) vkDestroyShaderModule(g_dev,fm,NULL);
        free(j->vs); free(j->fs); j->vs=j->fs=0;
    }
    return 0;
}
static void library_better(Pipe* p){
    VkPipeline made=g_library_job[p->job-1].made;
    if(made){ p->pipe=made; p->job=0; }
}

static VkPipeline library_link(const PipeDesc* d, const uint32_t* vs, uint32_t nvs, const uint32_t* fs, uint32_t nfs, int* job){
    if(!g_library_ready||g_library_njob>=LIBRARY_JOBS) return VK_NULL_HANDLE;
    const uint32_t* f=d->fixed;
    uint32_t target[2]={f[16],f[17]};
    uint64_t base=hash_u32s(target,2,AHEAD_SEED);
    uint64_t input=hash_u32s(f,2,base);
    input=hash_u32s((const uint32_t*)d->vb,d->nva*sizeof d->vb[0]/4,input);
    input=hash_u32s((const uint32_t*)d->va,d->nva*sizeof d->va[0]/4,input);
    VkPipeline part[4];
    part[0]=library_part(d,PART_INPUT,input,0,0);
    part[1]=library_part(d,PART_VERTEX,hash_u32s(f+2,3,base)^code_hash(vs,nvs),vs,nvs);
    part[2]=library_part(d,PART_FRAGMENT,hash_u32s(f+18,3,hash_u32s(f+5,3,base))^code_hash(fs,nfs),fs,nfs);
    part[3]=library_part(d,PART_OUTPUT,hash_u32s(f+8,8,base),0,0);
    if(!part[0]||!part[1]||!part[2]||!part[3]) return VK_NULL_HANDLE;
    VkPipeline made=VK_NULL_HANDLE;
    if(pipe_part(d,PART_LINK,VK_NULL_HANDLE,VK_NULL_HANDLE,part,g_library_cache,&made)) return VK_NULL_HANDLE;
    LibraryJob* j=&g_library_job[g_library_njob];
    j->desc=*d; j->nvs=nvs; j->nfs=nfs;
    j->vs=(uint32_t*)malloc((size_t)nvs*4); j->fs=(uint32_t*)malloc((size_t)nfs*4);
    if(j->vs&&j->fs){
        memcpy(j->vs,vs,(size_t)nvs*4); memcpy(j->fs,fs,(size_t)nfs*4);
        *job=++g_library_njob;
        ReleaseSemaphore(g_library_wake,1,NULL);
    } else { free(j->vs); free(j->fs); }
    return made;
}

static void library_add(const uint32_t* words, int n, int vertex){
    if(n<=0) return;
    uint64_t h=code_hash(words,(uint32_t)n);
    uint32_t s=(uint32_t)(h>>32)&(AHEAD_SLOTS-1);
    while(g_library_seen[s]&&g_library_seen[s]!=h) s=(s+1)&(AHEAD_SLOTS-1);
    if(g_library_seen[s]||g_library_ncode>=AHEAD_SLOTS/2) return;
    if(g_library_ncode==g_library_cap){
        int cap=g_library_cap?g_library_cap*2:2048;
        LibraryCode* p=(LibraryCode*)realloc(g_library_code,(size_t)cap*sizeof *p);
        if(!p) return;
        g_library_code=p; g_library_cap=cap;
    }
    uint32_t* copy=(uint32_t*)malloc((size_t)n*4);
    if(!copy) return;
    memcpy(copy,words,(size_t)n*4);
    g_library_seen[s]=h;
    g_library_code[g_library_ncode++]=(LibraryCode){h,copy,(uint32_t)n,vertex};
}

static void library_vertex(const PacProgram* p, float scale, uint32_t* out){
    static uint32_t code[512][4];
    if(p->nwords>sizeof code/4) return;
    memset(code,0,sizeof code); memcpy(code,p->words,(size_t)p->nwords*4);
    for(uint32_t half=0;half<2;half++){
        VpProgram vp={.instr=(const uint32_t(*)[4])code,.nconst=468,.vtex_half_mask=half,
                      .point_scale=scale,.point_size_limit=g_point_size_limit};
        uint32_t used=0, outs=0, textures=0;
        EnterCriticalSection(&g_translate_lock);
        int n=vp_translate(&vp,out,262144,&used,&outs,&textures);
        LeaveCriticalSection(&g_translate_lock);
        library_add(out,n,1);
        if(!textures) break;
    }
}
static void library_fragment(const PacProgram* p, float scale, int flat, uint32_t alpha, int turned, uint32_t* out){
    FpProgramSrc fp={.words=p->words,.nwords=p->nwords,.ctrl=p->ctrl,.alpha_func=alpha,
                     .raster_scale_x=scale,.raster_scale_y=scale};
    for(int u=0;u<16;u++){
        fp.remap[u]=u==turned?0xAA93:0xAAE4;
        if(flat) continue;
        if(p->kinds[u]==PAC_CUBE) fp.tex_type[u]=FP_TEX_CUBE;
        if(p->kinds[u]==PAC_SHADOW){ fp.shadow[u]=2; fp.shadow_linear[u]=1; }
    }
    FpMeta meta;
    EnterCriticalSection(&g_translate_lock);
    int n=fp_translate(&fp,out,262144,&meta);
    LeaveCriticalSection(&g_translate_lock);
    library_add(out,n,0);
}
static void library_translate(const PacProgram* p, int n){
    uint32_t* out=(uint32_t*)malloc(262144*4);
    g_library_seen=(uint64_t*)calloc(AHEAD_SLOTS,8);
    float scales[2]={(float)g_render_setting/1000.0f,1.0f};
    for(int pass=0;out&&g_library_seen&&pass<3;pass++)
        for(int k=0;k<2;k++) for(int i=0;i<n;i++){
            if(k&&scales[0]==1.0f) break;
            const PacProgram* q=&p[i];
            if(!q->fragment){ if(!pass) library_vertex(q,scales[k],out); continue; }
            int textures=__builtin_popcount(q->textures), special=0;
            for(int u=0;u<16;u++) special|=q->kinds[u]!=PAC_FLAT;
            if(!pass) library_fragment(q,scales[k],0,0,-1,out);
            else if(pass==1) library_fragment(q,scales[k],0,0x204,-1,out);
            else if(special){ if(textures<=3) library_fragment(q,scales[k],1,0,-1,out); }
            else if(textures<=2){
                library_fragment(q,scales[k],0,0x206,-1,out);
                for(int u=0;u<16;u++) if(q->textures>>u&1) library_fragment(q,scales[k],0,0,u,out);
            }
        }
    free(out); free(g_library_seen); g_library_seen=0;
}

static DWORD WINAPI library_worker(LPVOID arg){
    (void)arg;
    PipeDesc d={0};
    d.fixed[0]=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; d.fixed[15]=15;
    for(;;){
        int i=(int)InterlockedIncrement(&g_library_next)-1;
        if(i>=g_library_ncode) break;
        LibraryCode* q=&g_library_code[i];
        VkShaderModule m=make_module(q->words,(int)q->n);
        VkPipeline made=VK_NULL_HANDLE;
        if(m&&pipe_part(&d,q->vertex?PART_VERTEX:PART_FRAGMENT,m,m,0,g_library_cache,&made)==VK_SUCCESS)
            vkDestroyPipeline(g_dev,made,NULL);
        if(m) vkDestroyShaderModule(g_dev,m,NULL);
        free(q->words); q->words=0;
    }
    InterlockedDecrement(&g_library_left);
    return 0;
}

static LibraryHead library_head(void){
    LibraryHead h={ahead_head(),0,0,0,0};
    h.head.magic=LIBRARY_MAGIC;
    return h;
}
static void library_load(int* complete){
    LibraryHead want=library_head(), head;
    void* data=0;
    FILE* f=fopen(g_library_path,"rb");
    if(f&&fread(&head,sizeof head,1,f)==1&&!memcmp(&head.head,&want.head,sizeof want.head)&&
       head.bytes>32&&head.bytes<=AHEAD_LIMIT*2ull&&(data=malloc((size_t)head.bytes))&&
       fread(data,1,(size_t)head.bytes,f)==head.bytes&&hash_wide(data,(size_t)head.bytes,AHEAD_SEED)==head.sum)
        *complete=head.complete&&head.scale==g_render_setting;
    else head.bytes=0;
    if(f) fclose(f);
    VkPipelineCacheCreateInfo ci={.sType=VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO,
        .initialDataSize=(size_t)head.bytes,.pInitialData=head.bytes?data:0};
    if(vkCreatePipelineCache(g_dev,&ci,NULL,&g_library_cache)){
        ci.initialDataSize=0; ci.pInitialData=0; *complete=0;
        if(vkCreatePipelineCache(g_dev,&ci,NULL,&g_library_cache)) g_library_cache=VK_NULL_HANDLE;
    }
    free(data);
}
static void library_save(void){
    if(!g_library_unsaved) return;
    size_t n=0;
    if(vkGetPipelineCacheData(g_dev,g_library_cache,&n,NULL)||n<=32) return;
    void* p=malloc(n);
    if(p&&!vkGetPipelineCacheData(g_dev,g_library_cache,&n,p)){
        LibraryHead h=library_head();
        h.complete=g_library_complete; h.scale=g_render_setting; h.bytes=n; h.sum=hash_wide(p,n,AHEAD_SEED);
        char temp[MAX_PATH+8]; snprintf(temp,sizeof temp,"%s.tmp",g_library_path);
        CreateDirectoryA("cache",NULL);
        FILE* f=fopen(temp,"wb");
        if(f){
            int ok=fwrite(&h,sizeof h,1,f)==1&&fwrite(p,1,n,f)==n;
            if(fclose(f)) ok=0;
            if(ok&&MoveFileExA(temp,g_library_path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
                InterlockedExchange(&g_library_unsaved,0);
        }
    }
    free(p);
}

static void archive_path(char* out, size_t n){
    const char* e=config_get("Game","UsrDir");
    if(e&&*e){ snprintf(out,n,"%s\\DATA00.PAC",e); return; }
    char exe[MAX_PATH]; DWORD k=GetModuleFileNameA(NULL,exe,sizeof exe);
    char* s=k&&k<sizeof exe?strrchr(exe,'\\'):NULL;
    if(s) *s=0;
    snprintf(out,n,"%s\\game\\USRDIR\\DATA00.PAC",s?exe:".");
    if(GetFileAttributesA(out)==INVALID_FILE_ATTRIBUTES) snprintf(out,n,"vfs\\DATA00.PAC");
}
static DWORD WINAPI library_loader(LPVOID arg){
    (void)arg;
    int complete=0;
    library_load(&complete);
    if(!g_library_cache) return 0;
    InterlockedExchange(&g_library_complete,complete);
    InterlockedExchange(&g_library_ready,1);
    if(complete){ fprintf(stderr,"[RSXD] prepared shaders loaded\n"); return 0; }
    if(g_vr) return 0;
    ULONGLONG t0=GetTickCount64();
    char path[MAX_PATH+64]; archive_path(path,sizeof path);
    PacProgram* programs=0;
    int n=pac_programs(path,&programs,0);
    if(!n){ fprintf(stderr,"[RSXD] no shaders found in %s\n",path); return 0; }
    library_translate(programs,n);
    pac_free(programs,n);
    fprintf(stderr,"[RSXD] preparing %d shaders from %d programs in the game's files\n",g_library_ncode,n);
    SYSTEM_INFO si; GetSystemInfo(&si);
    int count=si.dwNumberOfProcessors>=12?3:si.dwNumberOfProcessors>=6?2:1;
    InterlockedExchange(&g_library_left,count);
    HANDLE t[3]; int made=0;
    for(int i=1;i<count;i++){
        t[made]=CreateThread(NULL,0,library_worker,NULL,CREATE_SUSPENDED,NULL);
        if(t[made]){ SetThreadPriority(t[made],THREAD_PRIORITY_BELOW_NORMAL); ResumeThread(t[made]); made++; }
        else InterlockedDecrement(&g_library_left);
    }
    library_worker(NULL);
    for(int i=0;i<made;i++){ WaitForSingleObject(t[i],INFINITE); CloseHandle(t[i]); }
    free(g_library_code); g_library_code=0;
    InterlockedExchange(&g_library_complete,1);
    InterlockedExchange(&g_library_unsaved,1);
    fprintf(stderr,"[RSXD] %d shaders prepared in %.1f s\n",g_library_ncode,(double)(GetTickCount64()-t0)/1000.0);
    return 0;
}
static void library_start(void){
    if(!rsxvk_have_libraries()) return;
    snprintf(g_library_path,sizeof g_library_path,"%s",g_ahead_path);
    char* end=strstr(g_library_path,"_shaders.bin");
    if(end) memcpy(end,"_library.bin",12);
    g_library_wake=CreateSemaphoreW(NULL,0,LIBRARY_JOBS,NULL);
    HANDLE t=g_library_wake?CreateThread(NULL,0,library_optimizer,NULL,CREATE_SUSPENDED,NULL):NULL;
    if(!t) return;
    SetThreadPriority(t,THREAD_PRIORITY_BELOW_NORMAL); ResumeThread(t); CloseHandle(t);
    t=CreateThread(NULL,0,library_loader,NULL,CREATE_SUSPENDED,NULL);
    if(t){ SetThreadPriority(t,THREAD_PRIORITY_BELOW_NORMAL); ResumeThread(t); CloseHandle(t); }
}
