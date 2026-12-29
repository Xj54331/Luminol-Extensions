/* 平铺菜单 0.4 — DC-S5 2.90 / Luminol S5P3. Keep filename, ID and old slot IDs. */
#include "s5_plugin_abi.h"
#include "tiles.h"
#define ID 0x4b43514cu
#define BRIDGE 0x3342514cu
#define N(a) (sizeof(a)/sizeof((a)[0]))
#define BANKS 6u
#define CELLS 6u
#define SYS 0x53595335u
#define PHOTO 0x3731544cu
#define VIDEO 0x54554c56u
#define TITLE "平铺菜单"
typedef struct { char label[60],value[72]; unsigned id; int32_t raw,lo,hi; } LQRow;
typedef struct {
    int (*jump)(uint32_t);
    unsigned (*rows)(unsigned,unsigned,int,LQRow*,unsigned);
    int (*save)(void);
    int (*unify)(void);
    TileScan scan;
    TileVisit tile;
} Bridge;
typedef struct {uint32_t code,id;} Ref;
enum { NONE, MORE, FRAME, MY, ALL, AUX_COUNT };
static const char *const aux[]={"未设置","更多设置","构图辅助","我的菜单","全部菜单"};
static const Ref legacy[]={
    {PHOTO,TILE_GROUP},{VIDEO,TILE_GROUP},{0x4d52464c,TILE_GROUP},{0x4c4c4f52,TILE_GROUP},
    {0x45414c54,TILE_GROUP},{0,FRAME},{0x534e534c,TILE_GROUP},{0x44554843,TILE_GROUP},
    {0,MORE},{ID,TILE_GROUP},{0x54535242,TILE_GROUP},{0x58465353,TILE_GROUP},
    {0x434e5953,TILE_GROUP},{0,ALL}
};
static int32_t old_slots[6]={1,0,2,3,5,8};
static const char *const triggers[]={"长按删除","前 Fn2","Q 键","关闭"};
static const char *const frames[]={"关闭","9:16","2.39:1","双画幅","1:1"};
static const char *const picks[]={"统一入口","独立设置"};
static const char *const pages[]={"1","2","3","4","5","6"};
static const S5UiSvc *ui;
static const S5KeySvc *keys;
static const S5SysSvc *sys;
static const S5SchedSvc *sched;
static const S5KvSvc *kv;
static const Bridge *v;
static const void *(*query)(uint32_t,uint32_t);
static int32_t trigger,frame,independent,banks;
static S5KvHandle store=S5_KV_INVALID_HANDLE;
static Ref slots[BANKS*CELLS];
static int32_t bank;
static unsigned unified,dirty,cursor,side;
static volatile unsigned opened,busy,changed;
enum { GRID, BROWSE, PICK, MEMBERS, PIN, EDIT };
enum { MOVE=1, SELECT, BACK, ASSIGN, WHOLE, CHANGE, CANCEL, FROM_MENU, TURN };
static unsigned view, pos, count, first, group, previous, group_pos, saved_view;
static unsigned refs[S5_UI_MAX_ITEMS+8];
static TileRow lines[4],edit,info;
static Ref target;
static int delta,original,old_bank;
static unsigned undo_pending;
static char captions[6][80],details[6][80],title[80];
static const char *const labels[]={"左上","右上","左中","右中","左下","右下"};
static unsigned index_now(void){return (unsigned)bank*CELLS+cursor;}
static void copy(char *dst,const char *p,unsigned size){
    if(!size)return;
    unsigned i=0;
    while(i+1<size&&p[i]){dst[i]=p[i];i++;}
    while(i&&((unsigned char)p[i]&192)==128)i--;
    dst[i]=0;
}
static void add(char *dst,const char *p,unsigned size){
    unsigned i=0;while(i<size&&dst[i])i++;
    if(i<size)copy(dst+i,p,size-i);
}
static int live(void){
    return !*(volatile const uint8_t*)0x0b3939d8u && !ui->is_open() && keys->is_live_shooting_view();
}
static void refresh(void){ui->invalidate();if(ui->fw_commit_ui)ui->fw_commit_ui();}
static void notify(const char *s){if(ui->toast)ui->toast(s,1500);}
static void leave(void){opened=0;view=GRID;refresh();}
static void group_name(unsigned code,char *buf,unsigned cap){
    if(code==PHOTO)copy(buf,"照片 LUT",cap);
    else if(code==VIDEO)copy(buf,"视频 LUT",cap);
    else if(code==ID)copy(buf,TITLE,cap);
    else if(code==0x534e534cu)copy(buf,"参数重绘",cap);
    else{
        TileRow meta;
        copy(buf,(v && v->tile(code,TILE_GROUP,0,&meta))?meta.label:"未加载",cap);
    }
}
static void describe(const Ref *r,char *buf,unsigned cap,int detail){
    if(!r->code){
        copy(buf,r->id<AUX_COUNT?aux[r->id]:"未加载",cap);
        return;
    }
    if(r->id==TILE_GROUP){group_name(r->code,buf,cap);return;}
    TileRow meta;
    if(!v||!v->tile(r->code,r->id,0,&meta)){copy(buf,"未加载",cap);return;}
    buf[0]=0;
    if(detail){
        group_name(r->code,buf,cap);
        add(buf," / ",cap);
    }
    add(buf,meta.label,cap);
}
static void grid(void){
    view=GRID;
    for(unsigned i=0;i<CELLS;i++){
        const Ref *r=&slots[(unsigned)bank*CELLS+i];
        describe(r,captions[i],80,0);
        details[i][0]=0;
        if(r->code&&r->id!=TILE_GROUP){
            group_name(r->code,details[i],80);add(details[i]," / ",80);
        }
        add(details[i],captions[i],80);
    }
}
static void legacy_layout(void){
    for(unsigned i=0;i<N(slots);i++){
        slots[i].code=0;slots[i].id=NONE;
        if(i<CELLS){const Ref *r=&legacy[old_slots[i]];slots[i].code=r->code;slots[i].id=r->id;}
    }
}
static void ready(const S5PluginCtx *ctx){
    (void)ctx;
    v=query(BRIDGE,3);
    store=kv->open_self();
    uint32_t n=0;
    if(store>=0 && kv->get_blob(store,"tiles1",slots,sizeof slots,&n)==S5_KV_OK && n==sizeof slots)return;
    legacy_layout();
}
static void bind_tile(unsigned code,unsigned id){
    if(code&&!v->tile(code,id,0,&info)){notify("此项未加载");return;}
    Ref *r=&slots[index_now()];
    uint32_t c=r->code,t=r->id;
    r->code=code;r->id=id;
    if(store<0||kv->set_blob(store,"tiles1",slots,sizeof slots)!=S5_KV_OK){
        r->code=c;r->id=t;notify("保存失败");return;
    }
    ui->mark_cfg_dirty();
    dirty=1;grid();
}
/* Lists are virtualized. A click resolves four rows at most, not hundreds of
 * formatters on each draw. Binding never executes actions or getters. */
