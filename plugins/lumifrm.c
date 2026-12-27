// LumiFrame 0.6.0 | DC-S5 V2.90, orientation-aware full-size JPEG, load after lut17.
// Features: single-core ARM NEON centered 90% scaling + cooperative
// 1ms yield every 512 rows, block 16x24, optional custom marks (modes 1..7).
#include <stddef.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include "s5_plugin_abi.h"
#define LF_ID 0x4d52464cu /* LFRM */
#define W 6000u
#define H 4000u
#define EDGE 300u
#define TOP 200u
#define FOOT 3800u
#define INNER_W 5400u
#define INNER_H 3600u

enum {
    MODE_OFF = 0,
    MODE_WHITE = 1,
    MODE_BLACK = 2,
    MODE_SIG_WHITE = 3,
    MODE_CINEMA = 4,
    MODE_INIMAGE_SIG = 5,
    MODE_FILM_DATE = 6,
    MODE_PURE_WHITE_SIG = 7,
    MODE_MIST = 8, MODE_GRAPHITE = 9, MODE_MAX = 9
};

// BT.601 full-range signed chroma (0 = neutral in S5 still pipeline).
#define RED_Y    90u
#define RED_CB   ((uint8_t)(int8_t)-30)
#define RED_CR   ((uint8_t)90)
#define AMBER_Y  195u
#define AMBER_CB ((int32_t)-65)
#define AMBER_CR ((int32_t)66)

static const S5PhotoSvc *photo;
static const S5SysSvc *sys;
static S5PhotoHandle handle = S5_PHOTO_INVALID_HANDLE;
static int32_t style, model, date_enabled;
/* The photo pass has no Orientation field. Sample the S5's axes once per bake.
 * Keep native Y/C raster geometry. Logical y is relative to a 4000-high
 * template, so the distance to the displayed bottom is always H-y. */
#include "lumisens_pose.h"
static int32_t follow=1;
static int32_t anchor, dim;
static unsigned sig_scale(void) {return dim==1?2u:dim==2?3u:4u;}
static unsigned aligned_x(unsigned w,unsigned n) {
    return anchor==1?160u:anchor==2?w-160u-n:(w-n)/2u;
}
static int orientation(void) {
#ifndef S5_HOST_TEST
    if(follow) {
        const volatile int16_t *a=(const volatile int16_t *)0x08b18d94u;
        int z=a[0],x=a[1],y=a[2];
        if(z==a[0] && x==a[1] && y==a[2]) {
            int p=ls_classify(x/4,y/4,z/4);
            if(p) return p;
        }
    }
#endif
    return LS_NORMAL;
}
static int portrait(int p) {return p==LS_UP || p==LS_DOWN;}
static unsigned width_for(int p) {return portrait(p)?H:W;}
typedef struct {uint8_t *at; int dx;} Row;
static Row line_at(uint8_t *base,unsigned stride,int pose,unsigned y) {
    switch(pose) {
    case LS_UP: return (Row){base+H-1u-y,(int)stride};
    case LS_DOWN: return (Row){base+(H-1u)*stride+(W-H+y),-(int)stride};
    case LS_INVERTED: return (Row){base+(H-1u-y)*stride+W-1u,-1};
    default:return (Row){base+y*stride,1};
    }
}
#define PX(r,i) ((r).at[(int)(i)*(r).dx])
/* Map a sample to the first byte of its native CbCr pair. */
static uint8_t *pair_at(uint8_t *base,unsigned stride,unsigned step,int pose,unsigned x,unsigned y) {
    unsigned u=x,v=y;
    if(pose==LS_UP) {u=H-1u-y;v=x;}
    else if(pose==LS_DOWN) {u=W-H+y;v=H-1u-x;}
    else if(pose==LS_INVERTED) {u=W-1u-x;v=H-1u-y;}
    return base+(v/step)*stride+(u&~1u);
}
/* Only maintain the affected band. Rotated strips span columns. */
static void sync_band(uint8_t *base,unsigned stride,unsigned step,int pose,
                      unsigned lo,unsigned hi,int after) {
    void (*fn)(uint32_t,uint32_t)=after?sys->dcache_clean:sys->dcache_clean_inv;
    if(portrait(pose)) {
        unsigned start=pose==LS_UP?H-hi:W-H+lo;
        for(unsigned r=0;r<H/step;r++) {
            uintptr_t a=(uintptr_t)(base+r*stride+start), b=a+hi-lo;
            a&=~(uintptr_t)31u;b=(b+31u)&~(uintptr_t)31u;
            fn((uint32_t)a,(uint32_t)(b-a));
        }
    } else {
        unsigned first=pose==LS_INVERTED?H-hi:lo;
        fn((uint32_t)(uintptr_t)(base+(first/step)*stride),((hi-lo)/step)*stride);
    }
}


