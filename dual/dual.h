/* Two source layers, one active photo table. Included by lut17.c under its
 * reconfiguration lock. No file operations are performed in the pixel path. */
#define DUAL_SLOTS 3u
typedef struct {
    uint32_t cells[S5L_YCBCR33_NODES];
    uint16_t beef[S5L_BEEF9_WORDS];
    uint32_t flags;
    uint8_t grid;
} DualPixels;
typedef struct {
    DualPixels *data;
    char name[S5_DIR_NAME_MAX];
    uint8_t drv;
    uint32_t used;
} DualSlot;
static DualSlot dual_slots[DUAL_SLOTS];
static uint32_t dual_tick;

static void dual_drop_cache(int release) {
    for (unsigned i=0; i<DUAL_SLOTS; ++i) {
        DualSlot *q=&dual_slots[i];
        q->name[0]=0;
        if (release && q->data && s_api && s_api->heap_free) {
            s_api->heap_free(q->data);
            q->data=0;
        }
    }
}

static int dual_match(const DualSlot *q, int mode) {
    if (!s_catalog || mode<=0 || (uint32_t)mode>s_catalog_cnt || !q->data || !q->name[0])
        return 0;
    const S5LutEntry *e=&s_catalog[mode-1];
    return q->drv==e->drv && str_eq_ci(q->name,e->fname);
}

/* Never evict the other selected table. The third slot retains the most
 * recently replaced look. Re-reading and CRC validation are forced on refresh. */
static DualPixels *dual_source(int mode, int protect) {
    if (s_unloading || !s_catalog || mode<=0 || (uint32_t)mode>s_catalog_cnt) {
        s_sd_err=1; return 0;
    }
    DualSlot *q=0, *spare=0;
    for (unsigned i=0;i<DUAL_SLOTS;++i) {
        DualSlot *p=&dual_slots[i];
        if (dual_match(p,mode)) { p->used=++dual_tick; return p->data; }
        if (dual_match(p,protect)) continue;
        if (!p->name[0]) { if (!q || p->data) q=p; }
        else if (!spare || p->used<spare->used) spare=p;
    }
    if (!q) q=spare;
    if (q && !q->data && s_api && s_api->heap_alloc)
        q->data=(DualPixels *)s_api->heap_alloc((uint32_t)sizeof(DualPixels),64u);
    if (!q || !q->data) q=spare;
    if (!q || !q->data) { s_sd_err=4; return 0; }
    uint8_t rebaked=s_last_rebaked;
    if (s_unloading || !load_catalog_s5l((uint32_t)mode-1u) || s_unloading) return 0;
    s_last_rebaked|=rebaked;
    const S5LutEntry *e=&s_catalog[mode-1];
    DualPixels *p=q->data;
    p->grid=s_lut_grid;
    p->flags=s_lut_buf->hdr.flags;
    const uint32_t nodes=p->grid==33u ? S5L_YCBCR33_NODES : S5L_YCBCR17_NODES;
    for (unsigned i=0;i<nodes;++i) p->cells[i]=s_lut_buf->ycbcr_raw[i];
    for (unsigned i=0;i<S5L_BEEF9_WORDS;++i) p->beef[i]=s_lut_buf->beef9[i];
    q->drv=e->drv;
    str_copy(q->name,e->fname,sizeof(q->name));
    q->used=++dual_tick;
    return p;
}

/* Grid endpoints are 255, not 256. Match the stock 17/33 tetrahedron
 * weights, including the last-cell correction. Interpolate Y/Cr in parallel. */
static uint32_t dual_sample(const uint32_t *t, unsigned n, uint32_t in) {
    const unsigned sh=n==33u?3u:4u, step=1u<<sh, threshold=256u-step/2u;
    const unsigned y=in&255u, u=(in>>8)&255u, v=(in>>16)&255u;
    const uint32_t *p=t+(y>>sh)+n*((u>>sh)+n*(v>>sh));
    unsigned a=(y&(step-1u))+(y>=threshold);
    unsigned b=(u&(step-1u))+(u>=threshold);
    unsigned c=(v&(step-1u))+(v>=threshold);
    unsigned i=1u, j=n, k=n*n;
#define DUAL_SORT(x,z,ix,iz) do { if ((x)<(z)) { unsigned tmp=(x); (x)=(z); (z)=tmp; tmp=(ix); (ix)=(iz); (iz)=tmp; } } while(0)
    DUAL_SORT(a,b,i,j);
    DUAL_SORT(b,c,j,k);
    DUAL_SORT(a,b,i,j);
#undef DUAL_SORT
    const uint32_t p0=p[0], p1=p[i], p2=p[i+j], p3=p[1u+n+n*n];
    const uint32_t m=0x00ff00ffu, z=0x0000ff00u;
    uint32_t yc=(p0&m)*(step-a)+(p1&m)*(a-b)+(p2&m)*(b-c)+(p3&m)*c+(step/2u)*0x10001u;
    uint32_t cb=(p0&z)*(step-a)+(p1&z)*(a-b)+(p2&z)*(b-c)+(p3&z)*c+(step/2u)*256u;
    return ((yc>>sh)&m)|((cb>>sh)&z);
}

static uint32_t dual_blend(uint32_t raw, uint32_t id, unsigned alpha) {
    const uint32_t m=0x00ff00ffu, z=0x0000ff00u, inv=256u-alpha;
    uint32_t yc=(raw&m)*alpha+(id&m)*inv+0x00800080u;
    uint32_t cb=(raw&z)*alpha+(id&z)*inv+0x00008000u;
    return ((yc>>8)&m)|((cb>>8)&z);
}

static uint32_t dual_axis(unsigned i, unsigned n) {
    return i==n-1u ? 255u : i<<(n==33u ? 3u : 4u);
}

