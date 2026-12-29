typedef struct { uint32_t code,on; } MySaved;
static MySaved mm_data[S5_UI_MAX_PAGES];
static void mm_save(void) {
    for(unsigned i=0;i<mm_count;i++){
        MyEntry *e=&mm_entries[mm_order[i]];
        mm_data[i]=(MySaved){e->code,e->enabled};
    }
    S5KvHandle h=s5_kv_open_internal(S5_KV_SYS_MOD_NAME,1u);
    if(s5_kv_set_blob(h,"mymenu2",mm_data,mm_count*sizeof(MySaved))!=S5_KV_OK)
        s5_ui_toast("菜单未保存",1500);
}
static void mm_restore(void) {
    uint32_t bytes=0;
    S5KvHandle h=s5_kv_open_internal(S5_KV_SYS_MOD_NAME,1u);
    int legacy=s5_kv_get_blob(h,"mymenu2",mm_data,sizeof(mm_data),&bytes)!=S5_KV_OK;
    if((legacy && s5_kv_get_blob(h,"mymenu1",mm_data,sizeof(mm_data),&bytes)!=S5_KV_OK) ||
       bytes>sizeof(mm_data) || bytes%sizeof(MySaved)) return;
    unsigned n=0;
    for(unsigned i=0;i<bytes/sizeof(MySaved);i++){
        for(unsigned j=n;j<mm_count;j++){
            MyEntry *e=&mm_entries[mm_order[j]];
            if(e->code!=mm_data[i].code) continue;
            if(!legacy && mm_data[i].on<=2) e->enabled=mm_data[i].on;
            if(legacy && !mm_data[i].on && e->enabled!=2) e->enabled=0;
            uint8_t id=mm_order[j];
            while(j>n){mm_order[j]=mm_order[j-1];j--;}
            mm_order[n++]=id;
            break;
        }
    }
}
static void mm_fmt(void *ctx,char *buf,uint32_t size){
    MyEntry *e=ctx;
    ui_strcpy_lim(buf,e->enabled==1?"一级菜单显示":e->enabled==2?"二级菜单显示":"隐藏",size);
}
static void mm_toggle(void *ctx) {
    MyEntry *e=ctx;
    e->enabled=(e->enabled+1u)%3u;
    /* Editing changes the number of tabs before My Menu. Keep focus on it. */
    uint32_t n=ui_collect_l1_tabs(s_mgr_l1_ids,S5_UI_MAX_PAGES);
    for(unsigned j=0;j<n;j++) if(s_mgr_l1_ids[j]==mm_home){s_l1_sel=(uint8_t)j;break;}
    ui_clamp_rail_scroll(s_l1_sel,n,&s_l1_scroll);
    mm_save();
}
static void mm_move(unsigned row,int dir) {
    int prev=-1;
    unsigned n=0;
    for(int i=0;i<mm_count;i++){
        if(!mm_valid(&mm_entries[mm_order[i]])) continue;
        if(prev>=0 && n==row+(dir>0)){
            uint8_t a=mm_order[i];mm_order[i]=mm_order[prev];mm_order[prev]=a;
            s_nav[g_ui_state.nav_depth-1].cursor=(uint8_t)((int)row+dir);
            ui_clamp_nav_top(); mm_save();return;
        }
        prev=i;n++;
    }
}
static unsigned mm_default(uint32_t code) {
    switch(code) {
        case 0x4853534eu: case 0x58464453u: case 0x44554843u:
        case 0x4f544853u: case 0x58465353u: case 0x4d474448u: case 0x4c4c5543u:
            return 2;
        default:return 1;
    }
}
/* Keep plugin-owned callbacks and KV namespace. Move only the new HUD toggle. */
static void mm_place_hud(S5UiHandle cfg) {
    for(unsigned i=0;i<s_item_cap;i++){
        S5UiItemSlot *it=&s_items[i];
        if(!it->used || it->spec.plugin_fourcc!=0x534e534cu ||
           it->spec.item_id!=0x141 || it->spec.kind!=S5_UI_TOGGLE) continue;
        unsigned p=it->page_id;
        if(!p || p>=s_page_cap || s_pages[p].plugin_fourcc!=0x534e534cu) continue;
        it->page_id=(uint8_t)cfg;
        if(!ui_page_has_any_item(p)) s_pages[p].level=S5_UI_PAGE_LEVEL_SUBPAGE;
    }
}
static S5UiHandle mm_target(MyEntry *e) {
    S5UiHandle kids[S5_UI_MAX_PAGES];
    unsigned n=ui_collect_l2_tabs(e->pg,kids,S5_UI_MAX_PAGES);
    if(!n) return e->pg;
    S5UiHandle wrapper=s5_ui_create_page(e->title,S5_UI_FOURCC_SYS);
    if(wrapper<0) return -1;
    for(unsigned i=0;i<n;i++){
        S5UiItemSpec spec={.plugin_fourcc=S5_UI_FOURCC_SYS,.item_id=(uint16_t)(0xe300+kids[i]),
            .kind=S5_UI_SUBPAGE,.target_page=kids[i],.label=s_pages[kids[i]].title};
        if(s5_ui_register_item(wrapper,&spec)<0) return -1;
    }
    return wrapper;
}
/* Keep the Quick03 ABI prefix for existing cards during upgrade and rollback. */
#include "tiles.h"
typedef struct {char label[60],value[72];unsigned id;int32_t raw,lo,hi;} LQRow;
typedef struct { int (*jump)(uint32_t); unsigned (*rows)(unsigned,unsigned,int,LQRow*,unsigned); int (*save)(void); int (*unify)(void); TileScan scan; TileVisit tile; } LQBridge;
static void ui_adjust_item(S5UiHandle item,int dir,int is_set);
static int lq_jump(uint32_t code){
    if(mm_home<=0 || g_ui_state.visible || g_ui_state.dialog_open)return 0;
    if(code==3u)s5_ui_open(0);
    else if(code==1u)s5_ui_open(mm_home);
    else if(code==2u){
        for(unsigned i=0;i<s_item_cap;i++){
            S5UiItemSlot *it=&s_items[i];
            if(!it->used || it->spec.plugin_fourcc!=0x534e534cu || it->spec.item_id!=0x141u ||
               it->spec.kind!=S5_UI_TOGGLE || !it->spec.get_val || !it->spec.set_val)continue;
            s5_ui_open(it->page_id);
            #ifndef S5_HOST_TEST
    s_open_guard_until_ms=g_ui_state.now_ms+220u;
#endif
            return 1;
        }
        return 0;
    }else{
        unsigned j=0;
        for(;j<mm_count;j++){
            MyEntry *e=&mm_entries[j];
            if(e->code!=code || !mm_valid(e))continue;
            if(e->enabled==1)s5_ui_open(e->pg);
            else{
                S5UiItemSpec item;
                if(e->link<0 || !s5_ui_get_item_spec_copy(e->link,&item) ||
                   item.kind!=S5_UI_SUBPAGE || item.ctx!=e || item.target_page<=0 ||
                   (unsigned)item.target_page>=s_page_cap || !s_pages[item.target_page].used)return 0;
                s5_ui_open(mm_home);
                ui_adjust_item(e->link,1,1);
                ui_commit_now(1);
            }
            break;
        }
        if(j==mm_count)return 0;
    }
    #ifndef S5_HOST_TEST
    s_open_guard_until_ms=g_ui_state.now_ms+220u;
#endif
    return 1;
}

