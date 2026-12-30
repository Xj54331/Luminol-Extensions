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
#include "index.inc"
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
/* 0..3 must retain their original meanings in Quick03's persistent config. */
static const char *const levels[]={"25%","50%","75%","100%","0%"};
static int32_t second=1, amount2=0, reverse=0;
static const char *const orders[]={"A > B","B > A"};
static const S5TrEntry video_text[]={
    TRANSLATION("vdual.a",S5_LANG_ZH,"普通 A 风格"), TRANSLATION("vdual.a",S5_LANG_EN,"Standard A"),
    TRANSLATION("vdual.aa",S5_LANG_ZH,"普通 A 强度"), TRANSLATION("vdual.aa",S5_LANG_EN,"Standard A mix"),
    TRANSLATION("vdual.b",S5_LANG_ZH,"叠加 B 风格"), TRANSLATION("vdual.b",S5_LANG_EN,"Overlay B"),
    TRANSLATION("vdual.bb",S5_LANG_ZH,"叠加 B 强度"), TRANSLATION("vdual.bb",S5_LANG_EN,"Overlay B mix"),
    TRANSLATION("vdual.order",S5_LANG_ZH,"普通模式顺序"), TRANSLATION("vdual.order",S5_LANG_EN,"Standard order"),
    TRANSLATION("vdual.keys",S5_LANG_ZH,"WB 换层   左右 强度   SET 确认"), TRANSLATION("vdual.keys",S5_LANG_EN,"WB Layer   L/R Mix   SET Save"),
    TRANSLATION("vdual.star",S5_LANG_ZH,"已收藏   WB 换层   SET 确认"), TRANSLATION("vdual.star",S5_LANG_EN,"Saved   WB Layer   SET Save")
};
typedef struct {unsigned readers;uint32_t words[729];} Buffer;
static Buffer buffers[2][2];
static unsigned current[2];
static int monitor(void){
    return AT(uint32_t,0x08bdc310u)!=0 || AT(uint32_t,0x08bdc314u)!=0;
}
/* Values are YCbCr in quarter steps. Trilinear at 3 x 7 fractional bits.
 * The 8 non-negative weights sum to 2^21, so each sum is <=255*2^21.
 * Only called on settings changes. Never sample a second LUT per frame. */
static void overlay(unsigned t[3],unsigned look,unsigned mix){
    unsigned base=0,w[3][2],sum[3]={0,0,0};
    for(unsigned j=0;j<3;j++){
        unsigned x=t[j]>>7;
        if(x>7)x=7;
        base=base*9+x;
        w[j][1]=t[j]-128*x;
        w[j][0]=128-w[j][1];
    }
    for(unsigned n=0;n<8;n++){
        unsigned a=n>>2,b=(n>>1)&1,c=n&1;
        unsigned wt=w[0][a]*w[1][b]*w[2][c];
        if(!wt)continue;
        const uint8_t *v=colors[look][index9[base+a*81+b*9+c]];
        for(unsigned j=0;j<3;j++)sum[j]+=wt*v[j];
    }
    for(unsigned j=0;j<3;j++){
        unsigned q=(sum[j]+(1u<<18))>>19;
        t[j]=(t[j]*(4-mix)+q*mix+2)>>2;
    }
}
static unsigned normal_mix(unsigned value){return value==4?0:value+1;}
typedef struct {unsigned slot;} Pending;
static int stage(unsigned log,unsigned choice,unsigned level,unsigned look,unsigned mix,unsigned rev,Pending *p){
    if(log>1 || choice>=(log?24u:20u) || level>4 || look>=20 || mix>4 || rev>1)return 0;
    unsigned slot=1u-__atomic_load_n(&current[log],__ATOMIC_SEQ_CST);
    Buffer *dst=&buffers[log][slot];
    if(__atomic_load_n(&dst->readers,__ATOMIC_SEQ_CST))return 0;
    unsigned k=log?level:normal_mix(level);
    if(!log && rev && mix && k){
        unsigned a=choice,ak=k;choice=look;k=mix;look=a;mix=ak;
    }
    if(!log && !k){choice=look;k=mix;mix=0;}
    p->slot=slot;
    if(!k && !log)return 1;
    for(unsigned i=0;i<729;i++){
        unsigned word=0,t[3];
        for(unsigned j=0;j<3;j++){
            t[j]=log ? logs[0][i][j]*(4-k)+logs[choice+1][i][j]*k :
                points[i][j]*(4-k)+colors[choice][i][j]*k;
        }
        if(mix)overlay(t,look,mix);
        for(unsigned j=0;j<3;j++){
            unsigned v=j ? (t[j]+8)/16 : (t[j]*128+1048)/2096;
            word=(word<<6)|(v>63?63:v);
        }
        dst->words[i]=word;
    }
    return 1;
}
static unsigned normal_off;
static unsigned writing;
typedef struct { int32_t a,ak,l,lk,b,bk; } Settings;
static int prepare_all(int32_t *changed,int32_t value,int starting,const Settings *restore);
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
static int recording(void){return AT(uint8_t,0x0b3939d8u)!=0;}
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
    if(!islog(style) && READ(normal_off)){WRITE(state,WAIT);return;}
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
    if(!prepare_all(NULL,0,1,NULL)){fault=5;return;}
    WRITE(seen,0);WRITE(used,0);WRITE(during,0);WRITE(state,WAIT);
    WRITE(active,1);
}
static int32_t choice_get(void *ctx){return *(int32_t*)ctx;}
/* Keep the two banks unchanged on busy or invalid input. Only commit completed
 * tables. A V-Log input is restored by the first layer exactly once. */