// Original 5x7 block lettering for 0..9, dot, L U M I X S, space, apostrophe.
// Expand a row to the original 16x24 rendering grid without a system font.
static const uint8_t glyph_adv[19]={16,16,16,16,16,16,16,16,16,16,8,16,16,16,16,16,16,10,8};
static const uint8_t glyphs[19][7]={
    {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14},{0,0,0,0,0,16,16},{16,16,16,16,16,16,31},
    {17,17,17,17,17,17,14},{17,27,21,21,17,17,17},{14,4,4,4,4,4,14},
    {17,17,10,4,10,17,17},{15,16,16,14,1,1,30},{0},{16,16,0,0,0,0,0}
};
static uint16_t glyph_row(unsigned id,unsigned row){
    if(row<1 || row>21 || id>=19) return 0;
    unsigned bits=glyphs[id][(row-1)/3],out=0;
    for(unsigned i=0;i<5;i++) if(bits&(16u>>i))out|=7u<<(3*i);
    return (uint16_t)out;
}
#include "watermark.h"

static const uint8_t label_s5[] = {11,12,13,14,15,17,16,5};

static int read_date(const volatile uint8_t *src, uint8_t *out) {
    uint8_t a[4];
    for (unsigned t=0;t<4;t++) {
        for (unsigned i=0;i<4;i++) a[i]=src[i];
#if defined(__arm__)
        __asm__ volatile("dmb sy" ::: "memory");
#endif
        unsigned i=0;
        while(i<4 && src[i]==a[i]) i++;
        if(i!=4) continue;
        unsigned y=a[0]+256u*a[1], m=a[2], d=a[3];
        static const uint8_t days[]={31,28,31,30,31,30,31,31,30,31,30,31};
        if(y<2000 || y>2099 || !m || m>12 || !d ||
           d>days[m-1]+(unsigned)(m==2 && !(y%4))) return 0;
        out[0]=2;out[1]=0;out[2]=(y%100)/10;out[3]=y%10;out[4]=10;
        out[5]=m/10;out[6]=m%10;out[7]=10;out[8]=d/10;out[9]=d%10;
        return 1;
    }
    return 0;
}
static void fill(uint8_t *p,unsigned n,uint8_t value) {
#if defined(__ARM_NEON)
    uint8x16_t v=vdupq_n_u8(value);
    unsigned i=0;
    for(;i+16u<=n;i+=16u) vst1q_u8(p+i,v);
    for(;i<n;i++) p[i]=value;
#else
    for(unsigned i=0;i<n;i++) p[i]=value;
#endif
}
static void fill_chroma(uint8_t *p,unsigned x0,unsigned x1,uint8_t cb,uint8_t cr) {
    unsigned a=x0 & ~1u, b=(x1+1u) & ~1u;
    if(b>W) b=W;
    for(unsigned x=a;x<b;x+=2) { p[x]=cb; p[x+1]=cr; }
}
static unsigned text_width(const uint8_t *ids,unsigned n,unsigned scale) {
    unsigned w=0;
    for(unsigned k=0;k<n;k++) w+=glyph_adv[ids[k]]*scale;
    return w;
}
static void draw_text_row(uint8_t *p,const uint8_t *ids,unsigned n,unsigned gr,
                          unsigned scale,uint8_t ink) {
    for(unsigned k=0;k<n;k++) {
        uint16_t bits=glyph_row(ids[k],gr);
        unsigned adv=glyph_adv[ids[k]];
        for(unsigned j=0;j<16u && j<adv;j++)
            if(bits & (1u<<j)) fill(p+j*scale,scale,ink);
        p+=adv*scale;
    }
}
static void draw_sig_row(uint8_t *p,unsigned sr,unsigned scale,uint8_t ink) {
    const uint8_t *row=signature_mask+sr*SIG_STRIDE;
    for(unsigned x=0;x<SIG_W;x++)
        if(row[x>>3] & (1u<<(x&7u))) fill(p+x*scale,scale,ink);
}
static void frame_cfg(int mode,uint8_t *bg,uint8_t *hairline) {
    if(mode==MODE_MIST) { *bg=238u; *hairline=192u; }
    else if(mode==MODE_GRAPHITE) { *bg=34u; *hairline=90u; }
    else if(mode==MODE_WHITE) { *bg=255u; *hairline=255u; }
    else if(mode==MODE_BLACK) { *bg=0u; *hairline=0u; }
    else if(mode==MODE_SIG_WHITE) { *bg=255u; *hairline=226u; }
    else { *bg=10u; *hairline=48u; }
}
static void span_y(uint8_t *p,unsigned len,int mode,uint8_t bg,
                   uint8_t hairline,unsigned row,int show_model,
                   const uint8_t *date) {
    fill(p,len,bg);
    // Subtle 2px hairline border around inner 5400x3600 photo for styles 3 & 4.
    if(hairline!=bg &&
       ((row>=TOP-2u && row<TOP) || (row>=FOOT && row<FOOT+2u)))
        fill(p+EDGE-2u,INNER_W+4u,hairline);
    if(row<FOOT) return;

    // Bottom 200px bar: y in [3800, 4000), center cy = 3900.
    // Model (block 16x24, scale 4 -> 96px tall): y in [3852, 3948)
    // Date  (block 16x24, scale 3 -> 72px tall): y in [3864, 3936)
    // Mark  (custom 112x36,     scale 3 -> 108px tall): y in [3846, 3954)
    uint8_t ink_m=(mode==MODE_WHITE || mode==MODE_SIG_WHITE || mode==MODE_MIST) ? 18u : 242u;
    uint8_t ink_d=(mode==MODE_WHITE || mode==MODE_SIG_WHITE || mode==MODE_MIST) ? 40u : 182u;
    uint8_t ink_s=(mode==MODE_SIG_WHITE) ? 45u : 225u;
    unsigned edge=len==W?EDGE:TOP;
    unsigned mx=edge;
    if(mode==MODE_CINEMA) {
        if(row>=3854u && row<3946u) fill(p+edge,14u,RED_Y);
        mx=edge+42u;
    }
    if(show_model && row>=3852u && row<3948u)
        draw_text_row(p+mx,label_s5,8,(row-3852u)/4u,4u,ink_m);
    if((mode==MODE_SIG_WHITE || mode==MODE_CINEMA) && row>=3846u && row<3954u)
        draw_sig_row(p+(len-SIG_W*3u)/2u,(row-3846u)/3u,3u,ink_s);
    if(date && row>=3864u && row<3936u) {
        unsigned dw=text_width(date,10,3u);
        draw_text_row(p+len-edge-dw,date,10,(row-3864u)/3u,3u,ink_d);
    }
}
static void span_c(uint8_t *p,unsigned len,int mode,unsigned row) {
    fill(p,len,0u);
    if(mode==MODE_CINEMA && row>=3854u && row<3946u)
        fill_chroma(p,EDGE,EDGE+14u,RED_CB,RED_CR);
}