static unsigned lq_rows(unsigned code,unsigned id,int dir,LQRow *rows,unsigned limit){
    unsigned n=0;
    if(!rows||!limit||limit>16||g_ui_state.visible||g_ui_state.dialog_open)return 0;
    if(code==2)code=0x534e534cu;
    switch(code){
    case 0x3731544c:case 0x54554c56:case 0x4d52464c:case 0x4c4c4f52:
    case 0x45414c54:case 0x534e534c:case 0x44554843:case 0x4b43514c:
    case 0x54535242:case 0x58465353:break;
    default:return 0;
    }
    int32_t restore=dir==2?rows[0].raw:0;
    unsigned log=0;
#ifndef S5_HOST_TEST
    if(code==0x54554c56u){
        unsigned v=*(volatile const uint8_t*)0x08cc1864u;
        log=(v==10||v==11);
    }
#endif
    for(unsigned i=0;i<s_item_cap&&n<limit;i++){
        if(!s_items[i].used||s_items[i].spec.plugin_fourcc!=code)continue;
        S5UiItemSpec sp;
        if(!s5_ui_get_item_spec_copy(i,&sp)||sp.plugin_fourcc!=code||
          (sp.kind!=S5_UI_TOGGLE&&sp.kind!=S5_UI_ENUM&&sp.kind!=S5_UI_INT)||
          (sp.flags&S5_UI_FLAG_DISABLED)||!sp.get_val||!sp.set_val||!ui_item_is_visible_slot(i))continue;
        unsigned j=sp.item_id;
        const char *name=s5_ui_tr(sp.label);
        if(code==0x534e534cu&&j!=0x141)continue;
        if(code==0x54554c56u){
            if(j==1)name="视频直出";
            else if(j==(log?8u:6u))name="风格";
            else if(j==(log?9u:7u))name="强度";
            else if(j==11)name="开机启用";
            else continue;
        }
        if(code==0x3731544c && j==12)continue;
        int lo=sp.kind==S5_UI_INT?sp.int_min:0;
        int hi=sp.kind==S5_UI_INT?sp.int_max:sp.kind==S5_UI_ENUM?(int)sp.enum_count-1:1;
        if(dir&&j==id){
            if(dir==2){
                if(restore>=lo&&restore<=hi){sp.set_val(sp.ctx,restore);s5_ui_mark_cfg_dirty();}
            }else if(dir==1||dir==-1)ui_adjust_item(i,dir,0);
            dir=0;
        }
        rows[n].raw=sp.get_val(sp.ctx);rows[n].lo=lo;rows[n].hi=hi;
        rows[n].id=j;
        ui_strcpy_lim(rows[n].label,name,sizeof(rows[n].label));
        s5_ui_format_item_value(i,rows[n].value,sizeof(rows[n].value),0);
        n++;
    }
    return n;
}
static int lq_unify(void){
    int changed=0;
    for(unsigned i=0;i<s_item_cap;i++){
        S5UiItemSpec sp;
        if(!s_items[i].used||!s5_ui_get_item_spec_copy(i,&sp)||sp.kind!=S5_UI_ENUM||!sp.get_val||!sp.set_val)continue;
        int off;
        if(sp.plugin_fourcc==0x3731544c&&sp.item_id==12&&sp.enum_count==5)off=4;
        else if(sp.plugin_fourcc==0x54554c56&&sp.item_id==10&&sp.enum_count==3)off=2;
        else continue;
        if(sp.get_val(sp.ctx)!=off){sp.set_val(sp.ctx,off);changed=1;}
    }
    if(changed)s5_ui_mark_cfg_dirty();
    return changed;
}
#include "focus.h"
#include "tile_core.h"
static const LQBridge lq_bridge={lq_jump,lq_rows,s5_ui_cfg_save,lq_unify,tile_scan,tile_visit};

