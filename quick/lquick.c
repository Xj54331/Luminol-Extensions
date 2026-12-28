// LumiQuick 0.3 - DC-S5 2.90 / Luminol S5P3
#include "s5_plugin_abi.h"
#define ID 0x4b43514cu
#define BRIDGE 0x3342514cu
#define N(a) (sizeof(a)/sizeof((a)[0]))
typedef struct {char label[60],value[72];unsigned id;int32_t raw,lo,hi;} LQRow;
typedef struct { int (*jump)(uint32_t); unsigned (*rows)(unsigned,unsigned,int,LQRow*,unsigned); int (*save)(void); int (*unify)(void); } Bridge;
static const void *(*query)(uint32_t,uint32_t);
static const S5UiSvc *ui;
static const S5KeySvc *keys;
static const S5SysSvc *sys;
static const S5SchedSvc *sched;
static const char *const names[]={"照片 LUT","视频 LUT","直出水印","胶片盲拍","延时曝光","构图框","参数重绘","录制 HUD","我的菜单","快捷设置","连拍","提示音","双卡同步","全部菜单"};
static const uint32_t codes[]={0x3731544c,0x54554c56,0x4d52464c,0x4c4c4f52,0x45414c54,0,2,0x44554843,1,ID,0x54535242,0x58465353,0x434e5953,3};
_Static_assert(N(codes)==N(names),"targets");
static int32_t slots[6]={1,0,2,3,5,8};
static const char *const triggers[]={"长按删除","前 Fn2","Q 键","关闭"};
static const char *const frames[]={"关闭","9:16","2.39:1","双画幅","1:1"};
static int32_t trigger,frame;
static volatile unsigned opened,cursor,changed,busy;
#ifdef MOCK
static unsigned rec;
#else
#define rec (*(volatile const uint8_t*)0x0b3939d8u)
#endif
static int live(void){return !rec && !ui->is_open() && keys->is_live_shooting_view();}
static void refresh(void){ui->invalidate();if(ui->fw_commit_ui)ui->fw_commit_ui();}
static void notify(const char *s){if(ui->toast)ui->toast(s,1500);}
static LQRow cache[17];
static unsigned page,row,num,field,full,dirty,side;
static int delta,editing,original,unified;
static int32_t independent;
static const char *const picks[]={"统一入口","独立设置"};
static const unsigned more[]={4,6,7,9,10,11,12,8,13};
static unsigned extra,subrow;

static void leave(void){opened=0;page=editing=extra=0;refresh();}
static int cachedWidths[9],cachedSlots[9],cachedCell;
static void label(int x,int y,int width,unsigned color,const char *s,int right){
    char b[72];unsigned i=0;
    while(s[i]&&i<sizeof(b)-1){b[i]=s[i];i++;}
    b[i]=0;
    int len=ui->gfx_measure_text(1,b);
    while(i&&len>width){
        do{i--;}while(i&&((unsigned char)b[i]&192)==128);
        b[i]=0;len=ui->gfx_measure_text(1,b);
    }
    ui->gfx_draw_text(x+(right?width-len:0),y,1,color,b);
}