static void window(void){
    first=pos/4u*4u;
    for(unsigned i=0;i<4&&first+i<count;i++){
        unsigned j=first+i,k=refs[j];
        TileRow *r=&lines[i];
        r->flags=r->kind=0;
        r->label[0]=r->section[0]=r->value[0]=0;
        if(view==PICK||view==BROWSE){
            if(k<AUX_COUNT)copy(r->label,k?aux[k]:"清空此格",80);
            else group_name(k,r->label,80);
            copy(r->value,">",80);
        }else if(k==TILE_GROUP){
            copy(r->label,view==PIN?"绑定整个分组":"完整设置",80);
            copy(r->value,">",80);
        }else if(!v->tile(group,k,view==PIN?0:1,r)){
            copy(r->label,"此项未加载",80);
        }else if(view==PIN){
            copy(r->value,"+",80);
        }else if(!(r->flags&TILE_VISIBLE)){
            copy(r->value,"当前不可用",80);
        }else if(!(r->flags&TILE_EDIT)){
            copy(r->value,r->kind==S5_UI_INFO?"查看 >":"进入 >",80);
        }
    }
}
static void groups(unsigned mode,unsigned index){
    view=mode;
    count=v->scan(0,refs,S5_UI_MAX_ITEMS);
    /* The built-ins remain bindable without masquerading as plugins. */
    if(mode==PICK)refs[count++]=MORE;
    refs[count++]=FRAME;refs[count++]=MY;refs[count++]=ALL;
    if(mode==PICK)refs[count++]=NONE;
    pos=index<count?index:0;
    if(mode==PICK){
        copy(title,"自定义  ",80);add(title,pages[bank],80);add(title," / ",80);add(title,labels[cursor],80);
    }else copy(title,aux[MORE],80);
    window();
}
static void members(unsigned mode,unsigned code,unsigned index){
    group=code;
    view=mode;
    unsigned start=mode==PIN;
    count=v->scan(code,refs+start,S5_UI_MAX_ITEMS);
    if(!count){notify("该插件未加载");grid();return;}
    refs[start?0:count]=TILE_GROUP;
    count++;pos=index<count?index:0;
    group_name(code,title,80);
    window();
}
static void focus(unsigned code,unsigned id){
    leave();
    if(!v->tile(code,id,4,&info)&&!ui->is_open())notify("此项当前不可用");
}
static void activate(unsigned code,unsigned id){
    if(!code){
        if(id==MORE){groups(BROWSE,0);return;}
        if(id==NONE){groups(PICK,0);return;}
        if(id==FRAME){
            frame=(frame+1)%N(frames);dirty=1;ui->mark_cfg_dirty();
            leave();notify(frames[frame]);return;
        }
        leave();
        if(id==MY||id==ALL)v->jump(id==MY?1:3);
        return;
    }
    if(id==TILE_GROUP){
        previous=view;
        group_pos=pos;
        members(MEMBERS,code,0);
        return;
    }
    if(!v->tile(code,id,1,&edit)){notify("该项目未加载");return;}
    if(!(edit.flags&TILE_VISIBLE)){notify("请先启用对应模式");return;}
    if(!(edit.flags&TILE_EDIT)){focus(code,id);return;}
    original=edit.raw;old_bank=bank;
    target.code=code;target.id=id;
    saved_view=view;view=EDIT;
    group_name(code,title,80);
}
static void end_edit(void){
    if(saved_view==MEMBERS)members(MEMBERS,group,pos);else grid();
}
static void confirm_edit(void){
    if(edit.raw!=original && !independent &&
       ((target.code==PHOTO&&(target.id&65535u)==12u)||
        (target.code==VIDEO&&(target.id&65535u)==10u))){
        independent=1;ui->mark_cfg_dirty();dirty=1;
    }
}
static void undo_edit(void){
    if(!undo_pending||!live()||!v)return;
    undo_pending=0;
    edit.raw=original;
    if(!v->tile(target.code,target.id,3,&edit)||edit.raw!=original)
        notify("请在原菜单核对");
    if(target.code==ID&&(target.id&65535u)==4u && old_bank<=banks)bank=old_bank;
    dirty=1;
}
static void select_row(void){
    if(view==GRID){
        Ref *r=&slots[index_now()];
        activate(r->code,r->id);
    }else if(view==EDIT){confirm_edit();end_edit();}
    else if(view==PICK){
        unsigned k=refs[pos];
        if(k<AUX_COUNT)bind_tile(0,k);
        else {group_pos=pos;members(PIN,k,0);}
    }else if(view==PIN)bind_tile(group,refs[pos]);
    else if(view==BROWSE){
        unsigned k=refs[pos];if(k<AUX_COUNT)activate(0,k);else activate(k,TILE_GROUP);
    }else if(view==MEMBERS){
        if(refs[pos]==TILE_GROUP)focus(group,TILE_GROUP);else activate(group,refs[pos]);
    }
}
static void launch(void *unused){
    (void)unused;
    unsigned op=busy;
    if(!op)return;
    if(op==FROM_MENU){
        if(!ui->is_open()||*(volatile const uint8_t*)0x0b3939d8u){busy=0;return;}
        ui->close(1);
        opened=1;
    }
    if(!opened||!live()){
        if(op==CANCEL)undo_edit();
        busy=0;if(opened)leave();return;
    }
    if(op==FROM_MENU||op==ASSIGN)groups(PICK,0);
    else if(op==MOVE){
        int i=(int)pos+delta;
        pos=i<0?count-1:(unsigned)i>=count?0:(unsigned)i;
        if(first!=pos/4u*4u)window();
    }else if(op==TURN){
        bank=(bank+1)%(banks+1);grid();
    }else if(op==SELECT)select_row();
    else if(op==WHOLE)focus(group,TILE_GROUP);
    else if(op==BACK){
        if(view==PIN)groups(PICK,group_pos);
        else if(view==MEMBERS&&previous==BROWSE)groups(BROWSE,group_pos);
        else grid();
    }else if(op==CANCEL){
        undo_edit();end_edit();
    }else if(op==CHANGE){
        int ok=v->tile(target.code,target.id,delta*2,&edit);
        if(ok)dirty=1;
        if(!ok||!(edit.flags&TILE_EDIT)){notify("请在原菜单核对");end_edit();}
    }
    changed=sys->tick_ms();
    busy=0;
    if(opened)refresh();
}
static void post(unsigned op,int step){
    if(busy)return;
    delta=step;busy=op;
    if(op==CANCEL)undo_pending=1;
    if(sched->post_deferred(op==FROM_MENU?35u:1u,S5_SCHED_PRIO_LOW,launch,0)<0){
        if(op==CANCEL)undo_pending=0;
        busy=0;notify("系统忙，请重试");
    }
}
static int key(void *ctx,const S5KeyEvent *e){
    (void)ctx;
    if(!e)return S5_KEY_PASS;
    unsigned k=e->ui_key,id=e->key_id;
    int press=(e->ev_flags&S5_KEY_EV_PRESS)!=0;
    int hold=(e->ev_flags&S5_KEY_EV_LONG_PRESS)&&id==S5_KEY_ID_DELETE;
    int hot=(!trigger&&(hold||k==S5_UI_KEY_DELETE_LONG))||
            (trigger==1&&id==S5_KEY_ID_FN2)||(trigger==2&&k==S5_UI_KEY_Q_MENU);
    if(k==S5_UI_KEY_SHUTTER_HALF||k==S5_UI_KEY_SHUTTER_FULL||
       k==S5_UI_KEY_MOVIE||k==S5_UI_KEY_AF_ON||k==S5_UI_KEY_PLAY||
       k==S5_UI_KEY_AF_MODE||id==S5_KEY_ID_AF_MODE||id==S5_KEY_ID_MOVIE||
       id==S5_KEY_ID_AF_ON||(e->b0_trig&0x20f20u)){
        if(opened){
            if(view==EDIT&&!undo_pending)confirm_edit();
            leave();
        }
        return S5_KEY_PASS;
    }
    if(!opened){
        if(busy||undo_pending||trigger==3||!hot||(!press&&!hold)||!live())return S5_KEY_PASS;
        if(!v){notify("请更新配套菜单核心");return S5_KEY_PASS;}
        grid();opened=1;changed=sys->tick_ms();refresh();return S5_KEY_CONSUME_ALL;
    }
    if(!live()){leave();return S5_KEY_PASS;}
    if(hot&&!press)return S5_KEY_CONSUME_ALL;
    if(hold||k==S5_UI_KEY_DELETE_LONG)return S5_KEY_CONSUME_ALL;
    changed=sys->tick_ms();
    if(busy)return S5_KEY_CONSUME_ALL;
    int left=k==S5_UI_KEY_LEFT,right=k==S5_UI_KEY_RIGHT;
    int up=k==S5_UI_KEY_UP,down=k==S5_UI_KEY_DOWN;
    int minus=left||k==S5_UI_KEY_DIAL_L||id==S5_KEY_ID_CTRL_DIAL_L;
    int plus=right||k==S5_UI_KEY_DIAL_R||id==S5_KEY_ID_CTRL_DIAL_R;
    int back=k==S5_UI_KEY_Q_MENU||k==S5_UI_KEY_DELETE||id==S5_KEY_ID_BACK_ALT;
    int enter=k==S5_UI_KEY_CENTER||k==S5_UI_KEY_SET;
    if(k==S5_UI_KEY_DISP){if(press){side^=1;refresh();}return S5_KEY_CONSUME_ALL;}
    if(k==S5_UI_KEY_WB||id==S5_KEY_ID_WB){
        if(press&&view==GRID)post(ASSIGN,0);
        else if(press&&view==MEMBERS)post(WHOLE,0);
        return S5_KEY_CONSUME_ALL;
    }
    if(view==GRID&&(k==S5_UI_KEY_ISO||id==S5_KEY_ID_ISO)){
        if(press&&banks)post(TURN,0);
        return S5_KEY_CONSUME_ALL;
    }
    if((enter||back)&&!press)return S5_KEY_CONSUME_ALL;
    if(enter)post(SELECT,0);
    else if(back){
        if(view==GRID)leave();
        else if(view==EDIT)post(edit.raw!=original||bank!=old_bank?CANCEL:SELECT,0);
        else post(BACK,0);
    }else if(view==EDIT){
        if(minus||plus)post(CHANGE,minus?-1:1);
    }else if(view==GRID){
        if(left||right)cursor^=1;
        else if(up||down)cursor=(cursor+(up?4:2))%6;
        else if(minus||plus)cursor=(cursor+(minus?5:1))%6;
        else if(hot){leave();return S5_KEY_CONSUME_ALL;}
        else{leave();return S5_KEY_PASS;}
        refresh();
    }else if(minus||plus||up||down){
        int n=(left||right)?4:1;
        post(MOVE,(minus||up)?-n:n);
    }else{leave();return S5_KEY_PASS;}
    return S5_KEY_CONSUME_ALL;
}
static void tick(void *ctx,uint32_t now){
    (void)ctx;
    if(!v)v=query(BRIDGE,3);
    if(!unified&&!independent&&trigger!=3&&!opened&&!busy&&v&&live()){
        unified=1;if(v->unify())dirty=1;
    }
    if(opened&&!busy&&(!live()||(int32_t)(now-changed)>=30000)){
        if(view==EDIT&&(edit.raw!=original||bank!=old_bank))undo_pending=1;
        leave();
    }
    if(!opened&&!busy&&undo_pending)undo_edit();
    if(!opened&&!busy&&!undo_pending&&dirty&&v&&!*(volatile const uint8_t*)0x0b3939d8u&&!ui->is_open()){
        dirty=0;
        if(v->save()<0)notify("保存失败，请在全局设置保存");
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
static void label(int x,int y,int width,unsigned color,const char *s,int right){
    char b[72];unsigned i=0;
    copy(b,s,sizeof b);while(b[i])i++;
    b[i]=0;
    int len=ui->gfx_measure_text(1,b);
    while(i&&len>width){
        do{i--;}while(i&&((unsigned char)b[i]&192)==128);
        b[i]=0;len=ui->gfx_measure_text(1,b);
    }
    ui->gfx_draw_text(x+(right?width-len:0),y,1,color,b);
}

static void digits(char *dst,unsigned v0,unsigned len){
    char tmp[12];unsigned i=11;tmp[i]=0;
    do{tmp[--i]=(char)('0'+v0%10);v0/=10;}while(v0&&i);
    add(dst,tmp+i,len);
}
static void draw(void *ctx,int32_t w,int32_t h){
    (void)ctx;
    if((!opened&&!frame)||w<420||h<270||!live())return;
    if(w>960)w=960;
    if(h>640)h=640;
    if(!opened){
        if(frame==1||frame==3)marker(w,h,9,16,0xffffffff);
        if(frame==2||frame==3)marker(w,h,239,100,0xffcb35ff);
        if(frame==4)marker(w,h,1,1,0xffffffff);
        return;
    }
    if(busy)return;
    int width=w*46/100;
    if(width>400)width=400;
    if(width<326)width=326;
    int x=side?w-width-10:10,y=h/10,rh=h>=420?38:31;
    int height=view==EDIT?132:view==GRID?3*(rh+7)+97:4*rh+98;
    if(y+height>h-5)y=h-height-5;
    unsigned amber=0xffce30ffu;
    ui->gfx_fill_rrect(x,y,width,height,7,0x101319f4u);
    box(x+10,y+11,4,17,amber);
    label(x+22,y+5,width-112,S5_UI_COL_WHITE,view==GRID?TITLE:title,0);
    if(view==EDIT){
        label(x+12,y+35,width-24,S5_UI_COL_WHITE,edit.label,0);
        label(x+12,y+63,width-24,amber,edit.value,0);
        box(x+12,y+93,width-24,4,0x50565fffu);
        if(edit.hi>edit.lo&&edit.raw>edit.lo&&edit.raw<=edit.hi)
            box(x+12,y+93,(width-24)*(edit.raw-edit.lo)/(edit.hi-edit.lo),4,amber);
        label(x+12,y+101,width-24,S5_UI_COL_MUTED,"左右调节   SET 确认   Q 撤销",0);
        return;
    }
    char counter[16]={0};
    digits(counter,view==GRID?(unsigned)bank+1:pos+1,16);add(counter," / ",16);
    digits(counter,view==GRID?(unsigned)banks+1:count,16);
    label(x+width-100,y+5,87,amber,counter,1);
    const char *hint="";
    const char *detail="";
    if(view==GRID){
        int cw=(width-10)/2,ch=rh+7;
        for(unsigned i=0;i<6;i++){
            int X=x+5+(int)(i%2)*cw,Y=y+36+(int)(i/2)*ch;
            unsigned sel=cursor==i;
            Ref *r=&slots[(unsigned)bank*CELLS+i];
            const char *s=!r->code&&r->id==FRAME&&frame?frames[frame]:captions[i];
            unsigned fg=sel?S5_UI_COL_DARK:S5_UI_COL_WHITE;
            ui->gfx_fill_rrect(X+1,Y+1,cw-2,ch-2,3,sel?amber:0x343a43ffu);
            int tw=ui->gfx_measure_text(1,s);
            int offset=tw<cw-10?(cw-tw)/2:5;
            if(tw+30<cw){
                unsigned g=99;
                if(!r->code)g=r->id==FRAME?5:r->id==MORE?8:99;
                else if(r->id==TILE_GROUP)g=r->code==PHOTO?0:r->code==VIDEO?1:r->code==0x4d52464cu?2:r->code==0x4c4c4f52u?3:99;
                if(g!=99){offset+=11;glyph(X+offset-22,Y+(ch-16)/2,g,fg);}
            }
            if(tw<cw-10)ui->gfx_draw_text(X+offset,Y+(ch-26)/2,1,fg,s);
            else label(X+5,Y+(ch-26)/2,cw-10,fg,s,0);
        }
        detail=details[cursor];
        hint=banks?"SET 进入  WB 自定义  ISO 翻页  Q 退":"SET 进入    WB 自定义    Q 关闭";
    }else{
        for(unsigned i=0;i<4&&first+i<count;i++){
            TileRow *r=&lines[i];
            unsigned on=first+i==pos;
            int Y=y+36+(int)i*rh;
            unsigned c=on?S5_UI_COL_DARK:S5_UI_COL_WHITE;
            box(x+6,Y,width-12,rh-2,on?amber:0x272b32ffu);
            int left=view==MEMBERS&&refs[first+i]!=TILE_GROUP?width*58/100:width-42;
            label(x+12,Y+(rh-26)/2,left-12,c,r->label,0);
            label(x+left+4,Y+(rh-26)/2,width-left-18,c,r->value,1);
        }
        TileRow *r=&lines[pos-first];
        detail=r->section[0]?r->section:r->label;
        hint=view==PIN?"SET 绑定   左右翻页   Q 返回":view==MEMBERS?"SET 进入   WB 完整设置   Q 返回":"SET 选择   左右翻页   Q 返回";
    }
    label(x+12,y+height-59,width-24,amber,detail,0);
    label(x+12,y+height-31,width-24,S5_UI_COL_MUTED,hint,0);
}
static int32_t get(void *p){return *(int32_t*)p;}
static void set(void *p,int32_t n){
    unsigned limit=p==&independent?2:p==&trigger?N(triggers):p==&frame?N(frames):p==&banks?BANKS:p==&bank?(unsigned)banks+1u:N(legacy);
    if((unsigned)n>=limit)return;
    *(int32_t*)p=n;
    if(p==&independent)unified=0;
    if(p==&banks&&bank>n)bank=0;
    /* Once registered the six legacy setters are invoked together by global
       reset. Normal slot changes use bind_tile(), not the legacy setters. */
    if(p==&old_slots[5]&&store>=0&&ui->is_open()){
        legacy_layout();
        if(kv->set_blob(store,"tiles1",slots,sizeof slots)!=S5_KV_OK)notify("布局未保存");
    }
}
static void format_slot(void *p,char *buf,uint32_t size){
    unsigned i=(unsigned)((int32_t*)p-old_slots);
    if(i>=CELLS||!buf||!size)return;
    describe(&slots[(unsigned)bank*CELLS+i],buf,size,1);
}
static void assign_slot(void *p){
    if(!v||busy||opened||!ui->is_open()||*(volatile const uint8_t*)0x0b3939d8u)return;
    unsigned i=(unsigned)((int32_t*)p-old_slots);
    if(i>=CELLS)return;
    cursor=i;post(FROM_MENU,0);
}
#define OPT(i,t,p,l) {.plugin_fourcc=ID,.item_id=i,.kind=S5_UI_ENUM,.flags=S5_UI_FLAG_PERSIST,.label=t,.ctx=p,.enum_labels=l,.enum_count=N(l),.get_val=get,.set_val=set}
#define SLOT(i,t) {.plugin_fourcc=ID,.item_id=i+30,.kind=S5_UI_ACTION,.flags=S5_UI_FLAG_PERSIST,.label=t,.ctx=old_slots+i,.get_val=get,.set_val=set,.on_action=assign_slot,.format_val=format_slot}
static void cycle_page(void *p){(void)p;bank=(bank+1)%(banks+1);}
static void fmt_page(void *p,char *b,uint32_t size){
    (void)p;copy(b,pages[bank],size);add(b," / ",size);add(b,pages[banks],size);
}
static int start(const S5PluginCtx *c){
    if(!c||c->abi_major!=S5_PLUGIN_ABI_MAJOR||!c->query_service)return -1;
    query=c->query_service;ui=query(S5_SVC_UI,1);keys=query(S5_SVC_KEY,1);
    sys=query(S5_SVC_SYS,1);sched=query(S5_SVC_SCHED,1);
    kv=query(S5_SVC_KV,1);
    if(!kv||!kv->open_self||!kv->get_blob||!kv->set_blob||!ui||!ui->close||!keys||!sys||!sched||!ui->register_hud||!ui->set_hud_visible||!ui->gfx_fill_rrect||
       !ui->gfx_draw_text||!ui->gfx_measure_text||!ui->mark_cfg_dirty||!ui->is_open||!ui->open||
       !ui->invalidate||!keys->register_hook||!keys->set_active||!keys->is_live_shooting_view||
       !sys->tick_ms||!sched->add_timer||!sched->post_deferred||!ui->register_item||!ui->add_l1_tab)return -2;
    static const S5UiItemSpec items[]={
        OPT(1,"呼出键 0.4",&trigger,triggers),OPT(2,"屏幕参考框",&frame,frames),
        OPT(3,"LUT 快捷键",&independent,picks),
        OPT(4,"平铺页数",&banks,pages),
        {.plugin_fourcc=ID,.item_id=5,.kind=S5_UI_ACTION,.label="编辑第几页",.ctx=&bank,
         .on_action=cycle_page,.format_val=fmt_page},
        SLOT(0,"01 左上"),SLOT(1,"02 右上"),SLOT(2,"03 左中"),
        SLOT(3,"04 右中"),SLOT(4,"05 左下"),SLOT(5,"06 右下")};
    S5UiHandle tab=ui->add_l1_tab(TITLE,ID);
    if(tab<0)return -3;
    for(unsigned i=0;i<N(items);i++)if(ui->register_item(tab,items+i)<0)return -4;
    static const S5UiHudSpec hud={.plugin_fourcc=ID,.name=TITLE,.on_render=draw};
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
static const S5PluginDesc desc={.magic=S5_PLUGIN_DESC_MAGIC,.abi_major=S5_PLUGIN_ABI_MAJOR,.name="lquick",.on_register=start,.on_config_ready=ready};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void){return &desc;}
