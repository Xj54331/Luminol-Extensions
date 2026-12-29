#include "tiles.h"
static int32_t val;
static int32_t read_redraw(void *c){(void)c;return val;}
static void set_redraw(void *c,int32_t v){(void)c;val=v;}
static void my_test(void) {
    vsd_reset();memset(&g_plugin_ledger,0,sizeof(g_plugin_ledger));
    s5_heap_init();s5_key_init();s5_service_init();
    const char *codes[]={"HDGM","LT17","LLAB","FLSH","MNBG","SHTO","VPAT","CHUD","SSFX","SDFX","NSSH","LFRM","LSNS","CULL","LMVG"};
    for(int boot=0;boot<3;boot++){
        s5_kv_init(0u);s5_ui_init();val=0;
        unsigned old[30];int pages[14],sound=-1;
        for(int i=0;i<15;i++){
            memcpy(&old[i*2],codes[i],4);old[i*2+1]=(i!=0 && i!=3 && i<13);
            if(i==14)break;
            pages[i]=s5_ui_add_l1_tab(codes[i],old[i*2]);assert(pages[i]>0);
            if(i==8){
                sound=s5_ui_add_l2_tab(pages[i],"SFX1");
                assert(s5_ui_add_l2_tab(pages[i],"SFX2")>0);
            }
            if(i==12){
                S5UiItemSpec a={.plugin_fourcc=0x534e534c,.item_id=0x141,.kind=S5_UI_TOGGLE,.flags=S5_UI_FLAG_PERSIST,.label="参数重绘",.get_val=read_redraw,.set_val=set_redraw};
                assert(s5_ui_register_item(pages[i],&a)>=0);
            }else for(int j=0;j<10;j++){
                S5UiItemSpec a={.plugin_fourcc=old[i*2],.item_id=j+1,.kind=S5_UI_INFO,.label="Value"};
                assert(s5_ui_register_item(i==8?sound:pages[i],&a)>=0);
            }
        }
        if(!boot)assert(s5_kv_set_blob(s5_kv_open_internal(S5_KV_SYS_MOD_NAME,1),"mymenu1",old,sizeof(old))==S5_KV_OK);
        s5_ui_finalize_boot();
        assert(val==(boot==1));
        typedef struct {char label[60],value[72];unsigned id;int32_t raw,lo,hi;} LQRow;
        typedef struct {
            int (*jump)(uint32_t);
            unsigned (*rows)(unsigned,unsigned,int,LQRow*,unsigned);
            int (*save)(void);
            int (*unify)(void);
            TileScan scan;
            TileVisit tile;
        } Bridge;
        const Bridge *q=s5_service_query(0x3342514cu,1);
        assert(q && q==s5_service_query(0x3342514cu,3));
        {
            unsigned refs[32];
            TileRow item={0};
            unsigned total=q->scan(0,refs,32);
            assert(total>0 && total<=32);
            for(unsigned i=0;i<total;i++){
                assert(q->tile(refs[i],TILE_GROUP,0,&item) && item.label[0]);
                for(unsigned j=0;j<i;j++)assert(refs[i]!=refs[j]);
            }
            assert(!q->scan(0,refs,0) && !q->scan(0xfefedede,refs,32));
            assert(!q->tile(0xfefedede,TILE_GROUP,0,&item));
            assert(q->scan(old[24],refs,32)==1);
            assert(q->tile(old[24],refs[0],0,&item) && val==(boot==1));
            assert(q->tile(old[24],refs[0],1,&item) && (item.flags&TILE_EDIT));
            assert(q->tile(old[24],refs[0],2,&item) && val!=(boot==1));
            item.raw=(boot==1);
            assert(q->tile(old[24],refs[0],3,&item) && val==(boot==1));
            assert(q->scan(old[16],refs,32)==10);
            assert(q->tile(old[16],refs[9],1,&item) && !(item.flags&TILE_EDIT));
            assert(!q->tile(old[16],refs[9],2,&item));
            assert(q->tile(old[16],refs[9],4,&item) && s5_ui_get_current_page()==sound);
            uint32_t cursor=0,scroll=0;
            s5_ui_get_nav_view(&cursor,&scroll,NULL,NULL);
            assert(cursor==9 && scroll<=cursor && cursor-scroll<S5_UI_ROWS_PER_PAGE);
            assert(!q->tile(old[16],refs[0],4,&item));
            s5_ui_close(0);
            puts("PASS tile groups, binding, toggle, undo, read-only guard and nested focus");
        }
        LQRow rows[4];
        assert(q && q->rows(2,0,0,rows,4)==1 && rows[0].id==0x141);
        assert(q->rows(2,0x141,1,rows,4)==1 && val!=(boot==1));
        rows[0].raw=(boot==1);assert(q->rows(2,0x141,2,rows,4)==1 && val==(boot==1));
        assert(!q->rows(0x434e5953,1,1,rows,4));
        assert(q && !q->jump(0xfefedede));
        assert(q->jump(old[2]) && s5_ui_get_current_page()==pages[1]);
        assert(!q->jump(1));s5_ui_close(0);
        assert(q->jump(old[16]) && s5_ui_collect_visible_items(s5_ui_get_current_page(),0,64)==2);
        s5_ui_close(0);
        assert(q->jump(old[20]) && s5_ui_get_current_page()==pages[10]);s5_ui_close(0);
        assert(q->jump(2));s5_ui_close(0);
        assert(q->jump(1));s5_ui_close(0);
        puts("PASS Quick bridge primary, nested, secondary, settings, home and missing");
        s5_ui_open(0);
        S5UiRailView v;s5_ui_get_rail_view(&v);
        assert(v.l1_count==(boot?8:7));
        int home=v.l1_ids[v.l1_count-2],global=v.l1_ids[v.l1_count-1];
        assert(!strcmp(s5_ui_get_page_title(home),"我的菜单"));
        assert(!strcmp(s5_ui_get_page_title(global),"全局设置"));
        int ids[64];unsigned count=s5_ui_collect_visible_items(home,ids,64);
        assert(count==(boot?7:8));
        if(!boot){
            const int want[]={0,5,7,8,9,10,13};
            for(int i=0;i<7;i++) {
                const S5UiItemSpec *link=s5_ui_get_item_spec(ids[i+1]);
                assert(!strcmp(link->label,codes[want[i]]));
                s5_ui_open(home);
                for(int j=0;j<=i;j++)s5_ui_handle_key(S5_UI_KEY_DOWN);
                s5_ui_handle_key(S5_UI_KEY_SET);
                if(i==3){
                    assert(s5_ui_collect_visible_items(s5_ui_get_current_page(),0,64)==2);
                    s5_ui_handle_key(S5_UI_KEY_SET);
                    assert(s5_ui_get_current_page()==sound);
                    s5_ui_handle_key(S5_UI_KEY_LEFT);
                }else assert(s5_ui_get_current_page()==pages[want[i]]);
                s5_ui_handle_key(S5_UI_KEY_LEFT);assert(s5_ui_get_current_page()==home);
            }
            s5_ui_open(home);s5_ui_handle_key(S5_UI_KEY_SET);
            int edit=s5_ui_get_current_page();
            assert(s5_ui_collect_visible_items(edit,0,64)==13);
            for(int j=0;j<2;j++){
                s5_ui_handle_key(S5_UI_KEY_SET);
                s5_ui_get_rail_view(&v);
                assert(v.l1_sel==v.l1_count-2 && s5_ui_get_current_page()==edit);
            }
            s5_ui_handle_key(S5_UI_KEY_DIAL_R);
            s5_ui_handle_key(S5_UI_KEY_LEFT);assert(s5_ui_get_current_page()==home);
        }else assert(v.l1_ids[0]==pages[1] && v.l1_ids[1]==pages[0]);
        s5_ui_open(global);s5_ui_get_rail_view(&v);
        assert(v.l2_count>=2);int cfg=v.l2_ids[1];
        assert(!strcmp(s5_ui_get_page_title(cfg),"配置管理"));
        assert(s5_ui_collect_visible_items(cfg,ids,64)>=4);
        assert(!strcmp(s5_ui_get_item_spec(ids[0])->label,"参数重绘"));
        s5_ui_open(cfg);
        if(boot<2) s5_ui_handle_key(S5_UI_KEY_SET);
        assert(val==(boot==0));
        s5_ui_close(1);
    }
    puts("PASS MyMenu v2: migration, 7 links, SFX nested, pin, hide, reorder, toggle on/off across 3 boots");
}
static void mm_scale(void){}
