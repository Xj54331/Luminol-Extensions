// S5 V2.90 only. Stage layout and guards adapted from S5 Enhanced
// b08fcd3 firmware/features/lut.c and catalog/color.py, see LICENSE-Enhanced.
#include <stddef.h>
#include "s5_plugin_abi.h"
#define ID 0x54554c56u
#define SITE 0x0651e8dau
#define STOCK 0x065251c0u
#define AT(t,x) (*(volatile const t *)(uintptr_t)(x))
#define READ(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
#define WRITE(x,v) __atomic_store_n(&(x),(v),__ATOMIC_RELEASE)
#define INC(x) __atomic_fetch_add(&(x),1u,__ATOMIC_RELAXED)
typedef struct {
    uint32_t bank[2];
    uint8_t type,zero;
    uint16_t extra;
    uint32_t table,node[729];
} Stage;
_Static_assert(offsetof(Stage,node)==16 && sizeof(Stage)==2932,"stage");
#include "bank.inc"
#include "log.inc"
_Static_assert(sizeof(names)/sizeof(names[0])==24 && sizeof(logs)/sizeof(logs[0])==25,"V-Log bank");
static int32_t logpreset=8,logstrength=3,trigger,autostart;
static const char *const keynames[]={"AF 模式","Fn1 / 删除","关闭"};
static const char *const percents[]={"0%","25%","50%","75%","100%"};
static int movie(void){return (AT(uint8_t,0x0b397588u)&4)!=0;}
static int islog(unsigned a){return a==10 || a==11;}
static int hlg(unsigned a){return a==12 || a==17 || a==23;}
static unsigned style_now(void){return AT(uint8_t,0x08cc1864u);}
static unsigned bypass;

