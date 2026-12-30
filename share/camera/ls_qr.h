/* SPDX-License-Identifier: MIT
 * Fixed-size Wi-Fi QR for LUMIX-S5 and SHARE-S5 SSIDs only. Version 3,
 * error correction M, byte mode, one 44+26 codeword block. No allocation.
 * Render black on opaque white with FOUR extra white modules on each edge.
 * The matrix represents credentials: clear it on close, switch or error. */
#ifndef LS_QR_H
#define LS_QR_H
#include <stdint.h>
#define LS_QR_SIDE 29u
static uint32_t lsqr_rows[LS_QR_SIDE];

static void lsqr_erase(void *p,unsigned n){
    volatile uint8_t *v=(volatile uint8_t *)p;
    while(n--)*v++=0;
}
static void ls_qr_clear(void){lsqr_erase(lsqr_rows,sizeof(lsqr_rows));}
static inline int ls_qr_get(unsigned x,unsigned y){
    return x<LS_QR_SIDE&&y<LS_QR_SIDE&&((lsqr_rows[y]>>x)&1u);
}
static void lsqr_put(unsigned x,unsigned y,unsigned v){
    if(v&1u)lsqr_rows[y]|=1u<<x;
}
static unsigned lsqr_mul(unsigned a,unsigned b){
    unsigned z=0;
    while(b){if(b&1u)z^=a;b>>=1;a<<=1;if(a&256u)a^=0x11du;}
    return z;
}
static void lsqr_ecc(uint8_t *words){
    /* Generator over GF(256) with roots 1,2,...,alpha^25. */
    uint8_t coef[26]={0};coef[25]=1;
    unsigned root=1;
    for(unsigned i=0;i<26;i++){
        for(unsigned j=0;j<26;j++)
            coef[j]=(uint8_t)(lsqr_mul(coef[j],root)^(j<25?coef[j+1]:0));
        root=lsqr_mul(root,2);
    }
    uint8_t *r=words+44;
    for(unsigned i=0;i<44;i++){
        unsigned first=words[i]^r[0];
        for(unsigned j=0;j<26;j++)
            r[j]=(uint8_t)(lsqr_mul(coef[j],first)^(j<25?r[j+1]:0));
    }
}
static int lsqr_fixed(unsigned x,unsigned y){
    return x==6||y==6||(x<9&&(y<9||y>=21))||(y<9&&x>=21)||
           (x>=20&&x<=24&&y>=20&&y<=24);
}
static void lsqr_base(unsigned mask){
    ls_qr_clear();
    for(unsigned i=0;i<7;i++)for(unsigned j=0;j<7;j++){
        if(i==0||j==0||i==6||j==6||(i>=2&&i<=4&&j>=2&&j<=4)){
            lsqr_put(i,j,1);lsqr_put(22+i,j,1);lsqr_put(i,22+j,1);
        }
    }
    for(unsigned i=8;i<=20;i+=2){lsqr_put(i,6,1);lsqr_put(6,i,1);}
    for(unsigned i=20;i<=24;i++)for(unsigned j=20;j<=24;j++)
        if(i==20||j==20||i==24||j==24||(i==22&&j==22))lsqr_put(i,j,1);
    unsigned fmt=mask<<10;
    for(int i=14;i>=10;i--)if(fmt&(1u<<i))fmt^=0x537u<<(i-10);
    fmt=(fmt|(mask<<10))^0x5412u;
    for(unsigned i=0;i<15;i++){
        unsigned v=fmt>>i;
        if(i<8)lsqr_put(8,i<6?i:i+1,v);
        else lsqr_put(i==8?7:14-i,8,v);
        if(i<8)lsqr_put(28-i,8,v);
        else lsqr_put(8,14+i,v);
    }
    lsqr_put(8,21,1);
}
static unsigned lsqr_mask(unsigned mask,unsigned x,unsigned y){
    switch(mask){
    case 0:return !((x+y)&1u);
    case 1:return !(y&1u);
    case 2:return !(x%3u);
    case 3:return !((x+y)%3u);
    case 4:return !(((y>>1)+x/3u)&1u);
    case 5:return !(x*y%2u+x*y%3u);
    case 6:return !((x*y%2u+x*y%3u)&1u);
    default:return !(((x+y)%2u+x*y%3u)&1u);
    }
}
static void lsqr_draw(unsigned mask,const uint8_t *w){
    lsqr_base(mask);
    unsigned bit=0,up=1;
    for(int right=28;right>0;right-=2){
        if(right==6)--right;
        for(unsigned y0=0;y0<29;y0++)for(unsigned j=0;j<2;j++){
            unsigned y=up?28-y0:y0,x=(unsigned)right-j;
            if(lsqr_fixed(x,y))continue;
            unsigned b=bit<560u?(w[bit>>3]>>(7u-(bit&7u)))&1u:0;
            lsqr_put(x,y,b^lsqr_mask(mask,x,y));bit++;
        }
        up^=1u;
    }
}
static unsigned lsqr_cost(void){
    unsigned penalty=0,dark=0;
    for(unsigned axis=0;axis<2;axis++)for(unsigned i=0;i<29;i++){
        unsigned run=0,v=0;
        for(unsigned j=0;j<29;j++){
            unsigned b=(unsigned)(axis?ls_qr_get(i,j):ls_qr_get(j,i));
            run=((v&1u)==b)?run+1u:1u;
            if(run>=5)penalty+=run==5?3u:1u;
            v=((v<<1)|b)&0x7ffu;
            if(j>=10&&(v==0x05du||v==0x5d0u))penalty+=40;
            if(axis)continue;
            dark+=b;
            if(i&&j&&((v&3u)==3u*b)&&((lsqr_rows[i-1]>>(j-1))&3u)==3u*b)penalty+=3;
        }
    }
    int diff=(int)dark*20-8410;
    return penalty+(unsigned)(diff<0?-diff:diff)/841u*10u;
}
static int ls_qr_make(const char ssid[16],const char psk[12]){
    ls_qr_clear();
    if(!ssid||!psk)return 0;
    const char *prefix=ssid[0]=='S'?"SHARE-S5-":"LUMIX-S5-";
    for(unsigned i=0;i<9;i++)if(ssid[i]!=prefix[i])return 0;
    for(unsigned i=9;i<13;i++)
        if(!((ssid[i]>='0'&&ssid[i]<='9')||(ssid[i]>='A'&&ssid[i]<='F')))return 0;
    for(unsigned i=0;i<8;i++)if(psk[i]<'0'||psk[i]>'9')return 0;
    if(ssid[13]||psk[8])return 0;
    /* 4 mode bits, 8 length bits, 39 bytes, four terminator bits and
     * three pad bytes. Construct in place without a second plaintext. */
    uint8_t w[70]={0x42,0x70};
    for(unsigned i=0;i<39;i++){
        unsigned c=(unsigned)(i<13?"WIFI:T:WPA;S:"[i]:i<26?ssid[i-13]:
                  i<29?";P:"[i-26]:i<37?psk[i-29]:';');
        w[i+1]|=(uint8_t)(c>>4);w[i+2]=(uint8_t)(c<<4);
    }
    w[41]=0xec;w[42]=0x11;w[43]=0xec;
    lsqr_ecc(w);
    unsigned cost=~0u,best=0;
    for(unsigned m=0;m<8;m++){
        lsqr_draw(m,w);
        unsigned c=lsqr_cost();
        if(c<cost){best=m;cost=c;}
    }
    if(best!=7)lsqr_draw(best,w);
    lsqr_erase(w,sizeof(w));
    return 1;
}
#endif
