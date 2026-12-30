static const S5KeySvc *keys;
static const S5KvSvc *kv;
static S5KvHandle store=S5_KV_INVALID_HANDLE;
static unsigned opened, favorites;
static int prev_on,page_log,layer_b;
static Settings previous;
static unsigned prev_fav;
static int32_t *sel(void){return layer_b?&second:page_log?&logpreset:&preset;}
static int32_t *lev(void){return layer_b?&amount2:page_log?&logstrength:&strength;}
static int current_level(void){return layer_b || page_log?(int)*lev():(int)normal_mix(*lev());}
static void redraw(void){
    if(ui->invalidate)ui->invalidate();
    if(ui->fw_commit_ui)ui->fw_commit_ui();
}
static void save_choices(void){
    if(store!=S5_KV_INVALID_HANDLE){
        int ok=kv->set_i32(store,page_log?"_ui.8":"_ui.6",page_log?logpreset:preset);
        ok|=kv->set_i32(store,page_log?"_ui.9":"_ui.7",page_log?logstrength:strength);
        ok|=kv->set_i32(store,"_ui.12",second);
        ok|=kv->set_i32(store,"_ui.13",amount2);
        ok|=kv->set_i32(store,"stars",favorites);
        if(ok && ui->toast)ui->toast("快选保存失败",1400);
    }
    ui->mark_cfg_dirty();
}
static void close_picker(int cancel){
    if(cancel && !recording()){
        if(!prepare_all(NULL,0,0,&previous)){
            if(ui->toast)ui->toast("色表忙，请再按 Q 取消",1200);
            return;
        }
        layer_b=0;favorites=prev_fav;
        if(!prev_on)set(0,0);
    }else{
        if(READ(bypass) && !recording())set(0,0);
        save_choices();
    }
    WRITE(bypass,0);WRITE(opened,0);redraw();
}
static int key(void *ctx,const S5KeyEvent *e){
    (void)ctx;
    if(!e)return S5_KEY_PASS;
    unsigned k=e->ui_key,id=e->key_id;
    int press=(e->ev_flags&S5_KEY_EV_PRESS)!=0;
    int count=page_log && !layer_b?24:20;
    int trig=trigger==0?(id==S5_KEY_ID_AF_MODE || id==S5_KEY_ID_FN3):trigger==1?k==S5_UI_KEY_DELETE:0;
    /* An ANY-key consumer must never swallow REC, PLAY, AF-ON, or either shutter
     * edge when another button shares the same firmware packet. */
    if((e->b0_trig&0xf20u) || id==S5_KEY_ID_MOVIE || k==S5_UI_KEY_MOVIE ||
       k==S5_UI_KEY_PLAY || k==S5_UI_KEY_SHUTTER_HALF || k==S5_UI_KEY_SHUTTER_FULL || k==S5_UI_KEY_AF_ON){
        if(READ(opened))close_picker(0);
        return S5_KEY_PASS;
    }
    if(trigger==2 || !movie() || ui->is_open() || !keys->is_live_shooting_view() || recording()){
        if(READ(opened)){WRITE(opened,0);WRITE(bypass,0);}
        return S5_KEY_PASS;
    }
    if(!READ(opened)){
        if(!trig)return S5_KEY_PASS;
        if(!press)return S5_KEY_CONSUME;
        unsigned ps=style_now();
        if(hlg(ps) || monitor()){
            if(ui->toast)ui->toast(hlg(ps)?"HLG 暂不支持":"请关闭 LUT 实时预览和监看辅助",1800);
            return S5_KEY_CONSUME_ALL;
        }
        layer_b=0;prev_fav=favorites;
        previous=(Settings){preset,strength,logpreset,logstrength,second,amount2};
        page_log=islog(ps);prev_on=READ(active);
        if(!prev_on)set(0,1);
        if(!READ(active)){if(ui->toast)ui->toast("请检查视频 LUT 参数状态",1600);return S5_KEY_CONSUME_ALL;}
        WRITE(bypass,0);WRITE(opened,1);redraw();return S5_KEY_CONSUME_ALL;
    }
    if(trig || k==S5_UI_KEY_CENTER || k==S5_UI_KEY_SET){
        if(press)close_picker(0);
    }else if(k==S5_UI_KEY_DELETE || k==S5_UI_KEY_Q_MENU || id==S5_KEY_ID_BACK_ALT || k==S5_UI_KEY_DELETE_LONG){
        close_picker(1);
    }else if(k==S5_UI_KEY_DIAL_L || k==S5_UI_KEY_DIAL_R || id==S5_KEY_ID_CTRL_DIAL_L || id==S5_KEY_ID_CTRL_DIAL_R){
        int dec=k==S5_UI_KEY_DIAL_L || id==S5_KEY_ID_CTRL_DIAL_L;
        WRITE(bypass,0);choice_set(sel(),(*sel()+(dec?count-1:1))%count);
    }else if(k==S5_UI_KEY_WB){
        if(press){layer_b=!layer_b;WRITE(bypass,0);}
    }else if(k==S5_UI_KEY_LEFT || k==S5_UI_KEY_RIGHT){
        int value=current_level()+(k==S5_UI_KEY_LEFT?-1:1);
        WRITE(bypass,0);
        if(value>=0 && value<=4)choice_set(lev(),page_log || layer_b?value:value?value-1:4);
    }else if(k==S5_UI_KEY_DOWN){
        if(press)WRITE(bypass,!READ(bypass));
    }else if(k==S5_UI_KEY_DISP){
        if(press)favorites^=1u<<*sel();
    }else if(k==S5_UI_KEY_UP){
        if(!(favorites&((1u<<count)-1u))){if(ui->toast)ui->toast("按 DISP 收藏风格",1200);}
        else for(int i=1;i<=count;i++){
            int j=(*sel()+i)%count;
            if(favorites&(1u<<j)){WRITE(bypass,0);choice_set(sel(),j);break;}
        }
    }else{
        close_picker(0);return S5_KEY_PASS;
    }
    redraw();return S5_KEY_CONSUME_ALL;
}
static void draw(void *ctx,int32_t w,int32_t h){
    (void)ctx;
    if(!READ(opened)){
        if(w>=480 && h>=300 && READ(active) && movie() && !ui->is_open() && keys->is_live_shooting_view()){
            unsigned ps=style_now(),last=READ(state);
            unsigned log=islog(ps);
            int muted=hlg(ps) || last==FILTER || last==LOG_STYLE || last==INVALID;
            const char *flag=muted?"LUT SKIP":monitor()?"LUT + VA":!log && READ(normal_off)?"LUT OFF":
              last!=APPLIED?"LUT ...":amount2?(log?"LOG + B":strength==4?"LUT B":reverse?"B > A":"A > B"):log?"LOG > LUT":"LUT";
            ui->gfx_fill_rrect(16,h-112,442,36,6,0x101319beu);
            ui->gfx_draw_text(26,h-108,1,S5_UI_COL_AMBER,flag);
            if(!muted){
                if(amount2 && (log || strength!=4)){
                    ui->gfx_draw_text(159,h-108,1,S5_UI_COL_WHITE,percents[log?(unsigned)logstrength:normal_mix(strength)]);
                    ui->gfx_draw_text(245,h-108,1,S5_UI_COL_AMBER,"B");
                    ui->gfx_draw_text(276,h-108,1,S5_UI_COL_WHITE,percents[amount2]);
                }else if(log || !READ(normal_off)){
                    ui->gfx_draw_text(155,h-108,1,S5_UI_COL_WHITE,names[amount2?second:log?logpreset:preset]);
                    ui->gfx_draw_text(380,h-108,1,S5_UI_COL_WHITE,percents[amount2?(unsigned)amount2:log?(unsigned)logstrength:normal_mix(strength)]);
                }
            }
        }
        return;
    }
    if(!movie() || recording() || ui->is_open() || !keys->is_live_shooting_view() || islog(style_now())!=page_log){
        WRITE(opened,0);WRITE(bypass,0);return;
    }
    if(w<480 || h<300)return;
    int width=w>680?620:w-32,x=(w-width)/2,y=h-204;
    unsigned level=(unsigned)current_level();
    int raw=READ(bypass);
    ui->gfx_fill_rrect(x,y,width,130,8,0x0e1016dfu);
    ui->gfx_draw_text(x+16,y+10,1,S5_UI_COL_AMBER,layer_b?"LUT B":page_log?"V-LOG":"LUT A");
    ui->gfx_draw_text(x+116,y+10,1,S5_UI_COL_WHITE,raw?"原始画面":names[*sel()]);
    ui->gfx_draw_text(x+width-92,y+10,1,S5_UI_COL_AMBER,raw?"OFF":percents[level]);
    ui->gfx_fill_rrect(x+16,y+46,width-32,4,0,0x666971ffu);
    if(!raw && level)ui->gfx_fill_rrect(x+16,y+46,(width-32)*level/4,4,0,0xffcf25ffu);
    ui->gfx_draw_text(x+16,y+58,1,S5_UI_COL_WHITE,layer_b?(page_log?"V-LOG":"LUT A"):"LUT B");
    ui->gfx_draw_text(x+116,y+58,1,S5_UI_COL_WHITE,names[layer_b?(page_log?logpreset:preset):second]);
    ui->gfx_draw_text(x+width-92,y+58,1,S5_UI_COL_WHITE,percents[layer_b?(page_log?(unsigned)logstrength:normal_mix(strength)):(unsigned)amount2]);
    const char *hint=raw?"下 恢复    SET 关闭直出":READ(state)==FILTER?"原厂滤镜占用":
         (favorites&(1u<<*sel()))?"vdual.star":"vdual.keys";
    ui->gfx_draw_text(x+16,y+94,1,S5_UI_COL_WHITE,S5_UI_TR(ui,hint));
}
static int quick_start(const S5PluginCtx *ctx){
    keys=ctx->query_service(S5_SVC_KEY,1);
    kv=ctx->query_service(S5_SVC_KV,1);
    if(!keys || !kv || !keys->register_hook || !keys->set_active || !keys->is_live_shooting_view ||
       !ui->register_hud || !ui->set_hud_visible || !ui->gfx_fill_rrect || !ui->gfx_draw_text ||
       !ui->is_open || !ui->mark_cfg_dirty || !kv->open_self || !kv->set_i32 || !kv->get_i32)return -5;
    store=kv->open_self();
    if(store==S5_KV_INVALID_HANDLE)return -6;
    static const S5UiHudSpec hud={.plugin_fourcc=ID,.name="VLUT",.on_render=draw};
    static const S5KeyHookSpec spec={.plugin_fourcc=ID,.key_id=S5_KEY_ID_ANY,
       .scope_mask=S5_KEY_SCOPE_LIVEVIEW,.ev_mask=S5_KEY_EV_PRESS|S5_KEY_EV_REPEAT,
       .priority=24,.on_key=key};
    S5UiHandle h=ui->register_hud(&hud);
    if(h<0 || ui->set_hud_visible(h,1)<0)return -7;
    S5KeyHandle a=keys->register_hook(&spec);
    if(a<0 || keys->set_active(a,1)<0)return -8;
    return 0;
}
static void ready(const S5PluginCtx *ctx){
    (void)ctx;int32_t stars=0;
    if(!kv->get_i32(store,"stars",&stars))favorites=(unsigned)stars&0xffffffu;
    if(autostart)set(0,1);
}
