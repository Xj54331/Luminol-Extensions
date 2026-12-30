/* SPDX-License-Identifier: GPL-3.0-only
 * Experimental, read-only DCF number suggestion for the S5 playback UI.
 * Never identifies the card, never authorizes file access or a transfer.
 * Inputs are two already-approved S5 OSD surfaces, uint32_t 0xRRGGBBAA
 * (little-endian A,B,G,R), not arbitrary pointers obtained from firmware.
 * Run once before painting the popup, from a deferred foreground job. */
#ifndef LUMISHARE_OSD_DCF_H
#define LUMISHARE_OSD_DCF_H
#include <stdint.h>
#include "s5_devlink.h"

enum { LSOD_W=S5_OSD_FB_WIDTH, LSOD_H=S5_OSD_FB_HEIGHT, LSOD_S=S5_OSD_FB_STRIDE,
       LSOD_MAX_H=40, LSOD_MAX_W=29, LSOD_BAND=LSOD_H/4, LSOD_LEFT=LSOD_W/2 };
_Static_assert(LSOD_W==960&&LSOD_H==640&&LSOD_S==1024,"S5 rear LCD only");
typedef struct { unsigned w,h; uint32_t rows[LSOD_MAX_H]; } LsOdGlyph;

static inline int lsod_white(uint32_t p){
    return (p&0x80808080u)==0x80808080u;
}
static inline unsigned lsod_scale(unsigned n,unsigned pc){return (n*pc+50)/100;}
static inline uint32_t lsod_mask(unsigned n){return (1u<<n)-1u;}
/* How many rows of a relative rectangle contain a stroke? */
static unsigned lsod_ink(const LsOdGlyph *g,unsigned l,unsigned r,unsigned t,unsigned b){
    uint32_t mask=lsod_mask(lsod_scale(g->w,r))^lsod_mask(lsod_scale(g->w,l));
    unsigned a=lsod_scale(g->h,t),z=lsod_scale(g->h,b),count=0;
    for(unsigned i=a;i<z;i++)count+=!!(g->rows[i]&mask);
    return count;
}
/* Require an unbroken horizontal stroke through the indicated columns. */
static int lsod_bar(const LsOdGlyph *g,unsigned l,unsigned r,unsigned t,unsigned b){
    uint32_t mask=lsod_mask(lsod_scale(g->w,r))^lsod_mask(lsod_scale(g->w,l));
    unsigned a=lsod_scale(g->h,t),z=lsod_scale(g->h,b);
    for(unsigned i=a;i<z;i++)if((g->rows[i]&mask)==mask)return 1;
    return 0;
}
/* Mark exterior background from four edges. A digit has at most two enclosed
 * counters. Two bounded forward/back passes cover the expected convex strokes. */