// 10 source samples -> 9 destination samples by area averaging (NEON accelerated).
static uint8_t line_buf[W];
static inline unsigned mix(unsigned a,unsigned b,unsigned t) {
    return ((9u-t)*a+(1u+t)*b+5u)/10u;
}
static void vmix_row(const uint8_t *a,const uint8_t *b,uint8_t *out,
                     unsigned t,int chroma) {
#if defined(__ARM_NEON)
    uint8x8_t w0=vdup_n_u8((uint8_t)(9u-t));
    uint8x8_t w1=vdup_n_u8((uint8_t)(1u+t));
    uint16x8_t v5=vdupq_n_u16(5u);
    uint8x16_t vbias=vdupq_n_u8(chroma ? 128u : 0u);
    for(unsigned x=0;x<W;x+=16u) {
        uint8x16_t va=vld1q_u8(a+x);
        uint8x16_t vb=vld1q_u8(b+x);
        if(chroma) { va=veorq_u8(va,vbias); vb=veorq_u8(vb,vbias); }
        uint16x8_t slo=vmlal_u8(vmlal_u8(v5,vget_low_u8(va),w0),vget_low_u8(vb),w1);
        uint16x8_t shi=vmlal_u8(vmlal_u8(v5,vget_high_u8(va),w0),vget_high_u8(vb),w1);
        int16x8_t rlo=vqdmulhq_n_s16(vreinterpretq_s16_u16(slo),3277);
        int16x8_t rhi=vqdmulhq_n_s16(vreinterpretq_s16_u16(shi),3277);
        vst1q_u8(out+x,vcombine_u8(vmovn_u16(vreinterpretq_u16_s16(rlo)),
                                   vmovn_u16(vreinterpretq_u16_s16(rhi))));
    }
#else
    unsigned bias=chroma ? 128u : 0u;
    for(unsigned x=0;x<W;x++)
        out[x]=(uint8_t)mix(a[x]^bias,b[x]^bias,t);
#endif
}
static void hmix_row(const uint8_t *src,uint8_t *dst,int chroma) {
#if defined(__ARM_NEON)
    uint16x8_t v5=vdupq_n_u16(5u);
    if(!chroma) {
        static const uint8_t w0a[8]={9,8,7,6,5,4,3,2};
        static const uint8_t w1a[8]={1,2,3,4,5,6,7,8};
        uint8x8_t w0=vld1_u8(w0a), w1=vld1_u8(w1a);
        const uint8_t *s=src;
        uint8_t *q=dst;
        for(unsigned block=0;block<W/10u;block++,s+=10u,q+=9u) {
            uint16x8_t sum=vmlal_u8(vmlal_u8(v5,vld1_u8(s),w0),vld1_u8(s+1),w1);
            int16x8_t res=vqdmulhq_n_s16(vreinterpretq_s16_u16(sum),3277);
            vst1_u8(q,vmovn_u16(vreinterpretq_u16_s16(res)));
            q[8]=(uint8_t)(((s[8]+9u*s[9]+5u)*6554u)>>16);
        }
    } else {
        static const uint8_t c0a[8]={9,9,8,8,7,7,6,6};
        static const uint8_t c1a[8]={1,1,2,2,3,3,4,4};
        static const uint8_t c0b[8]={5,5,4,4,3,3,2,2};
        static const uint8_t c1b[8]={5,5,6,6,7,7,8,8};
        uint8x8_t w0a=vld1_u8(c0a), w1a=vld1_u8(c1a);
        uint8x8_t w0b=vld1_u8(c0b), w1b=vld1_u8(c1b);
        uint8x8_t v128=vdup_n_u8(128u);
        const uint8_t *s=src;
        uint8_t *q=dst;
        for(unsigned block=0;block<W/20u;block++,s+=20u,q+=18u) {
            uint16x8_t sa=vmlal_u8(vmlal_u8(v5,vld1_u8(s),w0a),vld1_u8(s+2),w1a);
            uint16x8_t sb=vmlal_u8(vmlal_u8(v5,vld1_u8(s+8),w0b),vld1_u8(s+10),w1b);
            uint8x8_t ra=vmovn_u16(vreinterpretq_u16_s16(vqdmulhq_n_s16(vreinterpretq_s16_u16(sa),3277)));
            uint8x8_t rb=vmovn_u16(vreinterpretq_u16_s16(vqdmulhq_n_s16(vreinterpretq_s16_u16(sb),3277)));
            vst1_u8(q,veor_u8(ra,v128));
            vst1_u8(q+8,veor_u8(rb,v128));
            q[16]=(uint8_t)((((s[16]+9u*s[18]+5u)*6554u)>>16)^128u);
            q[17]=(uint8_t)((((s[17]+9u*s[19]+5u)*6554u)>>16)^128u);
        }
    }
#else
    unsigned lanes=chroma ? 2u : 1u;
    unsigned bias=chroma ? 128u : 0u;
    uint8_t *q=dst;
    for(unsigned block=0;block<W;block+=10u*lanes)
        for(unsigned j=0;j<9u;j++)
            for(unsigned lane=0;lane<lanes;lane++) {
                unsigned x=block+j*lanes+lane;
                *q++=(uint8_t)(mix(src[x],src[x+lanes],j)^bias);
            }
#endif
}
static void plane(int pose,uint8_t *p,unsigned stride,unsigned step,int cached,int chroma,
                  int mode,uint8_t bg,uint8_t hairline,int show_model,
                  const uint8_t *date) {
    unsigned total_bytes=(H/step)*stride;
    if(cached) sys->dcache_clean_inv((uint32_t)(uintptr_t)p,total_bytes);

    unsigned top=TOP/step, rows=INNER_H/step;
    // Walk outwards from centre (split = rows/2 for centered TOP=200).
    for(unsigned k=0;k<rows;k++) {
        unsigned r=k<rows/2u ? rows/2u-1u-k : k;
        unsigned sy=r+r/9u, t=r%9u;
        uint8_t *a=p+sy*stride, *b=a+stride, *dst=p+(top+r)*stride;
        vmix_row(a,b,line_buf,t,chroma);
        fill(dst,EDGE,bg);
        fill(dst+W-EDGE,EDGE,bg);
        if(!chroma && hairline!=bg) {
            fill(dst+EDGE-2u,2u,hairline);
            fill(dst+W-EDGE,2u,hairline);
        }
        hmix_row(line_buf,dst+EDGE,chroma);
        if(((k+1u)&511u)==0u && sys && sys->yield_ms) sys->yield_ms(1u);
    }
    // Paint equal top & bottom margins last, after original edge rows consumed.
    for(unsigned y=0;y<TOP;y+=step) {
        uint8_t *dt=p+(y/step)*stride;
        uint8_t *db=p+((y+FOOT)/step)*stride;
        if(chroma) {
            span_c(dt,W,mode,y);
            span_c(db,W,pose==LS_NORMAL?mode:MODE_WHITE,y+FOOT);
        } else {
            span_y(dt,W,mode,bg,hairline,y,0,NULL);
            if(pose==LS_NORMAL) span_y(db,W,mode,bg,hairline,y+FOOT,show_model,date);
            else span_y(db,W,MODE_WHITE,bg,hairline,y+FOOT,0,NULL);
        }
    }
    if(pose!=LS_NORMAL) {
        unsigned w=width_for(pose), delta=portrait(pose)?50u:0u;
        if(!chroma) {
            for(unsigned y=3846;y<3954;y++){
                span_y(line_buf,w,mode,bg,hairline,y,show_model,date);
                Row dst=line_at(p,stride,pose,y-delta);
                for(unsigned x=0;x<w;x++) PX(dst,x)=line_buf[x];
            }
        } else if(mode==MODE_CINEMA) {
            unsigned left=portrait(pose)?TOP:EDGE;
            for(unsigned y=3854;y<3946;y+=portrait(pose)?2u:step)
                for(unsigned x=left;x<left+14;x+=portrait(pose)?step:2u) {
                    uint8_t *c=pair_at(p,stride,step,pose,x,y-delta);
                    c[0]=RED_CB;c[1]=RED_CR;
                }
        }
    }
    if(cached) sys->dcache_clean((uint32_t)(uintptr_t)p,total_bytes);
}

