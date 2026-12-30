/* SPDX-License-Identifier: GPL-3.0-only
 * Foreground mDNS discovery on the camera hotspot. An entry is only a
 * candidate for explicit selection. Always recheck it before an invitation. */
#ifndef LUMISHARE_PEERS_H
#define LUMISHARE_PEERS_H
#include "lyra.h"
#define LS_PEER_MAX 8u

typedef struct {
    unsigned ip,seen_ms,ttl_ms;
    LyraEndpoint ep;
    char label[LYRA_LABEL_BYTES+1];
} LsPeer;
typedef struct { unsigned count; LsPeer items[LS_PEER_MAX]; } LsPeers;

static inline void ls_peers_clear(LsPeers *list)
{
    unsigned char *dst=(unsigned char *)list;
    for(unsigned i=0;i<sizeof(*list);++i)dst[i]=0;
}

static inline void ls_peers_drop(LsPeers *list,unsigned i)
{
    if(i>=list->count)return;
    --list->count;
    for(;i<list->count;i++)list->items[i]=list->items[i+1];
    list->items[i]=(LsPeer){0};
}

/* Expiry and removal preserve order, but indexes can change. The caller
 * must freeze a selected tuple instead of reusing an index after updates. */
static inline unsigned ls_peers_prune(LsPeers *list,unsigned now)
{
    unsigned before=list->count;
    for(unsigned i=0;i<list->count;){
        LsPeer *p=list->items+i;
        if(now-p->seen_ms>=p->ttl_ms)ls_peers_drop(list,i);
        else ++i;
    }
    return before-list->count;
}

/* Caller verifies the active link, UDP port and receive window. Restrict
 * entries to the same DHCP pool as manually targeted invitations.
 * 0 unrelated/invalid, 1 off/withdrawn, 2 live, 3 no free list slot. */
static inline int ls_peers_update(LsPeers *list,unsigned ip,const unsigned char *data,
                                  unsigned len,unsigned now)
{
    if(!list||(ip&0xffffffu)!=0x36a8c0u||(ip>>24)<2||(ip>>24)>31)return 0;
    ls_peers_prune(list,now);
    unsigned i=0;
    while(i<list->count&&list->items[i].ip!=ip)++i;
    const LyraEndpoint *watch=i<list->count?&list->items[i].ep:0;
    LyraEndpoint ep;
    LyraView view;
    int state=lyra_records_view(data,len,&ep,watch,&view);
    if(state!=2){
        if(state==1&&view.withdrawn&&watch)ls_peers_drop(list,i);
        return state;
    }
    if(!view.ttl_ms||ep.port==5353u)return 0;
    if(i==LS_PEER_MAX)return 3;
    LsPeer *p=list->items+i;
    *p=(LsPeer){.ip=ip,.seen_ms=now,.ttl_ms=view.ttl_ms,.ep=ep};
    if(view.label[0]){
        for(unsigned j=0;view.label[j];++j)p->label[j]=view.label[j];
    }else{
        static const char hex[]="0123456789ABCDEF";
        p->label[0]='#';
        for(unsigned j=0;j<4;j++)p->label[j+1]=hex[(ep.instance>>(12-4*j))&15u];
    }
    if(i==list->count)++list->count;
    return 2;
}
#endif
