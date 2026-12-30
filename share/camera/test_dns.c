/* Synthetic fixture and mutation checks; cc -O1 -UNDEBUG test_dns.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "lyra.h"
static unsigned char data[512];
static unsigned name_at, rr_at, app_at, medium_at;
#define GOOD "AAABEjRWeAEBgAoDATcT"
static unsigned make(const char *b64, int compressed, unsigned ttl)
{
    static const char service[] = "\012_Lyra-mDNS\004_udp\005local\000";
    static const char instance[] = "\01012345678";
    static const char medium[] = "\017mediumType=256\000";
    unsigned n=12;
    memset(data,0,sizeof(data));
    data[2]=0x84;
    if (compressed) {
        data[5]=data[11]=1;
        memcpy(data+n,service,sizeof(service)-1); n+=sizeof(service)-1;
        data[n+1]=12; data[n+3]=1; n+=4;
    } else data[7]=1;
    name_at=n;
    memcpy(data+n,instance,9); n+=9;
    if (compressed) {
        data[n++]=192;
        data[n++]=12;
    } else {
        memcpy(data+n,service,sizeof(service)-1); n+=sizeof(service)-1;
    }
    rr_at=n;
    data[n+1]=16; data[n+2]=128; data[n+3]=1; data[n+7]=(unsigned char)ttl;
    n+=10;
    medium_at=n; memcpy(data+n,medium,sizeof(medium)-1); n+=sizeof(medium)-1;
    app_at=n;
    data[n++]=(unsigned char)(8+strlen(b64));
    memcpy(data+n,"AppData=",8); n+=8;
    memcpy(data+n,b64,strlen(b64)); n+=(unsigned)strlen(b64);
    data[rr_at+9]=(unsigned char)(n-rr_at-10);
    return n;
}
static void check(const char *b64, int expected)
{
    for (int compressed=0;compressed<2;++compressed) {
        unsigned n=make(b64,compressed,120);
        assert(lyra_parse(data,n)==expected);
        for (unsigned i=0;i<n;++i) assert(lyra_parse(data,i)==0);
    }
}
int main(void)
{
    assert(!lyra_parse(NULL,120));
    check(GOOD,2);
    check("AAABEjRWeAEBAAoDATcT",1); /* sharing off */
    check("AAABEjRWeAEBgAoDATcTAQGA",0); /* duplicate share */
    check("AAABEjRWeAEBgAoDATcTCgMBNxM=",0); /* duplicate port */
    check("AAABEjRWeAEBgA==",0); /* missing port */
    check("AAABEjRWeAEBgAoDADcT",0); /* missing port availability */
    check("AAABEjRWeAEBgAoDAQP/",0); /* 1023 */
    check("AAACEjRWeAEBgAoDATcT",0); /* tablet */
    check("AAcBEjRWeAAAAAAAAAABAYAKAwE3Ew==",2); /* flags */
    check("AAcBEjRWeAAAAAAAAAABAYAKAwE3Ew",2);
    check("AAcBEjRWeAAAAAAAAAABAYAKAwE3Ex==",0); /* nonzero pad bits */
    check("AAABEjRWeAEBgAoDATc=",0); /* truncated port */
    check("AAABEjRWeAEBgAoDATcTAgJBQg==",2); /* optional name */
    check(GOOD "?",0);
    unsigned n=make(GOOD,1,0);
    assert(lyra_parse(data,n)==1);
    assert(!lyra_parse(data,9001));
#define BAD(index,val) do{ n=make(GOOD,1,9); data[index]=(val); assert(!lyra_parse(data,n)); }while (0)
    BAD(rr_at+4,128); BAD(rr_at+9,255); BAD(rr_at+1,12); BAD(rr_at+3,2);
    BAD(name_at+1,'9'); BAD(name_at+10,255); BAD(name_at+10,name_at);
    BAD(2,0); BAD(2,0x86); BAD(3,1); BAD(11,2);
    BAD(medium_at+12,'9'); BAD(app_at,251); BAD(13,'x');
    n=make(GOOD,1,120);
    memcpy(data+n,data+medium_at,16); data[rr_at+9]+=16;
    assert(!lyra_parse(data,n+16));
    n=make(GOOD,1,120);
    for (unsigned i=0;i<n;++i) {
        unsigned char original=data[i];
        for (unsigned j=0;j<256;++j) {
            data[i]=(unsigned char)j;
            int state=lyra_parse(data,n);
            assert(state>=0 && state<=2);
        }
        data[i]=original;
    }
    printf("PASS Lyra DNS: plain, compressed, on/off, goodbye, invalid, truncations, %u byte mutations\n",n*256);
    return 0;
}