static int lsod_digit(const LsOdGlyph *g){
    unsigned w=g->w,h=g->h;
    if(w<3||w>LSOD_MAX_W||h<12||h>LSOD_MAX_H||w>h||w*6<h)return -1;
    uint32_t outside[LSOD_MAX_H],mask=lsod_mask(w),edges=1u|(1u<<(w-1));
    uint32_t stem=mask;unsigned density=0;
    for(unsigned y=0;y<h;y++){
        uint32_t row=g->rows[y];
        if(!row)return -1;
        if(y>=h/10&&y<h-h/5)stem&=row;
        for(uint32_t t=row;t;t&=t-1u)density++;
        outside[y]=~row&((y==0||y==h-1)?mask:edges);
    }
    if(density*100u<w*h*12u||density*100u>w*h*74u)return -1;
    for(unsigned pass=0;pass<4;pass++){
        uint32_t last=0;
        for(unsigned j=0;j<h;j++){
            unsigned y=(pass&1u)?h-1-j:j;
            uint32_t dark=mask&~g->rows[y],a=(outside[y]|last)&dark;
            for(;;){
                uint32_t b=(a|(a<<1)|(a>>1))&dark;
                if(a==b)break;
                a=b;
            }
            outside[y]=last=a;
        }
    }
    unsigned holes=0,begin=0,end=0,first_end=0,second_begin=0,in=0;
    for(unsigned y=0;y<h;y++){
        uint32_t hole=mask&~(g->rows[y]|outside[y]);
        if(!hole){in=0;continue;}
        if(!in){
            if(++holes>2)return -1;
            if(holes==1)begin=y;
            else second_begin=y;
            in=1;
        }
        end=y+1;
        if(holes==1)first_end=end;
    }
    int top=lsod_bar(g,33,67,0,20),bottom=lsod_bar(g,33,67,80,100);
    int mid=lsod_bar(g,35,65,28,72);
    int ul=lsod_ink(g,0,32,20,38)>0,ur=lsod_ink(g,68,100,20,38)>0;
    int ll=lsod_ink(g,0,32,62,80)>0,lr=lsod_ink(g,68,100,62,80)>0;
    if(holes==2){
        if(!top||!bottom||!mid||!ul||!ur||!ll||!lr||
           begin*3>=h||first_end*100>h*62||second_begin*100<h*38||
           end*3<=h*2||first_end-begin<2||end-second_begin<2)return -1;
        return 8;
    }
    if(!bottom&&stem&&lsod_bar(g,20,80,54,80)&&lr&&w*5>=2*h&&
       !lsod_ink(g,0,24,0,25)&&lsod_ink(g,60,100,83,100)&&
       !lsod_ink(g,0,30,82,100))return 4;
    if(holes==1){
        if(!top||!bottom||end-begin<2)return -1;
        if((end-begin)*2>=h&&begin*3<h&&end*3>2*h&&ul&&ur&&ll&&lr&&!mid&&!lsod_ink(g,37,63,38,62))return 0;
        if(!mid)return -1;
        if(begin*100>=h*34&&end*3>h*2&&ul&&ll&&lr&&lsod_ink(g,0,28,28,43)&&!lsod_ink(g,74,100,28,38))return 6;
        if(end*100<=h*66&&begin*3<h&&ur&&ul&&lr&&lsod_ink(g,72,100,57,72)&&!lsod_ink(g,0,26,62,72)&&!lsod_bar(g,10,90,58,75))return 9;
        return -1;
    }
    if(stem&&w*4<=3*h&&!lsod_bar(g,10,90,35,72)&&
       lsod_ink(g,0,33,0,35)&&!lsod_ink(g,0,20,39,75)){
        unsigned changes=0;
        for(unsigned y=lsod_scale(h,40);y<lsod_scale(h,75);y++)changes+=g->rows[y]!=g->rows[h/2];
        if(changes<=1){
            for(unsigned y=lsod_scale(h,72);y<h;y++){
                uint32_t r=g->rows[y];
                while(!(r&1u))r>>=1;
                if(r&(r+1u))return -1;
            }
            return 1;
        }
    }
    if(!bottom&&lsod_bar(g,0,95,0,15)&&ur&&!lr&&lsod_ink(g,0,55,72,100))return 7;
    if(!top||!bottom||w*7<3*h)return -1;
    if(ur&&ll&&!lsod_ink(g,70,100,70,81)&&lsod_bar(g,15,85,80,100)&&lsod_ink(g,25,75,40,69))return 2;
    if(ul&&lr&&!lsod_ink(g,70,100,16,32)&&mid&&lsod_bar(g,23,80,0,20))return 5;
    if(ur&&lr&&mid&&lsod_ink(g,76,100,23,34)&&lsod_ink(g,81,100,64,73)&&
       !lsod_ink(g,0,18,30,69)){
        for(unsigned y=lsod_scale(h,59);y<lsod_scale(h,69);y++)
            if(g->rows[y]&(1u<<(w-1)))return 3;
    }
    return -1;
}

/* One projected glyph on either side of the dash. Bounds are inclusive in
 * the framebuffer and no spare stride pixels are sampled. */
