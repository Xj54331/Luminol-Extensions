/* SPDX-License-Identifier: GPL-3.0-only
 * LumiShare DC-S5. Normal Lyra Express wire compatibility based on
 * anDrop 37d61f6 (C) 2026 anDrop contributors, Sources/lyra_express.py and lyra_receiver.py (GPL-3.0-only).
 * One camera-selected JPEG or an embedded test fixture. No networking, storage,
 * session keys or implicit approvals. Inputs are already authenticated proxy
 * plaintexts, including the 16-byte channel header. */
#ifndef LUMISHARE_EXPRESS_H
#define LUMISHARE_EXPRESS_H
#include <stdint.h>
#include "pb.h"
#include "sender.h"

#define EX_SAMPLE_SIZE 12246u
#define EX_SAMPLE_NAME "SAMPLE.JPG"
#define EX_APP_ID LS_CAMERA_APP
#define EX_LOCAL 0x170002u

static unsigned ex_u16(const uint8_t *p){
    return ((unsigned)p[0]<<8)|p[1];
}
static uint32_t ex_u32(const uint8_t *p){
    return ((uint32_t)ex_u16(p)<<16)|ex_u16(p+2);
}
static void ex_put16(uint8_t *p,unsigned x){
    p[0]=(uint8_t)(x>>8);p[1]=(uint8_t)x;
}
static void ex_put32(uint8_t *p,uint32_t x){
    ex_put16(p,x>>16);ex_put16(p+2,x);
}
static void ex_proxy_header(uint8_t *p,unsigned n,unsigned kind){
    p[0]=16;p[1]=0;p[2]=(uint8_t)kind;p[3]=16;ex_put16(p+4,n);
    for(unsigned i=6;i<16;i++)p[i]=0;
}
static int ex_proxy_valid(const uint8_t *p,unsigned n,unsigned kind){
    return p&&n>=16&&n<=65535&&p[0]==16&&p[2]==kind&&p[3]==16&&ex_u16(p+4)==n;
}
static unsigned ex_start(uint8_t *out,unsigned cap){
    if(!out||cap<16)return 0;
    Pb m={out+16,0,cap-16};
    if(!pb_num(&m,1,1)||!pb_num(&m,2,EX_LOCAL)||!pb_num(&m,3,128))return 0;
    ex_proxy_header(out,16+m.n,5);
    return 16+m.n;
}
static uint32_t ex_channel(const uint8_t *p,unsigned n){
    uint64_t ch=0,err=0;
    if(!ex_proxy_valid(p,n,6))return 0;
    if(pb_getnum(p+16,n-16,2,&ch)!=1||!ch||ch>UINT32_MAX||
       pb_getnum(p+16,n-16,3,&err)<0||err)return 0;
    return (uint32_t)ch;
}

/* Bound the number of TLVs, not the numeric range of their tags.
 * Unknown extensions are opaque; required fields still have exact types and
 * lengths. Error-detail helpers return zero on success, or a local H-code. */
