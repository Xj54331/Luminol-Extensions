/* SPDX-License-Identifier: GPL-3.0-only
 * LumiShare DC-S5. C adaptation of anDrop 37d61f6 lyra_control.py and
 * lyra_session.py (C) 2026 anDrop contributors. Protocol reference:
 * TabletConnect ee07bd5. Normal Lyra "everyone" mode only. No account,
 * identity assertion, transfer permission or data channels are provided.
 * Include crypto.h before this header. Serialized use on one session.
 */
#ifndef LUMISHARE_SESSION_H
#define LUMISHARE_SESSION_H
#include "pb.h"
#include "sender.h"
#define LS_HS_LOCAL 0x170002u
#define LS_HS_EVERYONE 48u
static const char ls_hs_service[]="com.miui.mishare.connectivity:miLyraShareTransfer";
static const char ls_hs_app[]=LS_CAMERA_APP;
static const char ls_hs_hex[]="0123456789ABCDEF";
/* Logical closure carries a separate, optional signed int32 status.
 * No raw response, identifier or key is retained for diagnostics. */
enum { LS_REASON_NONE, LS_REASON_ABSENT, LS_REASON_BAD, LS_REASON_CODE };
typedef struct { unsigned state; uint32_t value; } LsReason;
static LsReason ls_reason_num(const uint8_t *p,unsigned n){
    uint64_t value;
    int rc=pb_getnum(p,n,1,&value);
    if(!rc)return (LsReason){LS_REASON_ABSENT,0};
    if(rc<0||(value>UINT32_MAX&&value<UINT64_C(0xffffffff80000000)))
        return (LsReason){LS_REASON_BAD,0};
    return (LsReason){LS_REASON_CODE,(uint32_t)value};
}
static LsReason ls_close_reason(const uint8_t *p,unsigned n){
    const uint8_t *body;
    unsigned size;
    int rc=pb_getbytes(p,n,5,&body,&size);
    if(!rc)return (LsReason){LS_REASON_ABSENT,0};
    if(rc<0)return (LsReason){LS_REASON_BAD,0};
    return ls_reason_num(body,size);
}
static struct {
    LsReason reason;
    uint32_t remote;
    unsigned detail,route_n;
    uint8_t route[66];
    unsigned next,pending,medium,single_link;
    uint8_t context[64],aux[95],a[1100],b[512];
} ls_hs;
static void ls_session_reset(void){
    volatile uint8_t *p=(volatile uint8_t *)&ls_hs;
    for(unsigned i=0;i<sizeof(ls_hs);++i)p[i]=0;
    ls_hs.next=1;
}
static uint32_t ls_remote(void){return ls_hs.remote;}
static unsigned ls_hs_envelope(unsigned family,uint8_t *out,unsigned cap,const Pb *payload){
    unsigned body=1+pb_width(payload->n)+payload->n;
    unsigned size=4+1+pb_width(body)+body;
    if(!out||cap<size||size>1100)return 0;
    out[0]=(uint8_t)family;out[1]=4;out[2]=(uint8_t)(size>>8);out[3]=(uint8_t)size;
    Pb w={out,4,size};
    pb_putvar(&w,18);pb_putvar(&w,body);
    return pb_bytes(&w,family==9?2:1,payload->p,payload->n)?w.n:0;
}
static int ls_hs_unpack(const uint8_t *in,unsigned n,unsigned family,
                        const uint8_t **msg,unsigned *size){
    const uint8_t *inner;
    unsigned k;
    return in&&n>=4&&n<=65535&&in[0]==family&&in[1]==4&&
        ((unsigned)in[2]<<8|in[3])==n&&
        pb_getbytes(in+4,n-4,2,&inner,&k)==1&&
        pb_getbytes(inner,k,family==9?2:1,msg,size)==1;
}
static int ls_hs_is(const uint8_t *p,unsigned n,unsigned tag,uint32_t expected){
    uint64_t value;
    return pb_getnum(p,n,tag,&value)==1&&value==expected;
}
/* Map only well-formed physical ping messages to matching pong messages.
 * No handshake advancement and no change to the authenticated channel. */
static unsigned ls_ping_reply(const uint8_t *in,unsigned n,uint8_t *out,unsigned cap){
    const uint8_t *msg,*data;
    unsigned size,len;
    Pb a={ls_hs.a,0,sizeof(ls_hs.a)};
    if(!ls_hs_unpack(in,n,9,&msg,&size)||!ls_hs_is(msg,size,2,4)||
       pb_getbytes(msg,size,6,&data,&len)!=1||
       !pb_num(&a,2,5)||!pb_bytes(&a,7,data,len))return 0;
    return ls_hs_envelope(9,out,cap,&a);
}

