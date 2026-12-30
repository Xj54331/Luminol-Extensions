/* MC801 2.90, HEVC UHD MP4 only. See README.md for sources, limits and tests.
 * Existing v_patch hooks own both selectors. No new hook, no changes to the
 * camera's descriptors or format lists. Never hand firmware a plugin-BSS pointer.
 * The optional session is scoped to ONE selected recording quality. */
#ifndef VP_LITE_H
#define VP_LITE_H

#define VP_LITE_FMT       0x08CC4B76u
#define VP_LITE_MP4_QID   0x08CC5538u
#define VP_LITE_RCP       0x06A07AFCu
#define VP_LITE_RC12      0x069E45C0u
#define VP_LITE_QDESC     0x070C5268u
#define VP_LITE_MODE      0x1009u
#define VP_LITE_COUNT     3u
#define VP_LITE_BASE      0x07201D80u

typedef struct __attribute__((aligned(64))) {
    uint32_t p[32]; /* 29 words plus alignment */
    uint32_t r[16]; /*  3 words plus alignment */
} VpLitePair;
_Static_assert(offsetof(VpLitePair, r) == 128u && sizeof(VpLitePair) == 192u, "Lite alignment");
_Static_assert(VP_LITE_BASE >= VP_OG3K_PERSIST_VA + sizeof(VpOg3kPersistTables), "Lite vs. OG");
_Static_assert(VP_LITE_BASE >= VP_PERSIST_TBL_VA + sizeof(VpPersistTables), "Lite vs. HEVC");
_Static_assert(VP_LITE_BASE + VP_LITE_COUNT * sizeof(VpLitePair) <=
               S5_MM_APP_STATE_BASE + S5_MM_APP_STATE_SIZE, "Lite vs. BootGuard");

/* CRC-32 over all 116 + 12 original bytes. These are identities, not a guess
 * based on resolution. An unknown revision is always left untouched. */
static const uint32_t k_lite_crc[] = {0x2EA96B37u, 0xD7E46400u, 0x78A56E88u};
static const uint8_t k_lite_fps[] = {3u, 2u, 0u};
static volatile uint32_t s_lite_slot;   /* 0=off, 1..3 pinned to FB/FC/FD */
static volatile uint8_t s_lite_seen_p, s_lite_seen_r, s_lite_fault;

static void vp_lite_clear(void) {
    s_lite_slot = 0u;
    s5_dmb_sy();
    s_lite_seen_p = s_lite_seen_r = s_lite_fault = 0u;
}

static int vp_lite_stock_code(void) {
    /* Called only BEFORE v_patch installs its own two hooks. Stock Thumb
       entry instructions must be present, including the older AVC hook site. */
    const uint32_t addr[] = {VA_VP_RCP_PROF, VA_VP_RCP_RC12, 0x065A3D40u};
    for (unsigned i=0; i<3; i++)
        if (s5_mmio_rd16(addr[i]) != 0xF5B0u || s5_mmio_rd16(addr[i]+2u) != 0x5F80u)
            return 0;
    return 1;
}

static uint32_t vp_lite_current(void) {
    if (vp_rd8(VP_LITE_FMT) != 5u || vp_rd8(VP_ADDR_HDMI_RAW_EN) != 0u)
        return 0u;
    uint32_t q = s5_mmio_rd16(VP_LITE_MP4_QID) & 0x7fffu;
    if (q < 0xFBu || q > 0xFDu || vp_rd8(VP_ADDR_SYS_FREQ_PAL) != (q == 0xFCu))
        return 0u;
    return q - 0xFAu;
}

static int vp_lite_sources(unsigned i, const uint32_t *p, const uint32_t *r) {
    if (i >= VP_LITE_COUNT ||
        (uintptr_t)p != VP_LITE_RCP + i * 116u ||
        (uintptr_t)r != VP_LITE_RC12 + i * 12u)
        return 0;
    const uint32_t *q = (const uint32_t *)(uintptr_t)(VP_LITE_QDESC + i*40u);
    return q[0] == 0xFBu+i && q[1] == 5u && q[2] == 5u && q[3] == k_lite_fps[i] &&
           q[5] == 72u && q[6] == 2u && q[9] == 1u &&
           p[6] == 72000000u && p[7] == p[6] && p[8] == 3840u && p[9] == 2160u &&
           p[18] == 60000000u && p[17] == 1u &&
           r[0] == 70311u && r[1] == 63280u && r[2] == 0u;
}

