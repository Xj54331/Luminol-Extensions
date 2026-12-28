// LumiClean 0.2 | S5 V2.90 | single A: only. No writes at registration.
#include "s5_plugin_abi.h"
#define ID 0x4e4c434cu
#define ROOT "A:\\DCIM"
#define MAX_DIRS 96
#define BATCH 32
static const S5FsSvc *fs;
static const S5UiSvc *ui;
static const S5SchedSvc *sched;
static const S5SysSvc *sys;
static const char *const modes[]={"照片和视频","仅照片","仅视频"};
static const char *const exts[]={"JPG","RW2","MOV","MP4"};
typedef struct {uint32_t n,sum,xorv;} Check;
typedef struct {char name[9];Check check;} Folder;
static Folder dirs[MAX_DIRS];
static char names[BATCH][13];
static uint32_t hashes[BATCH];
static unsigned nd,di,bn,seen,counts[3],total,removed,stamp;
static int32_t mode;
static uint64_t bytes;
static int error,phase;
static Check cur;
static const char *status="请先扫描";
static char message[160];
enum {IDLE,SCAN,READY,ASK,VERIFY,DELETE_BATCH};
static int digit(char x){return x>='0' && x<='9';}
static int eq(const char *p,const char *s){
    while(*s && *s==*p){s++;p++;}
    return *s==*p;
}
static int folder(const char *n){
    return n[0]>='1' && n[0]<='9' && digit(n[1]) && digit(n[2]) && (eq(n+3,"_PANA") || eq(n+3,"XN001"));
}
static int media(const char *n,const char *dir){
    if(dir[3]=='X'){
        if((n[0]!='P'&&n[0]!='_')||n[1]!='A'||n[2]!='N'||n[3]!='A')return -1;
    }else if(n[0]!='P'||n[1]!=dir[0]||n[2]!=dir[1]||n[3]!=dir[2])return -1;
    for(int j=4;j<8;j++)if(!digit(n[j]))return -1;
    if(n[8]!='.')return -1;
    for(int i=0;i<4;i++)if(eq(n+9,exts[i]))return i;
    return -1;
}
static char *append(char *p,const char *s){while(*s)*p++=*s++;*p=0;return p;}
static char *num(char *p,unsigned x){
    char a[10];int i=0;
    do{a[i++]=(char)('0'+x%10);x/=10;}while(x);
    while(i)*p++=a[--i];
    *p=0;return p;
}
static int allowed(void){
#ifdef CLEAN_TEST
    extern int recording;
    if(recording)return 0;
#else
    if(*(volatile uint8_t*)0x0B3939D8u)return 0;
#endif
    return ui->is_open() && fs->file_exists("A:\\S5_DK.BIN") &&
           fs->file_exists("A:\\MODS\\LUMICLN.S5P") && !fs->dir_exists("B:\\") &&
           !fs->dir_exists("B:\\DCIM") && !fs->file_exists("B:\\S5_DK.BIN");
}
static void finish(const char *s){phase=IDLE;status=s;ui->invalidate();}
static int directory(const S5DirEntry *e,void *ctx){
    (void)ctx;
    if((e->attr & ~32u)!=16u || !folder(e->name))return 1;
    if(phase==SCAN){
        if(nd==MAX_DIRS){error=1;return 0;}
        append(dirs[nd++].name,e->name);
    }else if(seen>=nd || !eq(dirs[seen++].name,e->name)){error=1;return 0;}
    return 1;
}
// Order-independent change detection. Never call file services from a dir callback.
static int collect(const S5DirEntry *e,void *ctx){
    (void)ctx;
    if((e->attr & ~32u) || !e->size)return 1;
    int k=media(e->name,dirs[di].name);
    if(k<0 || (mode==1 && k>=2) || (mode==2 && k<2))return 1;
    uint32_t h=2166136261u;
    for(int i=0;i<12;i++)h=(h^(uint8_t)e->name[i])*16777619u;
    h=(h^(uint32_t)e->size)*16777619u;
    h=(h^(uint32_t)(e->size>>32))*16777619u;
    h=(h^(e->year*512u+e->month*32u+e->day))*16777619u;
    h=(h^(e->hour*3600u+e->minute*60u+e->second))*16777619u;
    cur.n++;cur.sum+=h;cur.xorv^=h;
    if(phase==SCAN){counts[k>1?2:k]++;total++;bytes+=e->size;}
    if(phase==DELETE_BATCH && bn<BATCH){hashes[bn]=h;append(names[bn++],e->name);}
    return 1;
}
static void work(void *ctx);
static void queue(void){
    if(sched->post_deferred(8,S5_SCHED_PRIO_LOW,work,0)<0)finish("忙，请重扫");
}
static void work(void *ctx){
    (void)ctx;
    if(phase!=SCAN && phase!=VERIFY && phase!=DELETE_BATCH)return;
    if(!allowed()){finish("检查单卡及录像");return;}
    if(di==MAX_DIRS+1){
        seen=0;
        if(fs->dir_list(ROOT,directory,0)<0 || error || (phase==VERIFY && seen!=nd)){
            finish("目录异常，已停");return;
        }
        di=0;queue();return;
    }
    if(di>=nd){
        if(phase==SCAN){
            if(!total){finish("无匹配文件");return;}
            stamp=sys->tick_ms();phase=READY;status="已扫描 A 卡";ui->invalidate();return;
        }
        if(phase==VERIFY){di=0;phase=DELETE_BATCH;status="清理中，勿拔卡";queue();return;}
        finish(removed==total?"完成，请重启":"已停止");return;
    }
    char path[40];
    char *end=append(append(path,ROOT "\\"),dirs[di].name);
    cur.n=cur.sum=cur.xorv=bn=0;
    if(fs->dir_list(path,collect,0)<0){finish("读取失败，已停");return;}
    Check *saved=&dirs[di].check;
    if(phase==SCAN){saved->n=cur.n;saved->sum=cur.sum;saved->xorv=cur.xorv;}
    else if(saved->n!=cur.n || saved->sum!=cur.sum || saved->xorv!=cur.xorv){
        finish("清单已变，已停");return;
    }
    if(phase==DELETE_BATCH){
        *end++='\\';
        for(unsigned j=0;j<bn;j++){
            append(end,names[j]);
            if(!allowed() || media(names[j],dirs[di].name)<0 || fs->validate_83(path)!=0 ||
               fs->unlink(path)!=0){finish("已停，核对数量");return;}
            saved->n--;saved->sum-=hashes[j];saved->xorv^=hashes[j];removed++;
        }
        ui->invalidate();
    }
    if(phase!=DELETE_BATCH || !bn)di++;
    queue();
}
static void scan(void *ctx){
    (void)ctx;
    if(phase!=IDLE && phase!=READY)return;
    bytes=0;nd=removed=total=counts[0]=counts[1]=counts[2]=error=0;
    phase=SCAN;di=MAX_DIRS+1;status="扫描中";queue();
}
static void result(void *ctx,int32_t btn){
    (void)ctx;
    if(phase!=ASK)return;
    if(btn!=1){finish("已取消");return;}
    if(sys->tick_ms()-stamp>60000u || !allowed()){finish("请重新扫描");return;}
    phase=VERIFY;di=MAX_DIRS+1;status="复核中";queue();
}
static void confirm(void *ctx){
    (void)ctx;
    if(phase!=READY){if(phase==IDLE)finish("请先扫描");return;}
    if(sys->tick_ms()-stamp>60000u || !allowed()){finish("请重新扫描");return;}
    char *p=append(message,"A 卡 DCIM · ");
    p=append(p,modes[mode]);p=append(p,"\n永久删除 ");p=num(p,total);
    append(p," 个文件\n含已评分文件，确认已备份？");
    static const S5UiDialogSpec dlg={.title="智能清卡",.message=message,
        .btn_left="取消",.btn_right="永久删除",.default_btn=0,.on_result=result};
    phase=ASK;
    if(ui->show_dialog(&dlg)<0)finish("确认失败");
}
static int32_t get(void *ctx){(void)ctx;return mode;}
static void set(void *ctx,int32_t v){
    (void)ctx;
    if((phase==IDLE || phase==READY) && v>=0 && v<=2 && v!=mode){
        mode=v;bytes=0;total=removed=counts[0]=counts[1]=counts[2]=0;finish("请重新扫描");
    }
}
static void fmt(void *ctx,char *b,uint32_t max){
    char t[64];char *p=t;
    if(ctx==&mode)append(p,status);
    else if(ctx==&bytes)append(num(p,(unsigned)(bytes>>20))," MiB");
    else if(ctx==&removed)num(append(num(p,removed),"/"),total);
    else for(unsigned i=0;i<3;i++){if(i)*p++='/';p=num(p,counts[i]);}
    if(!max)return;
    unsigned i=0;while(t[i] && i+1<max){b[i]=t[i];i++;}b[i]=0;
}
static int start(const S5PluginCtx *c){
    if(!c || !c->query_service || c->abi_major!=S5_PLUGIN_ABI_MAJOR)return -1;
    fs=c->query_service(S5_SVC_FS,2);ui=c->query_service(S5_SVC_UI,1);
    sched=c->query_service(S5_SVC_SCHED,1);sys=c->query_service(S5_SVC_SYS,1);
    if(!fs || !ui || !sched || !sys || fs->struct_size<sizeof(*fs) || !fs->unlink ||
       !fs->dir_exists || !fs->file_exists || !fs->validate_83 || !fs->dir_list ||
       !ui->show_dialog || !ui->is_open || !sys->tick_ms || !sched->post_deferred)return -1;
    static const S5UiItemSpec items[]={
        {.plugin_fourcc=ID,.item_id=1,.kind=S5_UI_ENUM,.label="清理范围",.get_val=get,.set_val=set,.enum_labels=modes,.enum_count=3},
        {.plugin_fourcc=ID,.item_id=2,.kind=S5_UI_ACTION,.label="扫描 A 卡 DCIM",.on_action=scan},
        {.plugin_fourcc=ID,.item_id=3,.kind=S5_UI_INFO,.label="JPG / RAW / 视频",.format_val=fmt},
        {.plugin_fourcc=ID,.item_id=7,.kind=S5_UI_INFO,.label="预计释放",.format_val=fmt,.ctx=&bytes},
        {.plugin_fourcc=ID,.item_id=4,.kind=S5_UI_INFO,.label="状态 0.2",.format_val=fmt,.ctx=&mode},
        {.plugin_fourcc=ID,.item_id=5,.kind=S5_UI_INFO,.label="已删 / 计划",.format_val=fmt,.ctx=&removed},
        {.plugin_fourcc=ID,.item_id=6,.kind=S5_UI_ACTION,.label="确认清理（含评分）",.on_action=confirm}
    };
    S5UiHandle t=ui->add_l1_tab("智能清卡",ID);
    if(t<0)return -1;
    for(unsigned j=0;j<7;j++)if(ui->register_item(t,items+j)<0)return -1;
    return 0;
}
static const S5PluginDesc desc={.magic=S5_PLUGIN_DESC_MAGIC,.abi_major=S5_PLUGIN_ABI_MAJOR,.name="lumicln",.on_register=start};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void){return &desc;}