static int dual_compose(const DualPixels *first,unsigned pa,const DualPixels *last,unsigned pb) {
    unsigned n=first->grid>last->grid?first->grid:last->grid;
    const unsigned a=(pa*256u+50u)/100u, b=(pb*256u+50u)/100u;
    /* Blend the second source before interpolation, exactly as the original
     * one-layer code would. Use the output area as temporary workspace. */
    uint32_t *staged=s_lut_buf->ycbcr;
    const uint32_t *second=last->cells;
    if (b!=256u) {
        unsigned t=last->grid, off=0u;
        for (unsigned v=0;v<t;++v) {
            if (s_unloading) return 0;
            for (unsigned u=0;u<t;++u) {
                uint32_t chroma=(dual_axis(v,t)<<16)|(dual_axis(u,t)<<8);
                for (unsigned y=0;y<t;++y,++off)
                    staged[off]=dual_blend(last->cells[off],chroma|dual_axis(y,t),b);
            }
        }
        second=staged;
    }
    const uint32_t *initial=first->cells;
    if (first->grid!=n && a!=256u) {
        /* Match the original 17^3 path: blend each vertex first, then
         * interpolate, so both operations round at the same boundaries. */
        unsigned i=0u;
        for (unsigned v=0;v<17u;++v) {
            if (s_unloading) return 0;
            for (unsigned u=0;u<17u;++u) {
                uint32_t chroma=(dual_axis(v,17u)<<16)|(dual_axis(u,17u)<<8);
                for (unsigned y=0;y<17u;++y,++i)
                    s_lut_buf->mixed17[i]=dual_blend(first->cells[i],chroma|dual_axis(y,17u),a);
            }
        }
        initial=s_lut_buf->mixed17;
    }
    unsigned off=0u;
    for (unsigned v=0;v<n;++v) {
        if (s_unloading) return 0;
        for (unsigned u=0;u<n;++u) {
            uint32_t chroma=(dual_axis(v,n)<<16)|(dual_axis(u,n)<<8);
            for (unsigned y=0;y<n;++y,++off) {
                uint32_t id=chroma|dual_axis(y,n);
                uint32_t tmp=first->grid==n?initial[off]:dual_sample(initial,first->grid,id);
                if (first->grid==n && a!=256u) tmp=dual_blend(tmp,id,a);
                s_lut_buf->ycbcr_raw[off]=dual_sample(second,last->grid,tmp);
            }
        }
    }
    /* Force the existing live-view fallback to sample the final composite. */
    s_lut_buf->hdr.flags=n==33u?S5L_FLAG_YCBCR33:S5L_FLAG_YCBCR17;
    s_lut_grid=(uint8_t)n;
    return 1;
}

static void dual_short_name(char *dst,unsigned cap,int b) {
    uint32_t pos=0;
    str_append(dst,&pos,cap,b?"B":"A");
    str_append_u32(dst,&pos,cap,(uint32_t)(b?s_mode_b:s_mode));
    str_append(dst,&pos,cap," ");
    str_append_u32(dst,&pos,cap,(uint32_t)(b?s_strength_b:s_strength));
    str_append(dst,&pos,cap,"%");
}

/* Both live view and JPEG use precisely one published table each. Setting B
 * to OFF selects the unmodified A-only blending and native preview path. */
static int dual_prepare(void) {
    if (s_enabled && (((s_missing & 1u) && !s_skip_a && s_strength>0) ||
                      ((s_missing & 2u) && !s_skip_b && s_strength_b>0))) {
        s_sd_err=5u;
        return 0;
    }
    int ma=(!s_skip_a && s_strength>0) ? s_mode:0;
    int mb=(!s_skip_b && s_strength_b>0) ? s_mode_b:0;
    if ((!ma && !mb) || !s_enabled || !s_catalog) return 0;
    if (!lut_ensure_buf()) { s_sd_err=4; return 0; }
    int bfirst=mb && (!ma || s_reverse);
    int first=bfirst?mb:ma, last=bfirst?ma:mb;
    unsigned pa=(unsigned)(bfirst?s_strength_b:s_strength);
    unsigned pb=(unsigned)(bfirst?s_strength:s_strength_b);
    DualPixels *f=dual_source(first,last);
    if (!f || s_unloading) return 0;
    if (last) {
        DualPixels *l=dual_source(last,first);
        if (!l || s_unloading || !dual_compose(f,pa,l,pb)) return 0;
        char a[12],b[12]; uint32_t pos=0;
        dual_short_name(a,sizeof(a),bfirst);
        dual_short_name(b,sizeof(b),!bfirst);
        str_append(s_active_title,&pos,sizeof(s_active_title),a);
        str_append(s_active_title,&pos,sizeof(s_active_title),">");
        str_append(s_active_title,&pos,sizeof(s_active_title),b);
        s_live_pct=100; /* strengths are already baked */
    } else {
        s_lut_grid=f->grid;
        s_lut_buf->hdr.flags=f->flags;
        unsigned count=f->grid==33u?S5L_YCBCR33_NODES:S5L_YCBCR17_NODES;
        for (unsigned i=0;i<count;++i) s_lut_buf->ycbcr_raw[i]=f->cells[i];
        for (unsigned i=0;i<S5L_BEEF9_WORDS;++i) s_lut_buf->beef9[i]=f->beef[i];
        str_copy(s_active_title,s_catalog[first-1].title,sizeof(s_active_title));
        s_live_b=(uint8_t)bfirst;
        s_live_pct=(int32_t)pa;
    }
    s_live_style=s_catalog[first-1].style;
    str_copy(s_live_file,s_catalog[first-1].fname,sizeof(s_live_file));
    s_loaded_drv=s_catalog[first-1].drv;
    return !s_unloading;
}