/* Build physical sync with an ephemeral non-identifying sender label. */
static unsigned ls_hs_sync(uint8_t *out,unsigned cap,unsigned medium,uint64_t ms){
    Pb a={ls_hs.a,0,sizeof(ls_hs.a)}, b={ls_hs.b,0,sizeof(ls_hs.b)};
    uint8_t id[4];
    if((medium!=128&&medium!=256)||!ls_random(id,4))return 0;
    for(unsigned i=0;i<4;i++){
        ls_hs.aux[i*2]=(uint8_t)ls_hs_hex[id[i]>>4];
        ls_hs.aux[i*2+1]=(uint8_t)ls_hs_hex[id[i]&15u];
    }
    if(!pb_bytes(&a,2,ls_hs.aux,8)||!pb_num(&a,5,21)||!pb_bytes(&a,6,"LumiShare",9)||
       !pb_num(&b,1,ms)||!pb_bytes(&b,2,a.p,a.n)||!pb_num(&b,3,medium)||!pb_num(&b,5,128))return 0;
    a.n=0;
    if(!pb_num(&a,1,LS_HS_LOCAL-1)||!pb_num(&a,2,1)||!pb_bytes(&a,3,b.p,b.n))return 0;
    ls_hs.medium=medium;
    return ls_hs_envelope(9,out,cap,&a);
}
static int ls_hs_offer(Pb *a,Pb *b){
    if(!ls_random(ls_hs.context,32)||!ls_keypair(ls_hs.aux)||ls_hs.aux[0]!=4)return 0;
    if(!pb_num(a,1,1)||!pb_bytes(a,2,ls_hs.aux,65)||
       !pb_num(b,1,1)||!pb_bytes(b,2,ls_hs.context,32)||!pb_num(b,3,32)||
       !pb_num(b,4,2)||!pb_bytes(b,5,a->p,a->n))return 0;
    a->n=0;
    if(!pb_bytes(a,1,b->p,b->n))return 0;
    b->n=0;
    if(!pb_num(b,1,1)||!pb_bytes(b,2,a->p,a->n))return 0;
    a->n=0;
    if(!pb_num(a,1,5)||!pb_num(a,2,6)||!pb_bytes(a,8,b->p,b->n))return 0;
    b->n=0;
    return pb_num(b,1,1)&&pb_bytes(b,2,a->p,a->n);
}
static int ls_hs_profile(Pb *a,Pb *b,const uint8_t digest[32]){
    static const uint8_t profile[]={
        1,0,255,255,0,0,0,21,0,3,0,0,0,0,0,4,0,0,255,0,0,6,0,1,0,0,0,1,1
    };
    /* Optional MiExpress startup descriptor. TabletConnect ee07bd5,
     * LyraExpress.profile: Base64(choice(1, empty bytes, byte 0)) + NUL.
     * It is an advisory field, not confirmation of a reduced lane count.
     * Retain the normal public service, own digest, and permission checks. */
    static const char single[]="AQH//wAAABsAAQEAAAEAAAARAAUAAAAAAAAAAQABAAAAAQA=";
    if(!digest)return 0;
    unsigned used=0,nonzero=0;
    for(unsigned i=0;i<32;i++){
        nonzero|=digest[i];
        if(i)ls_hs.aux[used++]=':';
        ls_hs.aux[used++]=(uint8_t)ls_hs_hex[digest[i]>>4];
        ls_hs.aux[used++]=(uint8_t)ls_hs_hex[digest[i]&15u];
    }
    return nonzero&&pb_num(a,1,2)&&pb_bytes(a,2,ls_hs_app,sizeof(ls_hs_app)-1)&&
           pb_bytes(a,3,ls_hs.aux,used)&&pb_bytes(a,5,profile,sizeof(profile))&&
           (!ls_hs.single_link||(pb_bytes(a,4,single,sizeof(single))&&pb_num(a,6,1)))&&
           pb_num(b,1,1)&&pb_bytes(b,2,ls_hs_service,sizeof(ls_hs_service)-1)&&
           pb_bytes(b,3,a->p,a->n)&&pb_num(b,4,LS_HS_EVERYONE)&&pb_num(b,5,10000)&&pb_num(b,6,128);
}
static unsigned ls_hs_logical(unsigned phase,uint8_t *out,unsigned cap,const uint8_t *digest){
    Pb a={ls_hs.a,0,sizeof(ls_hs.a)}, b={ls_hs.b,0,sizeof(ls_hs.b)};
    unsigned kind;
    if(phase==2){
        kind=5;
        if(!pb_num(&b,1,10000)||!pb_num(&b,2,LS_HS_EVERYONE)||
           !pb_bytes(&b,4,ls_hs_service,sizeof(ls_hs_service)-1)||!pb_bytes(&b,5,0,0))return 0;
    }else if(phase==3){
        kind=6;
        if(!ls_hs_offer(&a,&b))return 0;
    }else if(phase==4){
        kind=1;
        if(!ls_hs_profile(&a,&b,digest))return 0;
    }else if(phase==5){
        kind=3;
        if(!pb_num(&b,1,0))return 0;
    }else return 0;
    a.n=0;
    if(!pb_num(&a,1,kind)||!pb_bytes(&a,kind+1,b.p,b.n))return 0;
    if(phase>=4){
        if(a.n+28>b.cap||!ls_seal(b.p,a.p,a.n))return 0;
        b.n=a.n+28;
        a.n=0;
        if(!pb_num(&a,1,1)||!pb_num(&a,2,ls_hs.remote)||!pb_num(&a,3,LS_HS_LOCAL)||
           !pb_num(&a,4,1)||!pb_bytes(&a,5,b.p,b.n))return 0;
        return ls_hs_envelope(17,out,cap,&a);
    }
    b.n=0;
    if(!pb_num(&b,1,1)||(phase==3&&!pb_num(&b,2,ls_hs.remote))||
       !pb_num(&b,3,LS_HS_LOCAL)||!pb_bytes(&b,5,a.p,a.n))return 0;
    return ls_hs_envelope(17,out,cap,&b);
}
static unsigned ls_session_build(unsigned phase,uint8_t *out,unsigned cap,unsigned medium,
                                 uint64_t ms,const uint8_t digest[32]){
    if(!out||phase!=ls_hs.next||ls_hs.pending||phase<1||phase>5||cap<4)return 0;
    unsigned n=phase==1?ls_hs_sync(out,cap,medium,ms):ls_hs_logical(phase,out,cap,digest);
    if(n){
        if(phase==5)ls_hs.next=6;
        else ls_hs.pending=phase;
    }
    return n;
}

