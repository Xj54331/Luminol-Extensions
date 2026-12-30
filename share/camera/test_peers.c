/* SPDX-License-Identifier: GPL-3.0-only
 * Offline, synthetic responses only. cc -std=c11 -O1 -UNDEBUG test_peers.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "peers.h"
#define AP(x) (0x0036a8c0u|((unsigned)(x)<<24))
#define DEVICE 0x1234abcdu
static unsigned char d[1200];
static unsigned pos;
static LsPeers list;
static const char service[]="\012_lyra-mdns\004_udp\005local";
static void byte(unsigned n){assert(pos<sizeof(d));d[pos++]=(unsigned char)n;}
static void bytes(const void *src,unsigned n){assert(pos+n<=sizeof(d));memcpy(d+pos,src,n);pos+=n;}
static void word(unsigned n){byte(n>>8);byte(n);}
static void number(unsigned n){word(n>>16);word(n);}
static void owner(unsigned id){
    char s[9];
    assert(snprintf(s,sizeof(s),"%08x",id)==8);byte(8);bytes(s,8);bytes(service,sizeof(service));
}
static void begin(void){memset(d,0,sizeof(d));pos=12;d[2]=0x84;}
static void txt(unsigned id,unsigned ttl,int on,int hidden,const char *name,unsigned port){
    static const char abc[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned char raw[184]={0,(unsigned char)(hidden?8:0),1,(unsigned char)(id>>24),(unsigned char)(id>>16),
        (unsigned char)(id>>8),(unsigned char)id,1,1,(unsigned char)(on?128:0),10,3,1,
        (unsigned char)(port>>8),(unsigned char)port};
    unsigned size=15;
    if(name){
        unsigned len=(unsigned)strlen(name);
        assert(size+len+2<sizeof(raw));
        raw[size++]=2;raw[size++]=(unsigned char)len;memcpy(raw+size,name,len);size+=len;
    }
    ++d[7];owner(id);word(16);word(0x8001);number(ttl);
    unsigned at=pos;
    word(0);byte(14);bytes("mediumType=256",14);
    byte(8+4*((size+2)/3));bytes("appdata=",8);
    for(unsigned i=0;i<size;i+=3){
        unsigned a=raw[i],b=i+1<size?raw[i+1]:0,c=i+2<size?raw[i+2]:0;
        byte(abc[a>>2]);byte(abc[((a&3)<<4)|(b>>4)]);
        byte(i+1<size?abc[((b&15)<<2)|(c>>6)]:'=');byte(i+2<size?abc[c&63]:'=');
    }
    d[at]=(unsigned char)((pos-at-2)>>8);d[at+1]=(unsigned char)(pos-at-2);
}
static void goodbye(unsigned id,int type){
    ++d[7];
    if(type==12)bytes(service,sizeof(service));else owner(id);
    word((unsigned)type);word(1);number(0);
    if(type==12){word(9+sizeof(service));owner(id);}else word(0);
}
static int send_at(unsigned tail,unsigned now){return ls_peers_update(&list,AP(tail),d,pos,now);}
static void label(const char *name,int hidden,const char *expected){
    begin();txt(DEVICE,120,1,hidden,name,4567);
    assert(send_at(2,5)==2&&list.count==1);
    assert(!strcmp(list.items[0].label,expected));
    assert(list.items[0].ttl_ms==50000u&&list.items[0].ep.instance==DEVICE);
}
static void labels(void){
    ls_peers_clear(&list);
    label("小米测试手机",0,"小米测试手机");
    label("Test Phone 01",0,"Test Phone 01");
    label("小米手机天地甲乙丙",0,"小米手机天地甲乙");
    label("小米 13",1,"#ABCD");
    label(NULL,0,"#ABCD");
    label("   Ab\r\n  C\t  ",0,"Ab C");
    label("A\xe2\x80\xae" "B\x1b",0,"A B");
    label("\xc0\x80",0,"#ABCD");
    label("Hi\xef\xa0",0,"#ABCD");
    label("\xed\xa0\x80",0,"#ABCD");
    label("\xf4\x90\x80\x80",0,"#ABCD");
    label("ABCDEFGHIJKLM\x80",0,"#ABCD");
    label("😀手机📱",0,"手机");
    label("...% --_",0,"#ABCD");
    begin();txt(DEVICE,30,1,0,"Name",4567);txt(DEVICE,3,1,1,"Name",4567);
    assert(send_at(2,6)==2&&!strcmp(list.items[0].label,"#ABCD")&&list.items[0].ttl_ms==3000u);
    puts("PASS visible UTF-8, width limit, bad encodings, control filtering, hidden label fallback");
}
static void candidates(void){
    ls_peers_clear(&list);
    begin();txt(DEVICE,1,1,0,"Same",4567);
    assert(send_at(31,0)==2);ls_peers_clear(&list);
    assert(!send_at(1,0)&&!send_at(32,0)&&!ls_peers_update(&list,AP(2)^1u,d,pos,0));
    assert(send_at(2,0xfffffff0u)==2&&send_at(3,0xfffffff1u)==2&&list.count==2);
    assert(!ls_peers_prune(&list,983)&&ls_peers_prune(&list,984)==1);
    assert(list.count==1&&list.items[0].ip==AP(3));
    assert(ls_peers_prune(&list,985)==1&&!list.count);
    begin();txt(DEVICE,120,1,0,"Same",4567);
    for(unsigned j=0;j<LS_PEER_MAX;j++)assert(send_at(2+j,j)==2);
    assert(list.count==LS_PEER_MAX&&send_at(30,7)==3);
    begin();txt(DEVICE+1,120,1,0,"New",4568);
    assert(send_at(2,8)==2&&list.count==LS_PEER_MAX);
    assert(list.items[0].ep.instance==DEVICE+1&&list.items[0].ep.port==4568);
    assert(list.items[0].seen_ms==8&&!strcmp(list.items[0].label,"New"));
    assert(ls_peers_prune(&list,50007)==LS_PEER_MAX-1&&list.items[0].ip==AP(2));
    assert(ls_peers_prune(&list,50008)==1&&!list.count);
    puts("PASS AP scope, same-name phones, stable dedup, capacity, changes, TTL and timer wrap");
}
static void withdrawals(void){
    int kinds[]={12,16,33,0};
    for(unsigned i=0;i<4;i++){
        int kind=kinds[i];
        ls_peers_clear(&list);
        begin();txt(DEVICE,120,1,0,"One",4567);
        assert(send_at(2,0)==2&&send_at(3,0)==2);
        begin();if(kind)goodbye(DEVICE+1,kind);else txt(DEVICE+1,20,0,0,"One",4567);
        assert(send_at(2,1)!=2&&list.count==2);
        begin();if(kind)goodbye(DEVICE,kind);else txt(DEVICE,20,0,0,"One",4567);
        assert(send_at(2,2)==1&&list.count==1&&list.items[0].ip==AP(3));
        assert(send_at(2,3)!=2&&list.count==1);
        begin();txt(DEVICE,120,1,0,"One",4567);
        if(kind)goodbye(DEVICE,kind);else txt(DEVICE,20,0,0,"One",4567);
        assert(send_at(3,4)==1&&!list.count);
    }
    puts("PASS exact TXT, PTR, SRV and share-off withdrawals by IP and instance, including mixed packets");
}
static void malformed(void){
    ls_peers_clear(&list);
    begin();txt(DEVICE,10,1,0,"Good",4567);
    for(unsigned i=0;i<pos;i++)assert(!ls_peers_update(&list,AP(2),d,i,0)&&!list.count);
    assert(send_at(2,0)==2);
    txt(DEVICE,10,1,0,"Bad",4568);
    assert(!send_at(2,1)&&list.count==1&&!strcmp(list.items[0].label,"Good"));
    begin();txt(DEVICE,10,1,0,"Bad",5353);
    assert(!send_at(3,2)&&list.count==1);
    begin();txt(DEVICE,10,1,0,"Bad",4568);byte(0);
    assert(!send_at(3,3)&&list.count==1);
    ls_peers_clear(&list);
    assert(!list.count&&!list.items[0].ip&&!list.items[0].label[0]);
    puts("PASS truncations, tuple conflict, reserved port, trailing bytes, clear");
}
int main(void){labels();candidates();withdrawals();malformed();return 0;}