// --- In-image lossless modes (no scaling, no border, 100% 24MP) ---
static void blend_sig_shadow_y(Row p,unsigned x0,unsigned y,unsigned y0,
                               unsigned scale,unsigned target_y) {
    unsigned h=SIG_H*scale;
    if(y>=y0+5u && y<y0+5u+h) {
        const uint8_t *row=signature_mask+((y-(y0+5u))/scale)*SIG_STRIDE;
        for(unsigned x=0;x<SIG_W;x++)
            if(row[x>>3] & (1u<<(x&7u)))
                for(unsigned s=0;s<scale;s++)
                    PX(p,x0+5u+x*scale+s)=(uint8_t)(PX(p,x0+5u+x*scale+s)>>1);
    }
    if(y>=y0 && y<y0+h) {
        const uint8_t *row=signature_mask+((y-y0)/scale)*SIG_STRIDE;
        for(unsigned x=0;x<SIG_W;x++)
            if(row[x>>3] & (1u<<(x&7u)))
                for(unsigned s=0;s<scale;s++) {
                    unsigned idx=x0+x*scale+s;
                    PX(p,idx)=(uint8_t)((PX(p,idx)+3u*target_y)>>2);
                }
    }
}
static void blend_text_shadow_y(Row p,unsigned x0,const uint8_t *ids,
                                unsigned n,unsigned y,unsigned y0,
                                unsigned scale,unsigned target_y) {
    unsigned h=24u*scale;
    if(y>=y0+4u && y<y0+4u+h) {
        unsigned gr=(y-(y0+4u))/scale;
        unsigned cx=x0+4u;
        for(unsigned k=0;k<n;k++) {
            uint16_t bits=glyph_row(ids[k],gr);
            unsigned adv=glyph_adv[ids[k]];
            for(unsigned j=0;j<16u && j<adv;j++)
                if(bits & (1u<<j))
                    for(unsigned s=0;s<scale;s++)
                        PX(p,cx+j*scale+s)=(uint8_t)(PX(p,cx+j*scale+s)>>1);
            cx+=adv*scale;
        }
    }
    if(y>=y0 && y<y0+h) {
        unsigned gr=(y-y0)/scale;
        unsigned cx=x0;
        for(unsigned k=0;k<n;k++) {
            uint16_t bits=glyph_row(ids[k],gr);
            unsigned adv=glyph_adv[ids[k]];
            for(unsigned j=0;j<16u && j<adv;j++)
                if(bits & (1u<<j))
                    for(unsigned s=0;s<scale;s++) {
                        unsigned idx=cx+j*scale+s;
                        PX(p,idx)=(uint8_t)((PX(p,idx)+3u*target_y)>>2);
                    }
            cx+=adv*scale;
        }
    }
}
static int process_inimage_sig(int pose,uint8_t *ybase,unsigned y_stride,int y_cached,
                               int show_model,const uint8_t *date) {
    if(!HAS_MARK && !show_model && !date) return 0;
    uint8_t meta[20];
    unsigned mn=0;
    if(show_model) { for(unsigned i=0;i<8;i++) meta[mn++]=label_s5[i]; }
    if(show_model && date) { meta[mn++]=17u; meta[mn++]=17u; }
    if(date) { for(unsigned i=0;i<10;i++) meta[mn++]=date[i]; }

    unsigned sc=sig_scale();
    unsigned y_sig=(mn ? 3668u : 3740u)+SIG_H*(4u-sc);
    unsigned y_meta=3836u;
    unsigned y_min=y_sig;
    unsigned y_max=mn ? (y_meta+24u*3u+6u) : (y_sig+SIG_H*sc+6u);
    if(y_cached) sync_band(ybase,y_stride,1,pose,y_min,y_max,0);

    unsigned sig_x=aligned_x(width_for(pose),SIG_W*sc);
    unsigned meta_x=mn ? aligned_x(width_for(pose),text_width(meta,mn,3u)) : 0u;
    for(unsigned y=y_min;y<y_max;y++) {
        Row row=line_at(ybase,y_stride,pose,y);
        blend_sig_shadow_y(row,sig_x,y,y_sig,sc,255u);
        if(mn) blend_text_shadow_y(row,meta_x,meta,mn,y,y_meta,3u,242u);
    }
    if(y_cached) sync_band(ybase,y_stride,1,pose,y_min,y_max,1);
    return 1;
}
static inline uint8_t blend_signed_c(uint8_t old_u,int32_t target,int num,int den) {
    int32_t o=(int32_t)(int8_t)old_u;
    int32_t v=(o*(den-num)+target*num)/den;
    if(v<-128) v=-128;
    if(v>127) v=127;
    return (uint8_t)(int8_t)v;
}
static int process_film_date(int pose,uint8_t *ybase,unsigned y_stride,int y_cached,
                             uint8_t *cbase,unsigned c_stride,int c_cached,
                             unsigned cstep,int show_model,const uint8_t *date) {
    if(!show_model && !date) return 0;
    uint8_t fdate[9];
    if(date) {
        fdate[0]=18u; fdate[1]=date[2]; fdate[2]=date[3]; fdate[3]=17u;
        fdate[4]=date[5]; fdate[5]=date[6]; fdate[6]=17u;
        fdate[7]=date[8]; fdate[8]=date[9];
    }
    unsigned y_min=3740u, y_max=3868u;
    if(y_cached) sync_band(ybase,y_stride,1,pose,y_min,y_max,0);

    unsigned dx0=date ? (width_for(pose)-200u-text_width(fdate,9,5u)) : 0u;
    for(unsigned y=y_min;y<y_max;y++) {
        Row row=line_at(ybase,y_stride,pose,y);
        if(show_model && y>=3784u && y<3856u)
            blend_text_shadow_y(row,200u,label_s5,8,y,3784u,3u,235u);
        if(date && y>=3740u && y<3860u) {
            unsigned gr=(y-3740u)/5u;
            unsigned cx=dx0;
            for(unsigned k=0;k<9u;k++) {
                uint16_t bits=glyph_row(fdate[k],gr);
                unsigned adv=glyph_adv[fdate[k]];
                for(unsigned j=0;j<16u && j<adv;j++)
                    if(bits & (1u<<j))
                        for(unsigned s=0;s<5u;s++) {
                            unsigned idx=cx+j*5u+s;
                            PX(row,idx)=(uint8_t)((PX(row,idx)+3u*AMBER_Y)>>2);
                        }
                cx+=adv*5u;
            }
        }
    }
    if(y_cached) sync_band(ybase,y_stride,1,pose,y_min,y_max,1);
    if(date) {
        if(c_cached) sync_band(cbase,c_stride,cstep,pose,3740,3860,0);
        unsigned sx=portrait(pose)?cstep:2u, sy=portrait(pose)?2u:cstep;
        for(unsigned y=3740u;y<3860u;y+=sy) {
            unsigned gr=(y-3740u)/5u;
            unsigned cx=dx0;
            for(unsigned k=0;k<9u;k++) {
                uint16_t bits=glyph_row(fdate[k],gr);
                unsigned adv=glyph_adv[fdate[k]];
                for(unsigned j=0;j<16u && j<adv;j++)
                    if(bits & (1u<<j)) {
                        unsigned x0=(cx+j*5u)&~(sx-1u);
                        unsigned x1=(cx+j*5u+5u+sx-1u)&~(sx-1u);
                        for(unsigned x=x0;x<x1;x+=sx) {
                            uint8_t *row=pair_at(cbase,c_stride,cstep,pose,x,y);
                            row[0]=blend_signed_c(row[0],AMBER_CB,3,4);
                            row[1]=blend_signed_c(row[1],AMBER_CR,3,4);
                        }
                    }
                cx+=adv*5u;
            }
        }
        if(c_cached) sync_band(cbase,c_stride,cstep,pose,3740,3860,1);
    }
    return 1;
}

