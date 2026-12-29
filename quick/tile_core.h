/* The core owns the registry. No callback, context pointer or transient slot
 * is exported to the plugin. Picker reads are label-only, including actions. */
static uint32_t tile_id(const S5UiItemSpec *s) {
    unsigned id=s->item_id;
    if(s->plugin_fourcc==S5_UI_FOURCC_SYS){
        if(id>=0xe100 && id<0xe400)return 0; /* My Menu presentation aliases */
        if((id>=0xf101 && id<0xf200)||(id>=0xf201 && id<0xf220)){
            /* Plugin catalog and hotkeys are re-numbered when load order changes. */
            const unsigned char *p=(const unsigned char *)s->label;
            uint32_t v=2166136261u ^ (id>>8);
            if(!p||!*p)return 0;
            while(*p)v=(v^*p++)*16777619u;
            return v|0x80000000u;
        }
    }
    /* Kind distinguishes e.g. BRST:5 (AF-C speed / clear records). */
    return id|((s->kind+1u)<<20);
}
static unsigned tile_scan(unsigned code,unsigned *dst,unsigned cap){
    if(!dst||!cap||cap>S5_UI_MAX_ITEMS)return 0;
    unsigned n=0;
    s5_atomic_fetch_add_u32(&s_ui_cb_depth,1u);
    s5_dmb_sy();
    S5UiItemSlot *table=0;
    uint32_t count=ui_load_items(&table);
    for(unsigned i=0;i<count && n<cap;i++){
        if(!table[i].used)continue;
        const S5UiItemSpec *p=&table[i].spec;
        if(!p->plugin_fourcc || (code && p->plugin_fourcc!=code))continue;
        unsigned k=tile_id(p);
        if(!k)continue;
        if(!code)k=p->plugin_fourcc;
        unsigned j=0;
        while(j<n&&dst[j]!=k)j++;
        if(j==n)dst[n++]=k;
    }
    s5_dmb_sy();
    s5_atomic_fetch_add_u32(&s_ui_cb_depth,0xffffffffu);
    return n;
}
static int tile_visit_inner(unsigned code,unsigned id,int cmd,TileRow *out){
    unsigned group=(id==TILE_GROUP);
    S5UiItemSlot *table=0;
    uint32_t count=ui_load_items(&table);
    S5UiHandle h=-1, page=-1;
    for(unsigned i=0;i<count;i++){
        if(!table[i].used || table[i].spec.plugin_fourcc!=code)continue;
        if(!group && tile_id(&table[i].spec)!=id)continue;
        if(h>=0)return 0;  /* An ambiguous binding must never run a callback. */
        h=(S5UiHandle)i;
        page=table[i].page_id;
        if(group)break;
    }
    if(h<0||page<=0||(unsigned)page>=s_page_cap||!s_pages[page].used)return 0;
    out->value[0]=out->section[0]=out->label[0]=0;
    out->lo=out->hi=0;
    out->kind=S5_UI_SUBPAGE;
    out->flags=0;
    if(group){
        if(code!=0x534e534cu){ /* LumiSense: the toggle moved to Settings. */
            for(unsigned p=1;p<s_page_cap;p++)if(s_pages[p].used &&
                s_pages[p].level==S5_UI_PAGE_LEVEL_L1 && s_pages[p].plugin_fourcc==code){
                page=(S5UiHandle)p;
                if(code!=S5_UI_FOURCC_SYS || (S5UiHandle)p!=mm_home)break;
            }
        }
        const char *title=s5_ui_tr(s_pages[page].title);
        if(code==0x534e534cu)title=s5_ui_tr(table[h].spec.label);
        ui_strcpy_lim(out->label,title,sizeof(out->label));
        out->flags=TILE_VISIBLE;
        if(cmd==4)return tile_focus(page,code==0x534e534cu?h:-1);
        return cmd==0||cmd==1;
    }
    S5UiItemSpec sp;
    if(!s5_ui_get_item_spec_copy(h,&sp)||sp.plugin_fourcc!=code||tile_id(&sp)!=id)return 0;
    ui_strcpy_lim(out->label,s5_ui_tr(sp.label),sizeof(out->label));
    ui_strcpy_lim(out->section,s5_ui_tr(s_pages[page].title),sizeof(out->section));
    out->kind=sp.kind;out->flags=sp.flags;
    if(cmd==0)return 1;
    if(g_ui_state.visible||g_ui_state.dialog_open)return 0;
    if(cmd==4)return tile_focus(page,h);
    if(!ui_item_is_visible_slot((uint32_t)h))return cmd==1;
    out->flags|=TILE_VISIBLE;
    /* Actions, tools with a SET handler, system controls and service switches
       are destinations only. Their own screens retain all confirmations. */
    int can=sp.kind<=S5_UI_INT && sp.get_val && sp.set_val && !sp.on_action &&
            !(sp.flags&S5_UI_FLAG_DISABLED) && code!=S5_UI_FOURCC_SYS &&
            code!=0x4853534eu && (sp.kind!=S5_UI_ENUM || sp.enum_count);
    if(!can)return cmd==1;
    out->lo=sp.kind==S5_UI_INT?sp.int_min:0;
    out->hi=sp.kind==S5_UI_INT?sp.int_max:sp.kind==S5_UI_ENUM?(int)sp.enum_count-1:1;
    if(out->lo>out->hi)return cmd==1;
    out->flags|=TILE_EDIT;
    if(cmd!=1){
#ifndef S5_HOST_TEST
        if(*(volatile const uint8_t*)0x0b3939d8u)return 0;
#endif
        if(cmd==2||cmd==-2)ui_adjust_item(h,cmd>0?1:-1,0);
        else if(cmd==3 && out->raw>=out->lo && out->raw<=out->hi){
            sp.set_val(sp.ctx,out->raw);
            if(sp.flags&S5_UI_FLAG_PERSIST)s5_ui_mark_cfg_dirty();
        }else return 0;
        if(!s5_ui_get_item_spec_copy(h,&sp)||sp.plugin_fourcc!=code||tile_id(&sp)!=id||!sp.get_val)return 0;
    }
    out->raw=sp.get_val(sp.ctx);
    s5_ui_format_item_value(h,out->value,sizeof(out->value),0);
    return 1;
}
static int tile_visit(unsigned code,unsigned id,int cmd,TileRow *out){
    if(!code||!out||cmd < -2||cmd>4||cmd==-1)return 0;
    if(cmd==4 && (g_ui_state.visible || g_ui_state.dialog_open))return 0;
    s5_atomic_fetch_add_u32(&s_ui_cb_depth,1u);
    s5_dmb_sy();
    int ok=tile_visit_inner(code,id,cmd,out);
    s5_dmb_sy();
    s5_atomic_fetch_add_u32(&s_ui_cb_depth,0xffffffffu);
    return ok;
}
