/* SPDX-License-Identifier: GPL-3.0-only
 * Artificial test surfaces, not samples of stock S5 glyphs. */
#include "osd_dcf.h"
#ifdef LS_OSD_ARM
int arm_osd(const volatile uint32_t *a,const volatile uint32_t *b,unsigned *f,unsigned *n){
    return ls_osd_pair(a,b,f,n);
}
#elif defined(LS_OSD_PROBE)
__declspec(dllexport) int probe(const volatile uint32_t *a,unsigned *f,unsigned *n){
    (void)ls_osd_pair;return ls_osd_dcf(a,f,n);
}
__declspec(dllexport) int glyph(uint32_t *data,unsigned w,unsigned h){
    LsOdGlyph g={.w=w,.h=h}; if(h>LSOD_MAX_H)return -1;
    for(unsigned i=0;i<h;i++)g.rows[i]=data[i];
    return lsod_digit(&g);
}
#else
#include <stdio.h>
#include <string.h>
#include <assert.h>
static const unsigned char symbols[][7]={
    {14,17,17,17,17,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14},{0,0,0,14,0,0,0}};
typedef uint32_t Page[LSOD_S*LSOD_H];
static Page a,b;
static void draw(uint32_t *fb,int x,int y,int k,const char *str,uint32_t color){
    for(;*str;str++,x+=k*6){
        int n=*str=='-'?10:*str-'0';
        for(int i=0;i<7*k;i++)for(int j=0;j<5*k;j++){
            int xx=x+j,yy=y+i;
            if(xx<0||xx>=LSOD_S||yy<0||yy>=LSOD_H)continue;
            if(symbols[n][i/k]&(16>>(j/k)))fb[yy*LSOD_S+xx]=color;
        }
    }
}
static void expect(char *s,int x,int y,int k,unsigned f,unsigned n){
    memset(a,0,sizeof(a));draw(a,x,y,k,s,0xffffffffu);
    unsigned ff=666,nn=777;
    int ok=ls_osd_dcf(a,&ff,&nn);
    if(ok!=!!f||f!=ff||n!=nn){
        fprintf(stderr,"bad read %s x%d y%d scale%d => %u-%04u expected %u-%04u\n",s,x,y,k,ff,nn,f,n);
        assert(0);
    }
}
int main(void){
    for(int k=2;k<=5;k++){
        for(int d=0;d<10;d++){
            LsOdGlyph g={.w=(unsigned)((d==1?3:5)*k),.h=(unsigned)(7*k)};
            for(unsigned y=0;y<g.h;y++)for(unsigned x=0;x<g.w;x++)
                if(symbols[d][y/k]&((d==1?8:16)>>(x/k)))g.rows[y]|=1u<<x;
            int guess=lsod_digit(&g);
            if(guess!=d){fprintf(stderr,"digit %d k %d -> %d\n",d,k,guess);return 1;}
        }
        expect("100-0123",522,5,k,100,123);expect("456-7890",682,59,k,456,7890);
        expect("111-1111",650,99,k,111,1111);expect("999-9999",636,57,k,999,9999);
        expect("100-0000",686,12,k,0,0);expect("099-0220",521,67,k,0,0);
        expect("1100-0123",545,15,k,0,0);expect("100-01234",545,15,k,0,0);
        expect("100-123",530,116,k,0,0);expect("100-0009",660,318,k,0,0);
        expect("100-0009",480-6*k,44,k,0,0);expect("100-0009",960-45*k,44,k,0,0);
    }
    expect("100-0123",730,25,3,100,123);
    unsigned f=0,n=0;
    memset(a,0,sizeof(a));memset(b,0,sizeof(b));
    assert(!ls_osd_pair(a,b,&f,&n));
    draw(a,600,10,3,"100-0123",0xffffffffu);
    assert(!ls_osd_pair(a,b,&f,&n));assert(!ls_osd_pair(a,a,&f,&n));
    draw(b,602,12,3,"100-0124",0xffffffffu);
    assert(!ls_osd_pair(a,b,&f,&n));
    memcpy(b,a,sizeof(a));assert(ls_osd_pair(a,b,&f,&n)&&f==100&&n==123);
    draw(b,715,91,2,"100-0123",0xffffffffu);
    assert(!ls_osd_pair(a,b,&f,&n)&&!f&&!n);
    memset(a,0,sizeof(a));draw(a,700,30,3,"100-0123",0xffffff00u);
    draw(a,600,85,3,"100-0123",0x00ffffffu);assert(!ls_osd_dcf(a,&f,&n));
    memset(a,255,sizeof(a));assert(!ls_osd_dcf(a,&f,&n));
    assert(!ls_osd_dcf(NULL,&f,&n)&&!ls_osd_pair(NULL,b,&f,&n));
    puts("PASS OSD synthetic: digits, scales, bands, extras, clipping, contrast, two-frame consistency");
    return 0;
}
#endif