static int process_pure_white_sig(int pose,uint8_t *ybase,unsigned y_stride,int y_cached) {
    // Clean wide-tracked wide mark (128x20 * 4 = 512x80 px) placed close to
    // the bottom edge: y in [3876, 3956) (only 44px above bottom edge).
    unsigned scale=sig_scale(), y0=3956u-CAPS_H*scale;
    unsigned h=CAPS_H*scale;
    unsigned y_min=y0, y_max=y0+h+4u;
    if(y_cached) sync_band(ybase,y_stride,1,pose,y_min,y_max,0);

    unsigned x0=aligned_x(width_for(pose),CAPS_W*scale);
    for(unsigned y=y_min;y<y_max;y++) {
        Row row=line_at(ybase,y_stride,pose,y);
        // Soft subtle drop shadow (+4, +4): 25% darkening for crisp contrast
        if(y>=y0+4u && y<y0+4u+h) {
            const uint8_t *sr=wide_mask+((y-(y0+4u))/scale)*CAPS_STRIDE;
            for(unsigned x=0;x<CAPS_W;x++)
                if(sr[x>>3] & (1u<<(x&7u)))
                    for(unsigned s=0;s<scale;s++) {
                        unsigned idx=x0+4u+x*scale+s;
                        PX(row,idx)=(uint8_t)((PX(row,idx)*3u)>>2);
                    }
        }
        // Soft semi-transparent pure white (75% opacity)
        if(y>=y0 && y<y0+h) {
            const uint8_t *sr=wide_mask+((y-y0)/scale)*CAPS_STRIDE;
            for(unsigned x=0;x<CAPS_W;x++)
                if(sr[x>>3] & (1u<<(x&7u)))
                    for(unsigned s=0;s<scale;s++) {
                        unsigned idx=x0+x*scale+s;
                        PX(row,idx)=(uint8_t)((PX(row,idx)+765u)>>2);
                    }
        }
    }
    if(y_cached) sync_band(ybase,y_stride,1,pose,y_min,y_max,1);
    return 1;
}