typedef struct { int x,step,top,bot,height,base,gap; } LsOdCursor;
static int lsod_char(const volatile uint32_t *fb,LsOdCursor *c){
    LsOdGlyph g;
    unsigned width=0,spaces=0;int y0=c->bot,y1=c->top;
    int start=0;
    for(int x=c->x;x>=LSOD_LEFT&&x<LSOD_W;x+=c->step){
        int a=c->bot,b=c->top;
        for(int y=c->top;y<=c->bot;y++){
            if(lsod_white(fb[y*LSOD_S+x])){if(a>y)a=y;b=y;}
        }
        if(a>b){
            if(width)break;
            if(++spaces>(unsigned)c->gap)return -1;
            continue;
        }
        if(!spaces||++width>LSOD_MAX_W)return -1;
        if(width==1)start=x;
        if(y0>a)y0=a;
        if(y1<b)y1=b;
    }
    if(!width)return -1;
    int h=y1-y0+1;
    if(h<12||h>LSOD_MAX_H||(c->height&&(y1<c->base-2||y1>c->base+2||
        h<c->height-3||h>c->height+3)))return -1;
    c->x=start+c->step*(int)width;
    int left=c->step>0?start:start-(int)width+1;
    if(!c->height){c->base=y1;c->height=h;}
    g.w=width;g.h=(unsigned)h;
    for(int y=0;y<h;y++){
        uint32_t row=0;
        for(unsigned i=0;i<width;i++)if(lsod_white(fb[(y0+y)*LSOD_S+left+i]))row|=1u<<i;
        g.rows[y]=row;
    }
    return lsod_digit(&g);
}
static int lsod_space(const volatile uint32_t *fb,const LsOdCursor *c){
    for(int i=0;i<=c->height/2;i++){
        int x=c->x+i*c->step;
        if(x<LSOD_LEFT||x>=LSOD_W)return 0;
        for(int y=c->base-c->height+1;y<=c->base;y++)
            if(lsod_white(fb[y*LSOD_S+x]))return 0;
    }
    return 1;
}
static int lsod_read(const volatile uint32_t *fb,int x,int y,int width,int thick,
                     unsigned *folder,unsigned *number){
    int mid=y+thick/2,range=width*2+4;
    if(range>28)range=28;
    int lo=0;
    int hi=lo+LSOD_BAND-1;
    LsOdCursor c={x-1,-1,mid-range,mid+range,0,0,width*2+2};
    if(c.top<lo)c.top=lo;
    if(c.bot>hi)c.bot=hi;
    unsigned f=0,n=0;
    for(unsigned i=1;i<=100;i*=10){
        int d=lsod_char(fb,&c);
        if(d<0)return 0;
        f+=(unsigned)d*i;
        if(i==1){
            if(mid*100<(c.base-c.height+1)*100+32*c.height||
               mid*100>(c.base-c.height+1)*100+72*c.height)return 0;
            c.top=c.base-c.height-1;c.bot=c.base+2;c.gap=c.height/2+1;
            if(c.top<lo)c.top=lo;
            if(c.bot>hi)c.bot=hi;
        }
    }
    if(f<100||!lsod_space(fb,&c))return 0;
    c.x=x+width;c.step=1;
    for(unsigned i=0;i<4;i++){
        int d=lsod_char(fb,&c);if(d<0)return 0;
        n=n*10+(unsigned)d;
    }
    if(!n||!lsod_space(fb,&c))return 0;
    *folder=f;*number=n;return 1;
}
/* Reject solid segments within digits by checking blank pixels above and
 * below the dash. Limit work on noisy surfaces. All failures leave zeroes. */
static int ls_osd_dcf(const volatile uint32_t *fb,unsigned *folder,unsigned *number){
    if(!folder||!number)return 0;
    *folder=*number=0;
    if(!fb||folder==number)return 0;
    unsigned tries=0,f=0,n=0;
    /* S5 manual, playback information: DCF number at the upper right. */
    {
        int band=0;
        for(int y=band+1;y<band+LSOD_BAND-1;y++){
            const volatile uint32_t *row=fb+y*LSOD_S;
            for(int x=LSOD_LEFT+24;x<LSOD_W-32;x+=3){
                if(!lsod_white(row[x]))continue;
                int a=x,b=x;
                while(a>LSOD_LEFT&&lsod_white(row[a-1]))--a;
                while(b<LSOD_W-1&&lsod_white(row[b+1]))++b;
                x=b;
                int w=b-a+1;
                if(w<3||w>21||a<LSOD_LEFT+20||b>LSOD_W-24)continue;
                int ok=1;
                for(int i=a;i<=b;i++)if(lsod_white(row[i-LSOD_S])){ok=0;break;}
                if(!ok)continue;
                int thick=1;
                while(thick<=7&&y+thick<band+LSOD_BAND&&lsod_white(row[(a+b)/2+thick*LSOD_S]))thick++;
                if(thick>7||thick*2>w||y+thick>=band+LSOD_BAND)continue;
                for(int i=a;i<=b;i++)if(lsod_white(row[i+thick*LSOD_S])){ok=0;break;}
                if(!ok)continue;
                if(++tries>32)return 0;
                unsigned cf,cn;
                if(lsod_read(fb,a,y,w,thick,&cf,&cn)){
                    if(f)return 0;
                    f=cf;n=cn;
                }
            }
        }
    }
    *folder=f;*number=n;
    return f!=0;
}
static int ls_osd_pair(const volatile uint32_t *fb0,const volatile uint32_t *fb1,
                       unsigned *folder,unsigned *number){
    unsigned a,b,c,d;
    if(!folder||!number)return 0;
    *folder=*number=0;
    if(folder==number||fb0==fb1||!ls_osd_dcf(fb0,&a,&b)||
       !ls_osd_dcf(fb1,&c,&d)||a!=c||b!=d)return 0;
    *folder=a;*number=b;return 1;
}
#endif
