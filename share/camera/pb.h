/* SPDX-License-Identifier: GPL-3.0-only
 * Bounded protobuf subset for Lyra control, adapted to freestanding C from
 * anDrop lyra_control.py (C) 2026 anDrop contributors. */
#ifndef LUMISHARE_PB_H
#define LUMISHARE_PB_H
#include <stdint.h>
typedef struct { uint8_t *p; unsigned n,cap; } Pb;

/* No variable 64-bit shifts: the camera does not link a compiler runtime. */
static inline unsigned pb_width(uint64_t v){
    unsigned n=1;
    while(v>=128){v>>=7; ++n;}
    return n;
}
static inline void pb_putvar(Pb *w,uint64_t v){
    while(v>=128){ w->p[w->n++]=(uint8_t)(v|128u);v>>=7; }
    w->p[w->n++]=(uint8_t)v;
}
static inline int pb_num(Pb *w,unsigned tag,uint64_t v){
    if(!w||!w->p||!tag||tag>0x1fffffffu||w->n>w->cap||
       pb_width(tag<<3)+pb_width(v)>w->cap-w->n)return 0;
    pb_putvar(w,tag<<3);
    pb_putvar(w,v);
    return 1;
}
/* Caller must provide disjoint data and write ranges. */
static inline int pb_bytes(Pb *w,unsigned tag,const void *src,unsigned n){
    if(!w||!w->p||!tag||tag>0x1fffffffu||(!src&&n)||w->n>w->cap||
       n>w->cap-w->n||pb_width((tag<<3)|2u)+pb_width(n)>w->cap-w->n-n)return 0;
    pb_putvar(w,(tag<<3)|2u);pb_putvar(w,n);
    const uint8_t *p=(const uint8_t *)src;
    for(unsigned i=0;i<n;++i)w->p[w->n++]=p[i];
    return 1;
}

static int pb_var(const uint8_t *p,unsigned n,unsigned *off,uint64_t *out){
    uint32_t lo=0,hi=0;
    for(unsigned b=0;b<=63&&*off<n;b+=7){
        unsigned c=p[(*off)++],v=c&127;
        if(b==63&&c>1)return 0;
        if(b<32){ lo|=(uint32_t)v<<b; if(b>25)hi|=v>>(32-b); }
        else hi|=(uint32_t)v<<(b-32);
        if(!(c&128)){
            if(!v&&b)return 0; /* non-minimal varint */
            *out=((uint64_t)hi<<32)|lo;
            return 1;
        }
    }
    return 0;
}

typedef struct {
    uint64_t value;
    unsigned tag,type,start,len;
} LsPbField;
static int pb_next(const uint8_t *p,unsigned n,unsigned *off,LsPbField *f){
    uint64_t key;
    if(!pb_var(p,n,off,&key)||key<8||key>0xffffffffu)return 0;
    f->tag=(unsigned)key>>3;f->type=(unsigned)key&7;
    if(f->type==0)return pb_var(p,n,off,&f->value);
    if(f->type==2){
        uint64_t size;
        if(!pb_var(p,n,off,&size)||size>n-*off)return 0;
        f->len=(unsigned)size;
    } else if(f->type==1||f->type==5){
        f->len=f->type==1?8u:4u;
        if(f->len>n-*off)return 0;
    } else return 0;
    f->start=*off;*off+=f->len;return 1;
}

/* Scan the entire message even after finding the requested field. Reject
 * duplicate tags (including unknowns) and malformed trailing fields. */
static int pb_select(const uint8_t *p,unsigned n,unsigned tag,uint64_t *number,
                     const uint8_t **bytes,unsigned *len){
    if((!p&&n)||n>65535||!tag||tag>0x1fffffffu)return -1;
    uint32_t seen=0;
    unsigned off=0,count=0;
    int found=0;
    while(off<n){
        LsPbField f;
        unsigned before=off;
        if(++count>128||!pb_next(p,n,&off,&f))return -1;
        if(f.tag<32){
            uint32_t mask=1u<<f.tag;
            if(seen&mask)return -1;
            seen|=mask;
        }else{
            unsigned j=0;
            while(j<before){
                LsPbField prev;
                if(!pb_next(p,before,&j,&prev)||prev.tag==f.tag)return -1;
            }
        }
        if(f.tag!=tag)continue;
        if(number){
            if(f.type!=0)return -1;
            *number=f.value;
        }else{
            if(f.type!=2)return -1;
            *bytes=p+f.start; *len=f.len;
        }
        found=1;
    }
    return found;
}
/* Read results: 1 found, 0 absent, -1 invalid. */
static inline int pb_getnum(const uint8_t *p,unsigned n,unsigned tag,uint64_t *v){
    if(!v)return -1;
    int rc=pb_select(p,n,tag,v,0,0);
    if(rc!=1)*v=0;
    return rc;
}
static inline int pb_getbytes(const uint8_t *p,unsigned n,unsigned tag,const uint8_t **out,unsigned *len){
    if(!out||!len)return -1;
    int rc=pb_select(p,n,tag,0,out,len);
    if(rc!=1){*out=0;*len=0;}
    return rc;
}
#endif
