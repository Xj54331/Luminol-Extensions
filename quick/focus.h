/* Included in s5_ui_mgr.c. Only uiTSK may use the manager's scratch lists.
 * Use live handles, never persisted row numbers or simulated keys. */
static int tile_focus_row(S5UiHandle page,S5UiHandle item) {
    if((unsigned)item>=s_item_cap || !s_items[item].used ||
       s_items[item].page_id!=page || (s_items[item].spec.flags&S5_UI_FLAG_DISABLED)) return -1;
    unsigned n=s5_ui_collect_visible_items(page,s_mgr_vis_ids,S5_UI_PAGE_MAX_VIS);
    for(unsigned i=0;i<n;i++) if(s_mgr_vis_ids[i]==item) return (int)i;
    return -1;
}

/* My Menu "hidden" suppresses the tab, not the plugin. Like lq_jump, allow
 * shortcuts through its own validated link, without unhiding or activating it.
 * A plugin's is_visible callback, in contrast, must always be respected. */
static MyEntry *tile_focus_entry(S5UiHandle link) {
    if(mm_home<=0 || (unsigned)link>=s_item_cap) return 0;
    S5UiItemSlot *it=&s_items[link];
    if(!it->used || it->page_id!=mm_home || it->spec.kind!=S5_UI_SUBPAGE ||
       it->spec.plugin_fourcc!=S5_UI_FOURCC_SYS || (it->spec.flags&S5_UI_FLAG_DISABLED)) return 0;
    for(unsigned i=0;i<mm_count;i++){
        MyEntry *e=&mm_entries[i];
        if(e->link==link && it->spec.ctx==e && mm_valid(e)) return e;
    }
    return 0;
}

static int tile_focus(S5UiHandle page,S5UiHandle item) {
    if(g_ui_state.visible || g_ui_state.dialog_open) return 0;
#ifndef S5_HOST_TEST
    if(!s5_is_live_shooting_view()) return 0;
#endif
    if((unsigned)page>=s_page_cap || !s_pages[page].used) return 0;
    /* An L1 with children in My Menu has an intermediate list of L2 links. */
    if(item<0 && s_pages[page].level==S5_UI_PAGE_LEVEL_L1 && mm_home>0) {
        for(unsigned i=0;i<mm_count;i++){
            MyEntry *e=&mm_entries[i];
            if(e->pg!=page || e->enabled==1 || tile_focus_entry(e->link)!=e) continue;
            page=s_items[e->link].spec.target_page;
            if((unsigned)page>=s_page_cap || !s_pages[page].used) return 0;
            break;
        }
    }

    /* Search backwards from the page to an actual rail. Each page enters
     * the queue once, including in plugins with cyclic or shared subpages. */
    uint8_t queue[S5_UI_MAX_PAGES],next[S5_UI_MAX_PAGES],row[S5_UI_MAX_PAGES];
    for(unsigned i=0;i<S5_UI_MAX_PAGES;i++) next[i]=255;
    next[page]=queue[0]=(uint8_t)page;
    unsigned head=0,tail=1,n=ui_collect_l1_tabs(s_mgr_l1_ids,S5_UI_MAX_PAGES);
    S5UiHandle base=-1;
    unsigned rail=0;
    while(head<tail) {
        S5UiHandle child=queue[head++];
        S5UiPageSlot *slot=&s_pages[child];
        S5UiHandle l1=slot->level==S5_UI_PAGE_LEVEL_L2 ? slot->parent_page : child;
        for(rail=0;rail<n && s_mgr_l1_ids[rail]!=l1;rail++) {}
        if(rail<n) { base=child; break; }
        for(unsigned i=0;i<s_item_cap;i++){
            S5UiItemSlot *it=&s_items[i];
            if(!it->used || it->spec.kind!=S5_UI_SUBPAGE || it->spec.target_page!=child) continue;
            unsigned p=it->page_id;
            if(p>=s_page_cap || !s_pages[p].used || next[p]!=255) continue;
            int r=tile_focus_row((S5UiHandle)p,(S5UiHandle)i);
            if(r<0) {
                MyEntry *e=tile_focus_entry((S5UiHandle)i);
                if(!e || e->enabled!=0 || !ui_item_is_visible_slot(i)) continue;
                r=0; /* No visible link to restore on Back. */
            }
            next[p]=(uint8_t)child;
            row[p]=(uint8_t)r;
            queue[tail++]=(uint8_t)p;
        }
    }
    if(base<0) { s5_ui_toast("菜单入口不可用",1400); return 0; }

    s5_ui_open(base);
    if(base==S5_UI_PAGE_ROOT) { /* s5_ui_open(0) means first rail. */
        s_l1_sel=(uint8_t)rail;
        ui_sync_active_content_page(1);
    }
#ifndef S5_HOST_TEST
    s_last_consumed_seq=s_poll_seq;
    s_open_guard_until_ms=g_ui_state.now_ms+220u;
#endif
    if(s_nav[0].page!=base) {
        /* Opening an L1 normally selects its first L2. */
        if(s_pages[base].level!=S5_UI_PAGE_LEVEL_L1 ||
           (unsigned)s_nav[0].page>=s_page_cap || s_pages[s_nav[0].page].parent_page!=base) goto unavailable;
        if(page==base && item<0) { ui_commit_now(1); return 1; }
        s_nav[g_ui_state.nav_depth++]=(S5UiNavFrame){base,0,0};
    }
    while(base!=page) {
        s_nav[g_ui_state.nav_depth-1].cursor=row[base];
        ui_clamp_nav_top();
        base=next[base];
        /* Three frames only. Keep the actual rail and nearest parent when
         * the My Menu wrapper would otherwise consume the last frame. */
        if(g_ui_state.nav_depth==1 && base!=page)
            while(next[base]!=page) base=next[base];
        if(g_ui_state.nav_depth==S5_UI_NAV_DEPTH-1) base=page;
        if(g_ui_state.nav_depth>=S5_UI_NAV_DEPTH || !s_pages[base].used) goto unavailable;
        s_nav[g_ui_state.nav_depth++]=(S5UiNavFrame){base,0,0};
    }
    if(item>=0) {
        int r=tile_focus_row(page,item);
        if(r<0) goto unavailable;
        s_nav[g_ui_state.nav_depth-1].cursor=(uint32_t)r;
    }
    if(g_ui_state.nav_depth>1 || item>=0) s_focus_zone=S5_UI_FOCUS_LIST;
    ui_clamp_nav_top();
    ui_commit_now(1);
    return 1;
unavailable:
    if(g_ui_state.nav_depth>1) s_focus_zone=S5_UI_FOCUS_LIST;
    ui_clamp_nav_top();
    s5_ui_toast("此项当前不可用",1400);
    return 0;
}