static int32_t preset, strength=3;
static const char *const levels[]={"25%","50%","75%","100%"};
typedef struct {unsigned readers;uint32_t words[729];} Buffer;
static Buffer buffers[2][2];
static unsigned current[2];
static int monitor(void){
    return AT(uint32_t,0x08bdc310u)!=0 || AT(uint32_t,0x08bdc314u)!=0;
}
static int prepare(unsigned log,unsigned choice,unsigned level){
    unsigned slot=1u-__atomic_load_n(&current[log],__ATOMIC_SEQ_CST);
    Buffer *dst=&buffers[log][slot];
    if(__atomic_load_n(&dst->readers,__ATOMIC_SEQ_CST))return 0;
    unsigned k=log?level:level+1;
    for(unsigned i=0;i<729;i++){
        uint32_t word=0;
        for(unsigned j=0;j<3;j++){
            unsigned t=log ? logs[0][i][j]*(4-k)+logs[choice+1][i][j]*k :
                points[i][j]*(4-k)+colors[choice][i][j]*k;
            unsigned v=j ? (t+8)/16 : (t*128+1048)/2096;
            word=(word<<6)|(v>63?63:v);
        }
        dst->words[i]=word;
    }
    __atomic_store_n(&current[log],slot,__ATOMIC_SEQ_CST);
    return 1;
}
static int copy_ready(Stage *out,unsigned log){
    for(unsigned retry=0;retry<3;retry++){
        unsigned slot=__atomic_load_n(&current[log],__ATOMIC_SEQ_CST);
        Buffer *src=&buffers[log][slot];
        __atomic_fetch_add(&src->readers,1u,__ATOMIC_SEQ_CST);
        int ok=slot==__atomic_load_n(&current[log],__ATOMIC_SEQ_CST);
        if(ok)for(unsigned i=0;i<729;i++)out->node[i]=src->words[i];
        __atomic_fetch_sub(&src->readers,1u,__ATOMIC_SEQ_CST);
        if(ok)return 1;
    }
    return 0;
}
static const S5HookSvc *svc;
static const S5UiSvc *ui;
static S5HookId hook;
static void *next;
static unsigned installed,active,seen,used,during,state,fault;
enum {WAIT,APPLIED,FILTER,LOG_STYLE,PLAYBACK,INVALID};
static int recording(void){return AT(uint8_t,0x0b3939d8u)==1;}
typedef void (*Original)(const uint8_t *,Stage *);
static void view(const uint8_t *settings,Stage *out){
    ((Original)next)(settings,out);
    unsigned token=READ(active);
    if(!token || READ(bypass) || !movie())return;
    INC(seen);
    if(!out || !settings || ((uintptr_t)out&3u)){WRITE(state,INVALID);return;}
    if(AT(uint8_t,0x08aa0ca7u)==2){WRITE(state,PLAYBACK);return;}
    if(settings[0x28]!=0x16 || out->table>2){WRITE(state,FILTER);return;}
    unsigned style=settings[8];
    if(hlg(style)){
        WRITE(state,LOG_STYLE);return;
    }
    // Only publish type and table after all nodes are copied. Immutable data.
    if(!copy_ready(out,islog(style))){WRITE(state,INVALID);return;}
    __atomic_thread_fence(__ATOMIC_RELEASE);
    out->type=7;
    out->table=7;
    INC(used);
    if(recording())INC(during);
    WRITE(state,APPLIED);
}
static int32_t get(void *ctx){(void)ctx;return READ(active);}
static void set(void *ctx,int32_t v){
    (void)ctx;
    if(v<0 || v>1 || (unsigned)v==READ(active))return;
    if(recording()){if(ui->toast)ui->toast("录像中禁止切换",1600);return;}
    if(!v){WRITE(active,0);return;}
    if(monitor()){fault=4;if(ui->toast)ui->toast("请先关闭 LUT 实时预览和监看辅助",2400);return;}
    fault=0;
    if(!installed){
        const unsigned delta=STOCK-SITE-4;
        if(AT(uint16_t,SITE)!=(0xf000u|((delta>>12)&2047u)) ||
           AT(uint16_t,SITE+2)!=(0xf800u|((delta>>1)&2047u)) ||
           AT(uint16_t,STOCK)!=0xe92d || AT(uint16_t,STOCK+2)!=0x41f0){
            fault=1;return;
        }
        if(svc->hook_bl(SITE,(void*)view,&hook,&next)){fault=2;return;}
        if((uintptr_t)next!=(STOCK|1u)){
            svc->hook_remove(hook);fault=3;return;
        }
        installed=1;
    }
    if(!prepare(0,preset,strength) || !prepare(1,logpreset,logstrength)){fault=5;return;}
    WRITE(seen,0);WRITE(used,0);WRITE(during,0);WRITE(state,WAIT);
    WRITE(active,1);
}
static int32_t choice_get(void *ctx){return *(int32_t*)ctx;}
static void choice_set(void *ctx,int32_t v){
    int log=ctx==&logpreset || ctx==&logstrength;
    int32_t *sel=log?&logpreset:&preset,*level=log?&logstrength:&strength;
    int max=ctx==&trigger?3:ctx==&autostart?2:ctx==sel?(log?24:20):log?5:4;
    if(v<0 || v>=max || v==choice_get(ctx))return;
    if(recording()){if(ui->toast)ui->toast("录像中禁止切换",1600);return;}
    if(READ(active) && (ctx==sel || ctx==level)){
        if(!prepare(log,ctx==sel?v:*sel,ctx==level?v:*level))return;
        WRITE(state,WAIT);
    }
    *(int32_t*)ctx=v;
}
#include "quick.h"
static void fmt(void *ctx,char *b,uint32_t n){
    if(!n)return;
    const char *s;
    char digits[11];
    if(ctx){
        unsigned v=READ(*(unsigned*)ctx),i=10;
        digits[i]=0;
        do{digits[--i]=(char)('0'+v%10);v/=10;}while(v);
        s=digits+i;
    }else{
        static const char *const msg[]={"等待更新","已提交色表","滤镜占用","格调不支持","回放跳过","参数异常"};
        static const char *const err[]={"已关闭","入口不匹配","注册失败","入口冲突","请关监看辅助","稍后重试"};
        s=READ(active)?(monitor()?"监看可能叠色":msg[READ(state)]):err[fault];
    }
    unsigned i=0;
    while(i+1<n && s[i]){b[i]=s[i];i++;}
    b[i]=0;
}
static int start(const S5PluginCtx *ctx){
    if(!ctx || ctx->abi_major!=S5_PLUGIN_ABI_MAJOR || !ctx->query_service)return -1;
    svc=ctx->query_service(S5_SVC_HOOK,1);ui=ctx->query_service(S5_SVC_UI,1);
    if(!svc || svc->struct_size<sizeof(*svc) || !svc->hook_bl || !svc->hook_remove ||
       !ui || ui->struct_size<sizeof(*ui) || !ui->add_l1_tab || !ui->register_item)return -2;
    static const S5UiItemSpec items[]={
        {.plugin_fourcc=ID,.item_id=1,.kind=S5_UI_TOGGLE,.label="视频直出 0.3.1",.get_val=get,.set_val=set},
        {.plugin_fourcc=ID,.item_id=6,.kind=S5_UI_ENUM,.label="普通风格",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=names,.enum_count=20,.ctx=&preset,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=7,.kind=S5_UI_ENUM,.label="普通强度",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=levels,.enum_count=4,.ctx=&strength,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=8,.kind=S5_UI_ENUM,.label="V-Log 风格",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=names,.enum_count=24,.ctx=&logpreset,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=9,.kind=S5_UI_ENUM,.label="V-Log 强度",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=percents,.enum_count=5,.ctx=&logstrength,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=10,.kind=S5_UI_ENUM,.label="取景快选键",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=keynames,.enum_count=3,.ctx=&trigger,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=11,.kind=S5_UI_TOGGLE,.label="开机启用直出",.flags=S5_UI_FLAG_PERSIST,
         .ctx=&autostart,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=2,.kind=S5_UI_INFO,.label="参数状态",.format_val=fmt},
        {.plugin_fourcc=ID,.item_id=3,.kind=S5_UI_INFO,.label="入口调用",.format_val=fmt,.ctx=&seen},
        {.plugin_fourcc=ID,.item_id=4,.kind=S5_UI_INFO,.label="色表提交",.format_val=fmt,.ctx=&used},
        {.plugin_fourcc=ID,.item_id=5,.kind=S5_UI_INFO,.label="录像中提交",.format_val=fmt,.ctx=&during}
    };
    S5UiHandle tab=ui->add_l1_tab("视频 LUT",ID);
    if(tab<0)return -3;
    for(unsigned i=0;i<11;i++)if(ui->register_item(tab,&items[i])<0)return -4;
    return quick_start(ctx);
}
static void stop(const S5PluginCtx *ctx,s5_deinit_reason_t reason){
    (void)ctx;(void)reason;WRITE(active,0);
}
static const S5PluginDesc desc={.magic=S5_PLUGIN_DESC_MAGIC,.abi_major=S5_PLUGIN_ABI_MAJOR,
 .name="vidlut",.on_register=start,.on_config_ready=ready,.on_deinit=stop};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void){return &desc;}