static int accepts(const S5PhotoPass *p) {
    return p && p->w==W && p->h==H && p->phys_h==H && p->raw_h==H &&
           p->y_va && p->c_va && p->y_stride>=W && p->c_stride>=W &&
           p->y_stride<=8192 && p->c_stride<=8192 &&
           !p->extended_geometry && !p->is_est && !p->decimated &&
           (p->action==S5_PHOTO_ACT_BAKE_FULL || p->action==S5_PHOTO_ACT_BAKE_REMAINDER);
}
static void process(void *ctx,S5PhotoPass *p) {
    (void)ctx;
    int mode=style;
    if(!mode || (!HAS_MARK && mode==MODE_PURE_WHITE_SIG) || !accepts(p)) return;
    uint8_t digits[10];
    int show=date_enabled && read_date((const volatile uint8_t *)(uintptr_t)0x08AA047Au,digits);
    const uint8_t *dptr=show ? digits : NULL;
    int pose=orientation();
    int did=0;
    if(mode<=MODE_CINEMA || mode==MODE_MIST || mode==MODE_GRAPHITE) {
        uint8_t bg, hairline;
        frame_cfg(mode,&bg,&hairline);
        plane(pose,(uint8_t *)(uintptr_t)p->y_va,p->y_stride,1,p->y_cached,0,
              mode,bg,hairline,model,dptr);
        plane(pose,(uint8_t *)(uintptr_t)p->c_va,p->c_stride,p->is_nv16?1:2,p->c_cached,1,
              mode,0,0,0,NULL);
        did=1;
        p->touched_partial=0;
    } else if(mode==MODE_INIMAGE_SIG) {
        did=process_inimage_sig(pose,(uint8_t *)(uintptr_t)p->y_va,p->y_stride,p->y_cached,model,dptr);
        if(did) p->touched_partial=1;
    } else if(mode==MODE_FILM_DATE) {
        did=process_film_date(pose,(uint8_t *)(uintptr_t)p->y_va,p->y_stride,p->y_cached,
                              (uint8_t *)(uintptr_t)p->c_va,p->c_stride,p->c_cached,
                              p->is_nv16?1u:2u,model,dptr);
        if(did) p->touched_partial=1;
    } else if(mode==MODE_PURE_WHITE_SIG) {
        did=process_pure_white_sig(pose,(uint8_t *)(uintptr_t)p->y_va,p->y_stride,p->y_cached);
        if(did) p->touched_partial=1;
    }
    if(did) p->modified=1;
}
static int32_t get(void *p) { return *(int32_t *)p; }
static void set(void *p,int32_t value) {
    if(value<0 || value>(p==&style ? MODE_MAX : (p==&anchor || p==&dim)?2:1)) return;
    *(int32_t *)p=value;
    if(handle>=0) {
        if(p==&style) photo->set_active(handle,style!=0 && (HAS_MARK || style!=MODE_PURE_WHITE_SIG));
        photo->notify_cfg_changed(handle);
    }
}
static void stop(const S5PluginCtx *ctx,s5_deinit_reason_t reason) {
    (void)ctx;
    if(handle>=0 && reason==S5_DEINIT_UNLOAD) photo->unregister_effect(handle);
    handle=S5_PHOTO_INVALID_HANDLE;
}
static int start(const S5PluginCtx *ctx) {
    if(!ctx || !ctx->query_service || ctx->abi_major!=S5_PLUGIN_ABI_MAJOR) return -1;
    photo=ctx->query_service(S5_SVC_PHOTO,1);
    sys=ctx->query_service(S5_SVC_SYS,1);
    const S5UiSvc *ui=ctx->query_service(S5_SVC_UI,1);
    if(!photo || !sys || !ui || photo->struct_size<sizeof(*photo) ||
       sys->struct_size<sizeof(*sys) || ui->struct_size<sizeof(*ui) ||
       !sys->dcache_clean_inv || !sys->dcache_clean || !photo->register_effect ||
       !photo->set_active || !photo->unregister_effect || !photo->notify_cfg_changed ||
       !ui->add_l1_tab || !ui->register_item) return -2;
    style=0;model=1;date_enabled=1;follow=1;
    static const S5PhotoEffectSpec effect={
        .plugin_fourcc=LF_ID,.flags=S5_PHOTO_FLAG_NV12,.min_w=W,.min_h=H,.process=process
    };
    handle=photo->register_effect(&effect);
    if(handle<0) return -3;
    static const char *const choices[]={
        "关闭","白框","黑框",HAS_MARK?"签名白框":"细线白框","暗黑电影",HAS_MARK?"图内签名":"图内信息","胶片日期",HAS_MARK?"纯白签名":"关闭（无签名）","雾灰细框","石墨细框"
    };
    static const char *const pos[]={"居中","左下","右下"};
    static const char *const sizes[]={"原大","小","中"};
    static const S5UiItemSpec items[]={
        {.plugin_fourcc=LF_ID,.item_id=1,.kind=S5_UI_ENUM,.flags=S5_UI_FLAG_PERSIST,
         .label="相框 (24MP)",.enum_labels=choices,.enum_count=10,.ctx=&style,.get_val=get,.set_val=set},
        {.plugin_fourcc=LF_ID,.item_id=2,.kind=S5_UI_TOGGLE,.flags=S5_UI_FLAG_PERSIST,
         .label="LUMIX S5",.ctx=&model,.get_val=get,.set_val=set},
        {.plugin_fourcc=LF_ID,.item_id=3,.kind=S5_UI_TOGGLE,.flags=S5_UI_FLAG_PERSIST,
         .label="拍摄日期",.ctx=&date_enabled,.get_val=get,.set_val=set},
        {.plugin_fourcc=LF_ID,.item_id=4,.kind=S5_UI_TOGGLE,.flags=S5_UI_FLAG_PERSIST,
         .label="水印随方向旋转",.ctx=&follow,.get_val=get,.set_val=set},
        {.plugin_fourcc=LF_ID,.item_id=5,.kind=S5_UI_ENUM,.flags=S5_UI_FLAG_PERSIST,
         .label="图内签名位置",.enum_labels=pos,.enum_count=3,.ctx=&anchor,.get_val=get,.set_val=set},
        {.plugin_fourcc=LF_ID,.item_id=6,.kind=S5_UI_ENUM,.flags=S5_UI_FLAG_PERSIST,
         .label="图内签名大小",.enum_labels=sizes,.enum_count=3,.ctx=&dim,.get_val=get,.set_val=set}
    };
    if(photo->set_active(handle,0)<0) goto fail;
    S5UiHandle tab=ui->add_l1_tab("直出水印",LF_ID);
    if(tab<0) goto fail;
    for(unsigned i=0;i<6;i++) if(ui->register_item(tab,&items[i])<0) goto fail;
    return 0;
fail:
    stop(ctx,S5_DEINIT_UNLOAD);
    return -4;
}
static const S5PluginDesc desc={
    .magic=S5_PLUGIN_DESC_MAGIC,.abi_major=S5_PLUGIN_ABI_MAJOR,.name="lumifrm",
    .on_register=start,.on_deinit=stop
};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void) {return &desc;}