static void mm_init(void) {
    for(unsigned p=1;p<s_page_cap && mm_count<S5_UI_MAX_PAGES-1;p++){
        S5UiPageSlot *pg=&s_pages[p];
        if(!pg->used || pg->level!=S5_UI_PAGE_LEVEL_L1 || pg->plugin_fourcc==S5_UI_FOURCC_SYS) continue;
        MyEntry *e=&mm_entries[mm_count];
        e->pg=(S5UiHandle)p;e->code=pg->plugin_fourcc;e->enabled=mm_default(e->code);
        ui_strcpy_lim(e->title,pg->title,sizeof(e->title));
        mm_order[mm_count]=mm_count;mm_count++;
    }
    if(!mm_count) return;
    S5UiHandle edit=s5_ui_create_page("SET 切换  拨轮排序",S5_UI_FOURCC_SYS);
    if(edit<0) return;
    S5UiHandle home=s5_ui_add_l1_tab("我的菜单",S5_UI_FOURCC_SYS);
    if(home<0) return;
    S5UiItemSpec b={.plugin_fourcc=S5_UI_FOURCC_SYS,.item_id=0xe000,.kind=S5_UI_SUBPAGE,
        .label="编辑我的菜单",.target_page=edit};
    mm_button=s5_ui_register_item(home,&b);
    if(mm_button<0) return;
    for(unsigned i=0;i<mm_count;i++){
        MyEntry *e=&mm_entries[i];
        S5UiItemSpec a={.plugin_fourcc=S5_UI_FOURCC_SYS,.item_id=(uint16_t)(0xe100+i),
            .kind=S5_UI_SUBPAGE,.label=e->title,.ctx=e,.target_page=mm_target(e)};
        if(a.target_page<0) return;
        e->link=s5_ui_register_item(home,&a);
        a.item_id=(uint16_t)(0xe200+i);a.kind=S5_UI_ACTION;a.on_action=mm_toggle;a.format_val=mm_fmt;
        e->toggle=s5_ui_register_item(edit,&a);
        if(e->link<0 || e->toggle<0) return;
    }
    mm_restore();mm_edit=edit;mm_home=home;
    (void)s5_service_register(0x3342514cu,3u,&lq_bridge);
}
