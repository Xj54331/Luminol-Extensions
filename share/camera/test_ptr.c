#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "lyra_ptr.h"
static unsigned char packet[1024], query[64];
static const char service[]="\012_Lyra-mDNS\004_udp\005LoCal";
static unsigned p;
static void put(unsigned byte){packet[p++]=(unsigned char)byte;}
static void bytes(const char *s,unsigned n){memcpy(packet+p,s,n);p+=n;}
static void name(int comp){
    if(comp){put(192);put(12);}else bytes(service,sizeof(service));
}
static void begin(void){
    memset(packet,0,sizeof(packet)); packet[2]=0x84; packet[5]=1;
    p=12;name(0);put(0);put(12);put(0);put(1);
}
static void ptr(const char *hex,unsigned ttl,int comp){
    packet[7]++;
    name(comp);
    put(0);put(12);put(0);put(1);
    put(0);put(0);put(0);put(ttl);
    put(0);put(comp?11:32);
    put(8);bytes(hex,8);name(comp);
}
static void txt(const char *hex){
    packet[7]++;
    put(8);bytes(hex,8);name(1);
    put(0);put(16);put(128);put(1);
    put(0);put(0);put(0);put(60);
    put(0);put(3);put(2);bytes("x=",2);
}
static unsigned result(void){return lyra_txt_query(packet,p,query,sizeof(query));}
static void good(const char *hex){
    assert(result()==48);
    assert(!memcmp(query,"\0\0\0\0\0\1\0\0\0\0\0\0\010",13));
    assert(!memcmp(query+13,hex,8));
    assert(!memcmp(query+21,service,23));
    assert(!memcmp(query+44,"\0\020\200\1",4));
    assert(!lyra_parse(query,48));
    for(unsigned n=0;n<p;n++)assert(!lyra_txt_query(packet,n,query,48));
}
int main(void){
    const char *id="ABcD9876";
    begin();ptr(id,60,0);good(id);
    begin();ptr(id,60,1);good(id);
    assert(!lyra_txt_query(packet,p,query,47));
    assert(!lyra_txt_query(NULL,p,query,48));
    assert(!lyra_txt_query(packet,p,NULL,48));
    packet[7]=0;packet[11]=1;good(id);
    packet[2]|=2;assert(!result());
    begin();ptr(id,0,1);assert(!result());
    begin();ptr(id,1,1);ptr(id,0,1);assert(!result());
    begin();ptr("1234567Z",60,0);assert(!result());
    begin();ptr(id,60,1);txt("abcd9876");assert(!result());
    begin();txt("abcd9876");ptr(id,60,1);assert(!result());
    begin();txt("abcd9876");ptr("11111111",60,1);good("11111111");
    begin();txt("abcd9876");for(unsigned i=0;i<9;i++)ptr(id,60,1);
    ptr("88888888",60,1);good("88888888");
    begin();ptr(id,60,1);packet[p-1]=(unsigned char)(p-2);assert(!result());
    begin();ptr(id,60,1);packet[p-1]=255;assert(!result());
    begin();ptr(id,60,1);packet[p-12]++;put(0);assert(!result());
    begin();ptr(id,60,1);packet[p-12]--;assert(!result());
    begin();ptr(id,60,1);packet[p-17]=128;assert(!result());
    begin();ptr(id,60,1);packet[14]='x';assert(!result());
    begin();ptr(id,60,1);packet[7]++;assert(!result());
    begin();ptr(id,60,1);put(0);assert(!result());
    begin();ptr(id,60,1);packet[7]=0;packet[9]=1;assert(!result());
    begin();ptr(id,60,1);txt("88888888");packet[p-3]=255;assert(!result());
    begin();ptr(id,60,1);
    for(unsigned i=0;i<p;i++){
        unsigned char c=packet[i];
        for(unsigned j=0;j<256;j++){
            packet[i]=(unsigned char)j;
            unsigned n=result();
            assert(!n||n==48);
        }
        packet[i]=c;
    }
    printf("PASS Lyra PTR to TXT QU: raw, compressed, order, TTL, malformed, truncation, %u mutations\n",256*p);
}
