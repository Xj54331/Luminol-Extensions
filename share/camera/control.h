/* SPDX-License-Identifier: GPL-3.0-only
 * Bounded Lyra Control transport for the small sample. See NOTICE.md.
 * Each cached PUSH is retransmitted byte-for-byte, including its sealed frame.
 * No file bytes pass through this UDP stream. */
#ifndef LS_CONTROL_H
#define LS_CONTROL_H
#define LS_CONV 0x12345678u
#define LS_WINDOW 6u
#define LS_MAX_FRAME 4096u
typedef struct {
    uint32_t seq,stamp;
    unsigned used,tries;
    uint8_t data[24+1100];
} LsTx;
typedef struct {
    uint32_t tx,rx;
    LsTx q[LS_WINDOW];
    unsigned fill,partial,remaining,waiting_tx;
    uint8_t buffer[LS_MAX_FRAME*2];
} LsControl;
static uint32_t ls_le32(const uint8_t *p){
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static void ls_put32(uint8_t *p,uint32_t x){
    p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8);p[2]=(uint8_t)(x>>16);p[3]=(uint8_t)(x>>24);
}
static void ls_header(uint8_t *p,unsigned cmd,uint32_t ts,uint32_t sn,uint32_t una,uint32_t n){
    ls_put32(p,LS_CONV);p[4]=(uint8_t)cmd;p[5]=0;p[6]=128;p[7]=0;
    ls_put32(p+8,ts);ls_put32(p+12,sn);ls_put32(p+16,una);ls_put32(p+20,n);
}
static int ls_queue(LsControl *c,const uint8_t *b,unsigned n){
    if(!n||n>1100||c->tx>=256)return 0;
    for(unsigned i=0;i<LS_WINDOW;i++){
        LsTx *q=c->q+i;
        if(q->used)continue;
        q->seq=c->tx++;q->tries=0;q->used=n;
        memcpy(q->data+24,b,n);
        return 1;
    }
    return 0;
}
/* Net service returns length on queueing. FULL/AGAIN are retried on tick. */
static int ls_flush(LsControl *c,uint32_t now){
    for(unsigned i=0;i<LS_WINDOW;i++){
        LsTx *q=c->q+i;
        if(!q->used||(q->tries&&now-q->stamp<350))continue;
        if(q->tries>=15)return 0;
        ls_header(q->data,81,now,q->seq,c->rx,q->used);
        int r=ls_emit(q->data,24+q->used);
        if(r==S5_NET_ERR_FULL||r==S5_NET_ERR_AGAIN)return 1;
        if(r!=(int)(24+q->used))return 0;
        q->tries++;q->stamp=now;
    }
    return 1;
}
static int ls_input(LsControl *c,const uint8_t *p,unsigned n){
    if(!p||!n||n>S5_NET_MAX_UDP_PAYLOAD)return 0;
    while(n){
        if(n<24||ls_le32(p)!=LS_CONV)return 0;
        unsigned cmd=p[4],frag=p[5],size=ls_le32(p+20);
        uint32_t ts=ls_le32(p+8),sn=ls_le32(p+12),una=ls_le32(p+16);
        n-=24;p+=24;
        if(size>n||una>c->tx||!((cmd==82&&!size)||(cmd==81&&size&&size<=1400&&frag<64)))return 0;
        for(unsigned i=0;i<LS_WINDOW;i++){
            LsTx *q=c->q+i;
            if(q->used&&q->tries&&(q->seq<una||(cmd==82&&sn==q->seq)))q->used=0;
        }
        if(cmd==81&&sn<=c->rx){
            /* Do not ACK future segments. The peer will retry after a gap. */
            if(sn==c->rx){
                /* A new answer cannot precede submission of its request. */
                if(c->waiting_tx)return 0;
                if(c->rx>=512||c->fill+c->partial+size>sizeof(c->buffer)||
                   (c->partial&&frag!=c->remaining))return 0;
                memcpy(c->buffer+c->fill+c->partial,p,size);
                c->rx++;c->partial+=size;
                if(!frag){c->fill+=c->partial;c->partial=0;}
                else c->remaining=frag-1;
            }
            uint8_t ack[24];ls_header(ack,82,ts,sn,c->rx,0);
            int r=ls_emit(ack,24);
            if(r!=24&&r!=S5_NET_ERR_AGAIN&&r!=S5_NET_ERR_FULL)return 0;
        }
        p+=size;n-=size;
    }
    return 1;
}
static int ls_pop(LsControl *c,uint8_t *dst){
    if(c->fill<4)return 0;
    unsigned n=((unsigned)c->buffer[2]<<8)|c->buffer[3];
    if(n<4||n>LS_MAX_FRAME)return -1;
    if(c->fill<n)return 0;
    memcpy(dst,c->buffer,n);
    c->fill-=n;memmove(c->buffer,c->buffer+n,c->fill+c->partial);
    return (int)n;
}
#endif