typedef struct {const uint8_t *p;unsigned n,kind;} ExVal;
static unsigned ex_event_error(const uint8_t *p,unsigned n,unsigned branch,ExVal *v,unsigned fields){
    if(!ex_proxy_valid(p,n,1))return 60;
    p+=16;n-=16;
    if(n<12||p[4]!=0x82||ex_u16(p+6)!=n-4||ex_u16(p+8)||ex_u16(p+10)!=1)return 61;
    p+=12;n-=12;
    if(n<18||ex_u16(p)!=257||ex_u16(p+2)!=65535||ex_u32(p+4)!=n-8||
       ex_u16(p+8)!=branch||ex_u16(p+10)!=256||ex_u16(p+12)!=branch||
       ex_u32(p+14)!=n-18)return 62;
    p+=18;n-=18;
    for(unsigned i=0;i<fields;i++)v[i].p=0;
    uint16_t seen[64];
    unsigned used=0;
    while(n){
        if(n<8||used==64)return 62;
        unsigned kind=ex_u16(p),tag=ex_u16(p+2),sz=ex_u32(p+4);
        p+=8;n-=8;
        if(sz>n)return 62;
        for(unsigned i=0;i<used;i++)if(seen[i]==tag)return 62;
        seen[used++]=(uint16_t)tag;
        if(tag<fields){v[tag].p=p;v[tag].kind=kind;v[tag].n=sz;}
        p+=sz;n-=sz;
    }
    return 0;
}
static int ex_event(const uint8_t *p,unsigned n,unsigned branch,ExVal *v,unsigned fields){
    return !ex_event_error(p,n,branch,v,fields);
}
static inline int ex_number(const ExVal *v,uint32_t value){
    return v->p&&v->kind==3&&v->n==4&&ex_u32(v->p)==value;
}
static unsigned ex_hello_error(const uint8_t *p,unsigned n,uint16_t *port,uint8_t *lanes,uint8_t *key16){
    ExVal v[6];
    if(key16)for(unsigned i=0;i<16;i++)key16[i]=0;
    if(!port||!lanes)return 62;
    *port=0;*lanes=0;
    unsigned err=ex_event_error(p,n,1,v,6);
    if(err)return err;
    if(!v[3].p||v[3].kind!=3||v[3].n!=4)return 63;
    unsigned num=ex_u32(v[3].p);
    if(num<1024||num>65535)return 63;
    if(!v[4].p||v[4].kind!=5||v[4].n!=16)return 64;
    if(!v[5].p||v[5].kind!=1||v[5].n!=1||!v[5].p[0]||v[5].p[0]>8)return 65;
    if(key16)for(unsigned i=0;i<16;i++)key16[i]=v[4].p[i];
    *port=(uint16_t)num;*lanes=v[5].p[0];
    return 0;
}
static inline int ex_stream_hello(const uint8_t *p,unsigned n,uint16_t *port,uint8_t *lanes,uint8_t *key16){
    return !ex_hello_error(p,n,port,lanes,key16);
}
static inline int ex_hello(const uint8_t *p,unsigned n,uint16_t *port,uint8_t *lanes){
    return ex_stream_hello(p,n,port,lanes,0);
}
static unsigned ex_task_len(const char *task){
    if(!task)return 0;
    unsigned i=0;
    while(i<20&&task[i]>='0'&&task[i]<='9')i++;
    return task[i]?0:i;
}
static void ex_node(uint8_t *p,unsigned kind,unsigned tag,unsigned len){
    ex_put16(p,kind);ex_put16(p+2,tag);ex_put32(p+4,len);
}
static void ex_n32(uint8_t *p,unsigned tag,uint32_t val){
    ex_node(p,3,tag,4);ex_put32(p+8,val);
}
static void ex_choice(uint8_t *p,unsigned branch,unsigned n){
    ex_node(p,257,65535,n-8);ex_put16(p+8,branch);ex_node(p+10,256,branch,n-18);
}
static void ex_event_header(uint8_t *p,uint32_t channel,unsigned branch,unsigned len){
    ex_proxy_header(p,len,1);
    ex_put32(p+16,channel);
    p[20]=0x82;p[21]=0x38;ex_put16(p+22,len-20);
    ex_put16(p+24,0);ex_put16(p+26,1);
    ex_choice(p+28,branch,len-28);
}
/* 16 proxy + 12 RTM + 18 choice + 12 serial + 8 payload head + 9 final flag. */
static unsigned ex_business(uint8_t *out,unsigned cap,uint32_t channel,unsigned serial,
                            unsigned kind,const Pb *body){
    if(!out||!channel||cap<75)return 0;
    Pb m={out+66,0,cap-75};
    if(!pb_num(&m,1,kind)||!pb_bytes(&m,2,body->p,body->n))return 0;
    unsigned n=75+m.n;
    if(n>65535)return 0;
    ex_event_header(out,channel,2,n);
    ex_n32(out+46,0,serial);
    ex_node(out+58,5,1,m.n);
    ex_node(out+66+m.n,1,2,1);out[n-1]=0;
    return n;
}
/* Only the application's own validated DCF basename is allowed on the wire.
 * Paths, user-supplied names and extensions other than JPG are never sent. */