static void launch(void *ignored){
    (void)ignored;
    unsigned k=busy;busy=0;
    if(!k||k>N(codes)||!live()||!opened)return;
    const Bridge *v=query(BRIDGE,2);
    if(v && k<=N(codes) && !full){
        if(delta==2)cache[0].raw=original;
        unsigned t=v->rows(codes[k-1],field,delta,cache,16);
        if(t){
            cache[t].id=0;
            const char *tail="完整设置";
            for(unsigned z=0;z<sizeof("完整设置");z++)cache[t].label[z]=tail[z];
            cache[t].value[0]='>';cache[t].value[1]=0;
            if(delta==2){
                if(row>=t||cache[row].id!=field||cache[row].raw!=original)notify("未能恢复，请核对");
                editing=0;
            }
            if(row>=t||cache[row].id!=field)editing=0;
            page=k;num=t+1;if(row>=t)row=t-1;
            if(delta)dirty=1;
            refresh();return;
        }
    }
    leave();
    if(codes[k-1]==3){ui->open(0);return;}
    const Bridge *b=query(BRIDGE,1);
    if(!b || !b->jump || !b->jump(codes[k-1]))notify(b?"该页面未加载":"请安装配套菜单核心");
}
static void choose(unsigned k){
    if(k==8&&!extra){extra=1;subrow=0;refresh();return;}
    if(k>=N(names))return;
    if(!codes[k]){
        dirty=1;frame=(frame+1)%N(frames);ui->mark_cfg_dirty();
        leave();notify(frames[frame]);return;
    }
    field=0;delta=0;row=0;full=0;busy=k+1;
    if(sched->post_deferred(35,S5_SCHED_PRIO_LOW,launch,0)<0){busy=0;notify("系统忙，请重试");}
}
static int key(void *ctx,const S5KeyEvent *e){
    (void)ctx;
    if(!e)return S5_KEY_PASS;
    if(trigger==3||!live()){if(opened)leave();return S5_KEY_PASS;}
    unsigned k=e->ui_key,id=e->key_id,press=e->ev_flags&S5_KEY_EV_PRESS;
    unsigned hold=(e->ev_flags&S5_KEY_EV_LONG_PRESS)&&id==S5_KEY_ID_DELETE;
    unsigned hot=(!trigger&&(hold||k==S5_UI_KEY_DELETE_LONG))||
        (trigger==1&&id==S5_KEY_ID_FN2)||(trigger==2&&k==S5_UI_KEY_Q_MENU);
    if(!opened){
        if(busy)return S5_KEY_PASS;
        if(!hot||(!press&&!hold))return S5_KEY_PASS;
        opened=1;changed=sys->tick_ms();refresh();return S5_KEY_CONSUME_ALL;
    }
    if(k==S5_UI_KEY_SHUTTER_HALF||k==S5_UI_KEY_SHUTTER_FULL||k==S5_UI_KEY_MOVIE||
       k==S5_UI_KEY_AF_ON||k==S5_UI_KEY_PLAY||(e->b0_trig&0xf20u)){
        leave();return S5_KEY_PASS;
    }
    if(hold||k==S5_UI_KEY_DELETE_LONG)return S5_KEY_CONSUME_ALL;
    changed=sys->tick_ms();
    if(busy)return S5_KEY_CONSUME_ALL;
    if(k==S5_UI_KEY_DISP){if(press){side^=1;refresh();}return S5_KEY_CONSUME_ALL;}
    int minus=k==S5_UI_KEY_LEFT||k==S5_UI_KEY_DIAL_L||id==S5_KEY_ID_CTRL_DIAL_L;
    int plus=k==S5_UI_KEY_RIGHT||k==S5_UI_KEY_DIAL_R||id==S5_KEY_ID_CTRL_DIAL_R;
    int back=k==S5_UI_KEY_Q_MENU||k==S5_UI_KEY_DELETE||id==S5_KEY_ID_BACK_ALT;
    int enter=k==S5_UI_KEY_CENTER||k==S5_UI_KEY_SET;
    if((enter||back)&&!press)return S5_KEY_CONSUME_ALL;
    if(page){
        full=0;delta=0;
        if(editing){
            if(enter||(back&&cache[row].raw==original)){editing=0;refresh();return S5_KEY_CONSUME_ALL;}
            if(back)delta=2;
            else if(minus||plus)delta=minus?-1:1;
            else return S5_KEY_CONSUME_ALL;
        }else if(back){page=0;refresh();return S5_KEY_CONSUME_ALL;}
        else if(enter){
            if(row+1<num){original=cache[row].raw;editing=1;refresh();return S5_KEY_CONSUME_ALL;}
            full=1;
        }else if(minus||plus||k==S5_UI_KEY_UP||k==S5_UI_KEY_DOWN){
            row=(row+(minus||k==S5_UI_KEY_UP?num-1:1))%num;refresh();return S5_KEY_CONSUME_ALL;
        }else{leave();return S5_KEY_PASS;}
        field=cache[row].id;busy=page;
        if(sched->post_deferred(8,S5_SCHED_PRIO_LOW,launch,0)<0){busy=0;notify("系统忙");}
        return S5_KEY_CONSUME_ALL;
    }
    if(extra){
        if(back)extra=0;
        else if(enter){choose(more[subrow]);return S5_KEY_CONSUME_ALL;}
        else if(plus||k==S5_UI_KEY_DOWN)subrow=(subrow+1)%N(more);
        else if(minus||k==S5_UI_KEY_UP)subrow=(subrow+N(more)-1)%N(more);
        else{leave();return S5_KEY_PASS;}
        refresh();return S5_KEY_CONSUME_ALL;
    }
    if(k==S5_UI_KEY_LEFT||k==S5_UI_KEY_RIGHT)cursor^=1;
    else if(k==S5_UI_KEY_UP)cursor=(cursor+4)%6;
    else if(k==S5_UI_KEY_DOWN)cursor=(cursor+2)%6;
    else if(minus)cursor=(cursor+5)%6;
    else if(plus)cursor=(cursor+1)%6;
    else if(k==S5_UI_KEY_CENTER||k==S5_UI_KEY_SET){if(press)choose(slots[cursor]);return S5_KEY_CONSUME_ALL;}
    else if(hot||k==S5_UI_KEY_DELETE||k==S5_UI_KEY_Q_MENU||id==S5_KEY_ID_BACK_ALT){leave();return S5_KEY_CONSUME_ALL;}
    else{leave();return S5_KEY_PASS;}
    refresh();return S5_KEY_CONSUME_ALL;
}
static void tick(void *ctx,uint32_t now){
    (void)ctx;
    if(!unified&&!independent&&trigger!=3&&!opened&&!busy&&live()){
        const Bridge *b=query(BRIDGE,2);
        if(b){unified=1;if(b->unify())dirty=1;}
    }
    if(opened&&(!live()||now-changed>=15000u))leave();
    if(!opened&&!busy&&dirty&&!rec&&!ui->is_open()){
        const Bridge *v=query(BRIDGE,2);dirty=0;
        if(v&&v->save()<0)notify("保存失败");
    }
}
static void box(int x,int y,int w,int h,unsigned c){ui->gfx_fill_rrect(x,y,w,h,0,c);}
static void marker(int w,int h,int a,int b,unsigned c){
    int W=w-8,H=h-8;
    if(W*b>H*a)W=H*a/b;else H=W*b/a;
    int x=(w-W)/2,y=(h-H)/2;
    box(x,y,W,2,c);box(x,y+H-2,W,2,c);box(x,y,2,H,c);box(x+W-2,y,2,H,c);
}
static void glyph(int x,int y,unsigned t,unsigned c){
    if(t==8){for(int i=0;i<3;i++)box(x+i*6,y+6,3,3,c);return;}
    if(t==2){box(x+1,y+12,14,2,c);box(x+4,y+8,4,3,c);box(x+7,y+5,4,3,c);box(x+10,y+2,4,3,c);return;}
    if(t==1){box(x,y+3,10,10,c);box(x+11,y+5,2,6,c);box(x+13,y+3,2,10,c);return;}
    box(x,y+1,16,2,c);box(x,y+13,16,2,c);box(x,y+2,2,12,c);box(x+14,y+2,2,12,c);
    if(t==5){box(x+7,y+2,2,12,c);box(x,y+7,16,2,c);}
    else if(t==0){box(x+4,y+5,3,3,c);box(x+8,y+9,4,2,c);}
    else if(t==3){box(x+4,y+4,2,8,c);box(x+10,y+4,2,8,c);}
}
static void draw(void *ctx,int32_t w,int32_t h){
    (void)ctx;
    if((!opened&&!frame)||w<420||h<270||!live())return;
    if(!opened){
        if(frame==1||frame==3)marker(w,h,9,16,0xffffffff);
        if(frame==2||frame==3)marker(w,h,239,100,0xffcb35ff);
        if(frame==4)marker(w,h,1,1,0xffffffff);
        return;
    }
    static const char *const shortname[]={"照片 LUT","视频 LUT","直出水印","胶片盲拍","延时曝光","构图辅助","参数重绘","录制HUD","更多设置","快捷设置","连拍","提示音","双卡同步","全部菜单"};
    int width=w*40/100;if(width>342)width=342;
    if(width<216)width=216;
    int x=side?w-width-10:10,y=h/10;
    int rh=h>=420?36:29;
    unsigned pos=page?row:subrow,count=page?num:extra?N(more):0;
    unsigned first=pos<4?0:pos-3;
    int visible=count>4?4:(int)count;
    int height=count?visible*rh+72:3*(rh+7)+68;
    if(editing&&page){
        LQRow *r=&cache[row];
        ui->gfx_fill_rrect(x,y,width,82,6,0x101319f4u);
        label(x+10,y+5,width-20,0xffce30ff,r->label,0);
        label(x+10,y+33,width-20,S5_UI_COL_WHITE,r->value,0);
        box(x+10,y+67,width-20,4,0x50565fff);
        if(r->hi>r->lo&&r->raw>r->lo&&r->raw<=r->hi)
            box(x+10,y+67,(width-20)*(r->raw-r->lo)/(r->hi-r->lo),4,0xffce30ff);
        return;
    }
    ui->gfx_fill_rrect(x,y,width,height,7,0x101319f4u);
    box(x+9,y+10,4,18,0xffce30ff);
    label(x+20,y+5,width-25,S5_UI_COL_WHITE,page?names[page-1]:extra?"更多设置":"LumiQuick",0);
    label(x+9,y+height-30,width-14,S5_UI_COL_MUTED,count?"SET 进入   Q 返回":"SET 进入   Q 关闭",0);
    if(count){
        for(int i=0;i<visible;i++){
            unsigned j=first+i,on=j==pos;
            int Y=y+36+i*rh,c=on?S5_UI_COL_DARK:S5_UI_COL_WHITE;
            box(x+5,Y,width-10,rh-2,on?0xffce30ff:0x272b32ff);
            int left=page?width*45/100:width-36;
            label(x+10,Y+(rh-26)/2,left-10,c,page?cache[j].label:names[more[j]],0);
            label(x+left+5,Y+(rh-26)/2,width-left-17,c,page?cache[j].value:">",1);
        }
        if(count>4)box(x+width-5,y+36+(int)pos*(4*rh-10)/(int)(count-1),3,10,0xffce30ff);
        return;
    }
    int cw=(width-10)/2,ch=rh+7;
    if(cachedCell!=cw){cachedCell=cw;for(int i=0;i<6;i++)cachedWidths[i]=0;}
    for(unsigned i=0;i<6;i++){
        int X=x+5+(int)(i%2)*cw,Y=y+37+(int)(i/2)*ch;
        unsigned sel=cursor==i,t=slots[i];
        const char *s=t==5&&frame?frames[frame]:shortname[t];
        ui->gfx_fill_rrect(X+1,Y+1,cw-2,ch-2,3,sel?0xffce30ff:0x343a43ff);
        int tag=t==5?100+frame:(int)t;
        if(!cachedWidths[i]||cachedSlots[i]!=tag){
            cachedSlots[i]=tag;cachedWidths[i]=ui->gfx_measure_text(1,s);
        }
        int widthText=cachedWidths[i];
        int offset=widthText<cw?(cw-widthText)/2:0;
        if(widthText+28<cw && (t<=3||t==5||t==8)){
            offset+=11;
            glyph(X+offset-22,Y+(ch-16)/2,t,sel?S5_UI_COL_DARK:S5_UI_COL_WHITE);
        }
        if(widthText<cw)ui->gfx_draw_text(X+offset,Y+(ch-26)/2,1,sel?S5_UI_COL_DARK:S5_UI_COL_WHITE,s);
        else label(X+offset,Y+(ch-26)/2,cw,sel?S5_UI_COL_DARK:S5_UI_COL_WHITE,s,0);
    }

}
static int32_t get(void *p){return *(int32_t*)p;}
static void set(void *p,int32_t v){
    unsigned n=p==&independent?2:p==&trigger?N(triggers):p==&frame?N(frames):N(names);
    if((unsigned)v<n){*(int32_t*)p=v;if(p==&independent)unified=0;}
}
#define OPT(i,t,p,l) {.plugin_fourcc=ID,.item_id=i,.kind=S5_UI_ENUM,.flags=S5_UI_FLAG_PERSIST,.label=t,.ctx=p,.enum_labels=l,.enum_count=N(l),.get_val=get,.set_val=set}
#define SLOT(i,t) OPT(i+30,t,slots+i,names)
static int start(const S5PluginCtx *c){
    if(!c||c->abi_major!=S5_PLUGIN_ABI_MAJOR||!c->query_service)return -1;
    query=c->query_service;ui=query(S5_SVC_UI,1);keys=query(S5_SVC_KEY,1);
    sys=query(S5_SVC_SYS,1);sched=query(S5_SVC_SCHED,1);
    if(!ui||!keys||!sys||!sched||!ui->register_hud||!ui->set_hud_visible||!ui->gfx_fill_rrect||
       !ui->gfx_draw_text||!ui->gfx_measure_text||!ui->mark_cfg_dirty||!ui->is_open||!ui->open||
       !ui->invalidate||!keys->register_hook||!keys->set_active||!keys->is_live_shooting_view||
       !sys->tick_ms||!sched->add_timer||!sched->post_deferred||!ui->register_item||!ui->add_l1_tab)return -2;
    static const S5UiItemSpec items[]={
        OPT(1,"呼出键 0.3",&trigger,triggers),OPT(2,"屏幕参考框",&frame,frames),
        OPT(3,"LUT 快捷键",&independent,picks),
        SLOT(0,"01 左上"),SLOT(1,"02 右上"),SLOT(2,"03 左中"),
        SLOT(3,"04 右中"),SLOT(4,"05 左下"),SLOT(5,"06 右下")};
    S5UiHandle tab=ui->add_l1_tab("LumiQuick",ID);
    if(tab<0)return -3;
    for(unsigned i=0;i<N(items);i++)if(ui->register_item(tab,items+i)<0)return -4;
    static const S5UiHudSpec hud={.plugin_fourcc=ID,.name="LumiQuick",.on_render=draw};
    S5UiHandle h=ui->register_hud(&hud);
    if(h<0||ui->set_hud_visible(h,1)<0||sched->add_timer(200,tick,0)<0)return -5;
    static const S5KeyHookSpec spec[]={
        {.plugin_fourcc=ID,.key_id=S5_KEY_ID_DELETE,.scope_mask=S5_KEY_SCOPE_LIVEVIEW,.ev_mask=S5_KEY_EV_LONG_PRESS,.long_press_ms=650,.priority=30,.on_key=key},
        {.plugin_fourcc=ID,.key_id=S5_KEY_ID_ANY,.scope_mask=S5_KEY_SCOPE_LIVEVIEW,.ev_mask=S5_KEY_EV_PRESS|S5_KEY_EV_REPEAT,.priority=30,.on_key=key}};
    for(unsigned i=0;i<N(spec);i++){
        S5KeyHandle k=keys->register_hook(spec+i);if(k<0||keys->set_active(k,1)<0)return -6;
    }
    return 0;
}
static const S5PluginDesc desc={.magic=S5_PLUGIN_DESC_MAGIC,.abi_major=S5_PLUGIN_ABI_MAJOR,.name="lquick",.on_register=start};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void){return &desc;}