static int prepare_all(int32_t *changed,int32_t value,int starting,const Settings *restore){
    if(__atomic_exchange_n(&writing,1u,__ATOMIC_ACQUIRE))return 0;
    int ok=1;
    if(starting || READ(active)){
        #define NEW(f) (changed==&(f)?value:(f))
        Settings cfg={NEW(preset),NEW(strength),NEW(logpreset),NEW(logstrength),NEW(second),NEW(amount2)};
        if(restore)cfg=*restore;
        Pending p[2]={{0}};
        int common=starting || restore || changed==&second || changed==&amount2;
        int normal=common || changed==&preset || changed==&strength || changed==&reverse;
        int log=common || changed==&logpreset || changed==&logstrength;
        if(normal)ok=stage(0,cfg.a,cfg.ak,cfg.b,cfg.bk,NEW(reverse),&p[0]);
        if(ok && log)ok=stage(1,cfg.l,cfg.lk,cfg.b,cfg.bk,0,&p[1]);
        if(ok && !recording()){
            if(normal){
                int off=cfg.ak==4 && !cfg.bk;
                if(!off)__atomic_store_n(&current[0],p[0].slot,__ATOMIC_SEQ_CST);
                WRITE(normal_off,off);
            }
            if(log)__atomic_store_n(&current[1],p[1].slot,__ATOMIC_SEQ_CST);
            WRITE(state,WAIT);
        }else ok=0;
        #undef NEW
    }
    if(ok && restore){
        preset=restore->a;strength=restore->ak;logpreset=restore->l;
        logstrength=restore->lk;second=restore->b;amount2=restore->bk;
    }
    if(ok && changed)*changed=value;
    WRITE(writing,0);
    return ok;
}
static void choice_set(void *ctx,int32_t v){
    int max=ctx==&trigger?3:ctx==&autostart || ctx==&reverse?2:
        ctx==&logpreset?24:ctx==&preset || ctx==&second?20:
        ctx==&strength || ctx==&logstrength || ctx==&amount2?5:0;
    if(v<0 || v>=max || v==choice_get(ctx))return;
    if(recording()){if(ui->toast)ui->toast("录像中禁止切换",1600);return;}
    if(!prepare_all(ctx,v,0,NULL) && ui->toast)ui->toast("色表忙，请重试",900);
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
    S5_UI_REG_TR(ui,video_text);
    static const S5UiItemSpec items[]={
        {.plugin_fourcc=ID,.item_id=1,.kind=S5_UI_TOGGLE,.label="视频双 LUT 0.4",.get_val=get,.set_val=set},
        {.plugin_fourcc=ID,.item_id=6,.kind=S5_UI_ENUM,.label="vdual.a",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=names,.enum_count=20,.ctx=&preset,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=7,.kind=S5_UI_ENUM,.label="vdual.aa",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=levels,.enum_count=5,.ctx=&strength,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=8,.kind=S5_UI_ENUM,.label="V-Log 风格",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=names,.enum_count=24,.ctx=&logpreset,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=9,.kind=S5_UI_ENUM,.label="V-Log 强度",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=percents,.enum_count=5,.ctx=&logstrength,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=12,.kind=S5_UI_ENUM,.label="vdual.b",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=names,.enum_count=20,.ctx=&second,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=13,.kind=S5_UI_ENUM,.label="vdual.bb",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=percents,.enum_count=5,.ctx=&amount2,.get_val=choice_get,.set_val=choice_set},
        {.plugin_fourcc=ID,.item_id=14,.kind=S5_UI_ENUM,.label="vdual.order",.flags=S5_UI_FLAG_PERSIST,
         .enum_labels=orders,.enum_count=2,.ctx=&reverse,.get_val=choice_get,.set_val=choice_set},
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
    for(unsigned i=0;i<sizeof(items)/sizeof(items[0]);i++)if(ui->register_item(tab,&items[i])<0)return -4;
    return quick_start(ctx);
}
static void stop(const S5PluginCtx *ctx,s5_deinit_reason_t reason){
    (void)ctx;(void)reason;WRITE(active,0);
}
static const S5PluginDesc desc={.magic=S5_PLUGIN_DESC_MAGIC,.abi_major=S5_PLUGIN_ABI_MAJOR,
 .name="vidlut",.on_register=start,.on_config_ready=ready,.on_deinit=stop};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void){return &desc;}