static unsigned ex_jpg_name(const char *name){
    if(!name)return 0;
    unsigned n=0;
    while(n<8&&name[n]&&name[n]!='.'){
        unsigned c=(unsigned char)name[n];
        if(!((c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'))return 0;
        n++;
    }
    return n&&name[n]=='.'&&name[n+1]=='J'&&name[n+2]=='P'&&name[n+3]=='G'&&!name[n+4]?n+4:0;
}
static unsigned ex_file_invite(uint8_t *out,unsigned cap,uint32_t channel,const char *task,
                               const char *name,uint32_t size){
    unsigned width=ex_jpg_name(name);
    if(!width||!size||size>33554432u)return 0;
    unsigned t=ex_task_len(task);
    if(!t)return 0;
    uint8_t entry[48],offer[152];
    Pb file={entry,0,sizeof(entry)},msg={offer,0,sizeof(offer)};
    if(!pb_bytes(&file,1,name,width)||
       !pb_num(&file,2,size)||!pb_bytes(&file,3,"1",1)||
       !pb_bytes(&file,5,"image/jpeg",10)||
       !pb_num(&msg,1,1)||!pb_bytes(&msg,2,"LumiShare",9)||
       !pb_bytes(&msg,3,task,t)||!pb_bytes(&msg,5,entry,file.n)||
       !pb_bytes(&msg,7,"android.intent.action.SEND",26)||
       !pb_bytes(&msg,10,EX_APP_ID,sizeof(EX_APP_ID)-1))return 0;
    return ex_business(out,cap,channel,1,1,&msg);
}
static inline unsigned ex_invite(uint8_t *out,unsigned cap,uint32_t channel,const char *task){
    return ex_file_invite(out,cap,channel,task,EX_SAMPLE_NAME,EX_SAMPLE_SIZE);
}
/* +1 accepted, 0 explicit negative result, -1 malformed/unexpected.
 * Single-item replies can omit the task (the desktop receiver does).
 * A supplied task and the inner serial must match this invitation. */
static int ex_response(const uint8_t *p,unsigned n,const char *task,unsigned expected,unsigned serial){
    ExVal v[3];
    unsigned t=ex_task_len(task),body_n=0,id_n=0;
    const uint8_t *body=0,*id=0;
    uint64_t kind=0,seq=0,err=0;
    if(!t||!ex_event(p,n,2,v,3)||!v[1].p||v[1].kind!=5||
       (v[2].p&&(v[2].kind!=1||v[2].n!=1||v[2].p[0]!=0)))return -1;
    if(pb_getnum(v[1].p,v[1].n,1,&kind)!=1||kind!=expected||
       pb_getbytes(v[1].p,v[1].n,2,&body,&body_n)!=1||
       pb_getnum(body,body_n,1,&seq)!=1||seq!=serial||
       pb_getnum(body,body_n,3,&err)<0)return -1;
    int present=pb_getbytes(body,body_n,2,&id,&id_n);
    if(present<0)return -1;
    if(present){
        if(id_n!=t)return -1;
        for(unsigned i=0;i<t;i++)if(id[i]!=(uint8_t)task[i])return -1;
    }
    return err?0:1;
}
static int ex_receipt(const uint8_t *p,unsigned n,const char *task){
    return ex_response(p,n,task,2,1);
}
/* Optional single-file transfer format. The invite-only build omits
 * these routines; lane crypto and user-controlled transport stay external. */
#if defined(EX_ENABLE_STREAM) && EX_ENABLE_STREAM
static void ex_n64small(uint8_t *out,unsigned tag,uint32_t val){
    ex_node(out,4,tag,8);ex_put32(out+8,0);ex_put32(out+12,val);
}
static unsigned ex_file_start(uint8_t *out,unsigned cap,uint32_t channel,const char *name,uint32_t total){
    unsigned size=ex_jpg_name(name);
    if(!size||!total||total>33554432u)return 0;
    unsigned n=102+size+9;
    if(!out||!channel||cap<n)return 0;
    ex_event_header(out,channel,3,n);
    ex_n32(out+46,0,0);
    ex_n32(out+58,1,1);
    ex_n64small(out+70,2,total);
    ex_node(out+86,5,3,0);
    ex_node(out+94,5,4,size);
    for(unsigned i=0;i<size;i++)out[102+i]=(uint8_t)name[i];
    ex_node(out+102+size,5,5,1);out[n-1]='1';
    return n;
}
static inline unsigned ex_stream_start(uint8_t *out,unsigned cap,uint32_t channel){
    return ex_file_start(out,cap,channel,EX_SAMPLE_NAME,EX_SAMPLE_SIZE);
}
static int ex_mode(const uint8_t *p,unsigned n){
    ExVal v[3];
    if(!ex_event(p,n,4,v,3)||!ex_number(v+1,1))return 0;
    return ex_number(v+2,1)?1:ex_number(v+2,2)?2:0;
}
/* Exactly one empty block at EOF. Reject overflow and holes at the end. */
static unsigned ex_file_metadata(uint8_t *out,unsigned cap,uint32_t position,unsigned len,uint32_t total){
    if(!out||cap<68||!total||total>33554432u||position>total||len>262144u||
       len>total-position||(!len&&position!=total))return 0;
    ex_choice(out,256,66);
    ex_node(out+18,5,0,0);
    ex_n32(out+26,1,1);
    ex_n64small(out+38,2,position);
    ex_n32(out+54,3,len);
    ex_put16(out+66,66);
    return 68;
}
static inline unsigned ex_metadata(uint8_t *out,unsigned cap,uint32_t position,unsigned len){
    if(len&&len!=EX_SAMPLE_SIZE)return 0;
    return ex_file_metadata(out,cap,position,len,EX_SAMPLE_SIZE);
}
static int ex_done(const uint8_t *p,unsigned n){
    ExVal v[3];
    return ex_event(p,n,5,v,3)&&ex_number(v+1,1)&&ex_number(v+2,1);
}
static unsigned ex_finish(uint8_t *out,unsigned cap,uint32_t channel,const char *task){
    unsigned t=ex_task_len(task);
    uint8_t data[24];
    Pb m={data,0,sizeof(data)};
    if(!t||!pb_num(&m,1,2)||!pb_bytes(&m,2,task,t))return 0;
    return ex_business(out,cap,channel,2,7,&m);
}
static int ex_complete(const uint8_t *p,unsigned n,const char *task){
    return ex_response(p,n,task,8,2);
}
#endif
#endif