static int ls_hs_fail(unsigned code){ls_hs.detail=code;return 0;}

/* Lyra reply field 1 in the authentication wrapper is an optional integer
 * key index, not an acceptance flag. The single ephemeral session neither
 * selects local keys by this index nor treats it as user authorization.
 * Only field 2 carries the agreement response (anDrop Session.negotiate).
 * Preserve all suite, public key, and authenticated service checks. */
static int ls_hs_accept(const uint8_t *p,unsigned n){
    const uint8_t *nonce,*pub;
    unsigned nn,pn;
    uint64_t key_index;
    if(pb_getnum(p,n,1,&key_index)<0||key_index>UINT32_MAX)return ls_hs_fail(33);
    if(pb_getbytes(p,n,2,&p,&n)!=1||!n)return ls_hs_fail(34);
    if(!ls_hs_is(p,n,1,5)||!ls_hs_is(p,n,2,6)||pb_getbytes(p,n,8,&p,&n)!=1||
       !ls_hs_is(p,n,1,2)||pb_getbytes(p,n,3,&p,&n)!=1||
       pb_getbytes(p,n,1,&p,&n)!=1)return ls_hs_fail(35);
    if(!ls_hs_is(p,n,1,1)||!ls_hs_is(p,n,3,32)||!ls_hs_is(p,n,4,2))
        return ls_hs_fail(36);
    if(pb_getbytes(p,n,2,&nonce,&nn)!=1||nn!=32)return ls_hs_fail(37);
    if(pb_getbytes(p,n,5,&p,&n)!=1||!ls_hs_is(p,n,1,1)||
       pb_getbytes(p,n,2,&pub,&pn)!=1||pn!=65||pub[0]!=4)return ls_hs_fail(38);
    for(unsigned i=0;i<32;i++)ls_hs.context[32+i]=nonce[i];
    if(!ls_agree(pub,ls_hs.context))return ls_hs_fail(39);
    return 1;
}
/* Read-only validation of a possible duplicate physical sync. */
static int ls_sync_ok(const uint8_t *p,unsigned n){
    const uint8_t *body;
    unsigned len;
    uint64_t medium;
    if(!ls_hs_is(p,n,2,2))return 0;
    int rc=pb_getbytes(p,n,4,&body,&len);
    return rc==0||(rc==1&&pb_getnum(body,len,3,&medium)>=0&&(!medium||medium==ls_hs.medium));
}