static uint32_t vp_lite_fingerprint(const uint32_t *p, const uint32_t *r) {
    uint32_t crc = 0xffffffffu;
    for (unsigned j=0; j<128u; j++) {
        crc ^= (j < 116u) ? ((const uint8_t *)p)[j] : ((const uint8_t *)r)[j-116u];
        for (unsigned b=0; b<8u; b++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static uint32_t vp_lite_scale(uint32_t v) {
    return (v/72u)*50u + ((v%72u)*50u)/72u;
}

static VpLitePair *vp_lite_pair(unsigned i) {
    return (VpLitePair *)(uintptr_t)(VP_LITE_BASE + i*sizeof(VpLitePair));
}

/* Match BOTH windows on BOTH paths, including the unchanged words and flags. */
static int vp_lite_matches(const VpLitePair *pair, const uint32_t *p, const uint32_t *r) {
    for (unsigned j=0; j<29; j++) {
        uint32_t val = (j==6u || j==7u || j==18u) ? vp_lite_scale(p[j]) : p[j];
        if (pair->p[j] != val)
            return 0;
    }
    return pair->p[18] > 0u && pair->p[18] <= pair->p[6] &&
           pair->r[0] == vp_lite_scale(r[0]) && pair->r[1] == vp_lite_scale(r[1]) &&
           pair->r[1] > 0u && pair->r[1] <= pair->r[0] && pair->r[2] == r[2];
}

/* UI thread only, never during capture or startup. Write once in unoccupied
 * persistent RAM. On hot reload only accept an identical existing pair. */
static int vp_lite_prepare(unsigned i) {
    if (i >= VP_LITE_COUNT || !s_next_prof || !s_next_rc12 || !s_api ||
        !s_api->dcache_clean || vp_is_recording() || !vp_is_active())
        return 0;
    const uint32_t *p = s_next_prof(VP_LITE_MODE+i);
    const uint32_t *r = s_next_rc12(VP_LITE_MODE+i);
    if (!vp_lite_sources(i,p,r) || vp_lite_fingerprint(p,r) != k_lite_crc[i])
        return 0;
    VpLitePair *pair = vp_lite_pair(i);
    if (!vp_lite_matches(pair,p,r)) {
        /* The unpacked image pads this allocation with FF. A prepared core
           can instead clear it to 00. Never overwrite mixed/unknown data. */
        uint32_t fill = pair->p[0];
        if (fill != 0u && fill != 0xffffffffu) return 0;
        for (unsigned j=0; j<32u; j++)
            if (pair->p[j] != fill) return 0;
        for (unsigned j=0; j<16u; j++)
            if (pair->r[j] != fill) return 0;
        if (vp_is_recording()) return 0;
        for (unsigned j=0; j<29u; j++)
            pair->p[j] = (j==6u || j==7u || j==18u) ? vp_lite_scale(p[j]) : p[j];
        pair->r[0] = vp_lite_scale(r[0]);
        pair->r[1] = vp_lite_scale(r[1]);
        pair->r[2] = r[2];
        s5_dmb_sy();
        s_api->dcache_clean((uint32_t)(uintptr_t)pair, sizeof(*pair));
        s5_dmb_sy();
    }
    return vp_lite_matches(pair,p,r);
}

static const uint32_t *vp_lite_select(uint32_t enc, const uint32_t *stock, int rc12) {
    uint32_t slot = s_lite_slot;
    if (!slot || slot > VP_LITE_COUNT || enc != VP_LITE_MODE+slot-1u ||
        s_lite_fault || !vp_is_active() || vp_lite_current() != slot)
        return stock;
    s5_dmb_sy();
    unsigned i = slot-1u;
    const VpLitePair *pair = vp_lite_pair(i);
    const uint32_t *p = rc12 ? (s_next_prof ? s_next_prof(enc) : 0) : stock;
    const uint32_t *r = rc12 ? stock : (s_next_rc12 ? s_next_rc12(enc) : 0);
    if (!vp_lite_sources(i,p,r) || !vp_lite_matches(pair,p,r)) {
        s_lite_fault = 1u; /* stays off until the user explicitly re-arms */
        return stock;
    }
    if (s_lite_slot != slot || !vp_is_active() || vp_lite_current()!=slot)
        return stock;
    if (rc12) s_lite_seen_r = 1u;
    else s_lite_seen_p = 1u;
    return rc12 ? pair->r : pair->p;
}

static int32_t vp_lite_get(void *ctx) {
    (void)ctx;
    return s_lite_slot && !s_lite_fault ? 1 : 0;
}

static void vp_lite_set(void *ctx, int32_t v) {
    (void)ctx;
    const char *msg = 0;
    uint32_t slot = vp_lite_current();
    if (vp_is_recording())
        msg = "vp.toast.rec_cfg";
    else if (!v)
        vp_lite_clear();
    else if (v != 1 || !vp_is_active())
        msg = "vp.toast.need_enable";
    else if (!slot)
        msg = "vp.lite.choose";
    else if (!vp_lite_prepare(slot-1u)) {
        vp_lite_clear();
        s_lite_fault = 1u;
        msg = "vp.lite.invalid";
    } else if (vp_is_recording() || vp_lite_current()!=slot || !vp_is_active()) {
        msg = "vp.toast.rec_cfg";
    } else {
        vp_lite_clear();
        s5_dmb_sy();
        s_lite_slot = slot;
        msg = "vp.lite.armed";
    }
    if (s_api && s_api->ui_is_open && s_api->ui_is_open()) {
        if (msg && s_api->ui_toast) s_api->ui_toast(msg, 1800u);
        if (s_api->ui_invalidate) s_api->ui_invalidate();
    }
}

static void vp_lite_fmt(void *ctx, char *buf, uint32_t cap) {
    (void)ctx;
    if (!buf || !cap) return;
    uint32_t pos = 0;
    buf[0] = 0;
    const char *msg =
        s_lite_fault ? "vp.lite.invalid" :
        !s_lite_slot ? "vp.lite.off" :
        !vp_is_active() || s_lite_slot != vp_lite_current() ? "vp.lite.bypass" :
        s_lite_seen_p && s_lite_seen_r ? "vp.lite.both" :
        s_lite_seen_p || s_lite_seen_r ? "vp.lite.one" : "vp.lite.armed";
    s5_str_append(buf,&pos,cap,S5_API_TR(s_api,msg));
}
#endif
