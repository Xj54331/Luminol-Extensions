/* SPDX-License-Identifier: MIT
 * Synthetic fixtures only. --batch (Lab) or --batch-share (standalone)
 * prints one 29x29 bit string per fixture
 * for off-line decoder interoperability tests. No radio, file or card I/O. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ls_qr.h"
static void cleared(void){
    for(unsigned y=0;y<29;y++)for(unsigned x=0;x<29;x++)assert(!ls_qr_get(x,y));
}
static void test_profile(const char *prefix,const char *other,int batch){
    char ssid[16];
    snprintf(ssid,sizeof(ssid),"%s0000",prefix);
    char key[12]="00000000";
    assert(ls_qr_make(ssid,key));
    assert(ls_qr_get(0,0)&&ls_qr_get(28,0)&&ls_qr_get(0,28)&&ls_qr_get(8,21));
    assert(!ls_qr_get(7,3)&&!ls_qr_get(3,7)&&!ls_qr_get(29,2)&&!ls_qr_get(~0u,9));
    ls_qr_clear();cleared();
    for(unsigned i=0;i<14;i++){
        char tmp=ssid[i];
        assert(ls_qr_make(ssid,key));ssid[i]=';';assert(!ls_qr_make(ssid,key));
        cleared();
        if(i<13){ssid[i]='\0';assert(!ls_qr_make(ssid,key));}
        if(i<5){ssid[i]=other[i];assert(!ls_qr_make(ssid,key));}
        if(i>=9&&i<13){
            ssid[i]='a';assert(!ls_qr_make(ssid,key));
            ssid[i]='G';assert(!ls_qr_make(ssid,key));
        }
        ssid[i]=tmp;
    }
    for(unsigned i=0;i<9;i++){
        char tmp=key[i];
        assert(ls_qr_make(ssid,key));key[i]='a';assert(!ls_qr_make(ssid,key));
        cleared();
        if(i<8){key[i]='\0';assert(!ls_qr_make(ssid,key));}
        key[i]=tmp;
    }
    assert(!ls_qr_make(NULL,key)&&!ls_qr_make(ssid,NULL));
    for(unsigned i=0;i<128;i++){
        snprintf(ssid,sizeof(ssid),"%s%04X",prefix,(i*997u)&0xffffu);
        snprintf(key,sizeof(key),"%08u",(i*1047293u)%100000000u);
        assert(ls_qr_make(ssid,key));
        if(batch){
            for(unsigned y=0;y<LS_QR_SIDE;y++)
                for(unsigned x=0;x<LS_QR_SIDE;x++)putchar('0'+ls_qr_get(x,y));
            putchar('\n');
        }
        ls_qr_clear();cleared();
    }
}
int main(int argc,char **argv){
    int lab=argc==2&&!strcmp(argv[1],"--batch");
    int share=argc==2&&!strcmp(argv[1],"--batch-share");
    test_profile("LUMIX-S5-","SHARE-S5-",lab);
    test_profile("SHARE-S5-","LUMIX-S5-",share);
    if(!lab&&!share)puts("PASS 256 synthetic QR matrices, bounds, invalid inputs and memory clearing");
    return 0;
}