/* Reply field 3 is optional in the sender reference. It is not an address
 * or permission. Preserve up to 64 bytes of opaque metadata, including
 * the wire type, without narrowing a varint to 32 bits. A missing field
 * cannot erase a previous binding. pb_select already checked duplicates. */
static int ls_route(const uint8_t *p,unsigned n,const uint8_t **value,unsigned *size){
    unsigned off=0;
    *size=0;*value=0;
    while(off<n){
        unsigned start=off;
        LsPbField f;
        if(!pb_next(p,n,&off,&f))return 0;
        if(f.tag!=3)continue;
        if((!f.type&&!f.value)||(f.type==2&&!f.len))return 1;
        if(off-start>sizeof(ls_hs.route))return 0;
        *value=p+start;*size=off-start;
        if(ls_hs.route_n){
            if(ls_hs.route_n!=*size)return 0;
            for(unsigned i=0;i<*size;i++)if(ls_hs.route[i]!=p[start+i])return 0;
        }
        break;
    }
    return 1;
}
static int ls_session_read(unsigned phase,const uint8_t *in,unsigned n){
    const uint8_t *p,*body,*route;
    unsigned size,len,route_n;
    uint64_t peer,prot,addr,status,kind;
    ls_hs.detail=0;
    if(phase<1||phase>4||phase!=ls_hs.pending)return ls_hs_fail(10);
    if(!in||n<4||in[0]!=(phase==1?9:17))return ls_hs_fail(11);
    if(!ls_hs_unpack(in,n,in[0],&p,&size))return ls_hs_fail(12);
    if(phase==1){
        if(!ls_sync_ok(p,size))return ls_hs_fail(13);
    }else{
        if(pb_getnum(p,size,1,&peer)!=1||!peer||peer>UINT32_MAX)return ls_hs_fail(20);
        if(ls_hs.remote&&peer!=ls_hs.remote)return ls_hs_fail(21);
        /* The query advertises both a short ID and the local network ID.
         * Only a reply to this sender (or an omitted address) is valid. */
        if(pb_getnum(p,size,2,&addr)<0||(addr&&addr!=1&&addr!=LS_HS_LOCAL))return ls_hs_fail(22);
        if(!ls_route(p,size,&route,&route_n))return ls_hs_fail(23);
        if(pb_getnum(p,size,4,&prot)<0||prot!=(phase==4))return ls_hs_fail(24);
        if(pb_getbytes(p,size,5,&body,&len)!=1)return ls_hs_fail(25);
        if(phase==4){
            if(len<28||len-28>sizeof(ls_hs.a)||!ls_open(ls_hs.a,body,len))return ls_hs_fail(41);
            body=ls_hs.a;len-=28;
        }
        unsigned expected=phase==2?5:phase==3?6:2;
        if(pb_getnum(body,len,1,&kind)!=1)return ls_hs_fail(26);
        if(kind==4){
            ls_hs.reason=ls_close_reason(body,len);
            return ls_hs_fail(27); /* An explicit close is terminal even when code=0. */
        }
        if(kind!=expected)return ls_hs_fail(28);
        if(pb_getbytes(body,len,expected+1,&p,&size)!=1)return ls_hs_fail(29);
        if(phase==2){
            if(pb_getnum(p,size,2,&status)!=1)return ls_hs_fail(30);
            if(status!=LS_HS_EVERYONE)return ls_hs_fail(31);
        }else if(phase==3){
            if(!ls_hs_accept(p,size))return 0;
        }else if(pb_getnum(p,size,1,&status)<0||status){
            ls_hs.reason=ls_reason_num(p,size);
            return ls_hs_fail(42);
        }
        ls_hs.remote=(uint32_t)peer;
        if(route_n&&!ls_hs.route_n){
            for(unsigned i=0;i<route_n;i++)ls_hs.route[i]=route[i];
            ls_hs.route_n=route_n;
        }
    }
    ls_hs.pending=0;ls_hs.next=phase+1;return 1;
}
#endif
