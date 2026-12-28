/* My Menu v2: keep plugin registration order intact. Only change presentation. */
typedef struct {
    uint32_t code;
    S5UiHandle pg,link,toggle;
    uint8_t enabled;
    char title[80];
} MyEntry;
static MyEntry mm_entries[S5_UI_MAX_PAGES];
static uint8_t mm_order[S5_UI_MAX_PAGES], mm_count;
static S5UiHandle mm_home=-1, mm_edit=-1, mm_button=-1;
static int mm_valid(MyEntry *e) {
    return e->pg>0 && (uint32_t)e->pg<s_page_cap && s_pages[e->pg].used &&
        s_pages[e->pg].level==S5_UI_PAGE_LEVEL_L1 && s_pages[e->pg].plugin_fourcc==e->code;
}
static uint32_t mm_list(S5UiHandle page,S5UiHandle *ids,uint32_t cap) {
    unsigned n=0;
    if(page==mm_home && cap){ if(ids) ids[n]=mm_button; n++; }
    for(unsigned i=0;i<mm_count && n<cap;i++){
        MyEntry *e=&mm_entries[mm_order[i]];
        if(!mm_valid(e) || (page==mm_home && e->enabled!=2)) continue;
        if(ids) ids[n]=page==mm_home?e->link:e->toggle;
        n++;
    }
    return n;
}
