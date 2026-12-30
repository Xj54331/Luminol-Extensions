/* SPDX-License-Identifier: GPL-3.0-only
 * Foreground, single-peer transmission of one embedded sample or a specific
 * camera-confirmed JPEG. No file opened prior to receiving phone approval. */
#include "crypto.h"
#include "session.h"
#define EX_ENABLE_STREAM 1
#include "express.h"
#include "sample.h"
_Static_assert(sizeof(photo_sample)==EX_SAMPLE_SIZE,"sample size");
static const volatile uint8_t ls_executable_id[32]={'L','S','0','4'};
static const S5HeapSvc *ls_heap;
static LsReason last_reason;
static LyraEndpoint chosen;
static uint32_t chosen_ip,chosen_ms;
static unsigned verify_peer,phase,transfer_active,job_serial;
static uint32_t alive_ms;
static const char *stage_name="lshr.idle";
static int ls_emit(const uint8_t *buf,unsigned n){
    return net->udp_sendto(sock,chosen_ip,(uint16_t)chosen.port,buf,n);
}
#include "control.h"

/* The original compatibility experiments remain available for the small
 * sample. A selected file always uses direct connections, never recycled
 * sockets. Each block has its own offset, IV and authentication tag. */
#define LS_OPEN_MAX 4u
#define LS_JPG_BLOCK 12288u
_Static_assert(S5_NET_MAX_CONNS-S5_NET_OUTBOUND_BASE>=LS_OPEN_MAX,"outbound API");
_Static_assert(LS_JPG_BLOCK+68u<=12400u&&EX_SAMPLE_SIZE<=LS_JPG_BLOCK,"block fit");
typedef struct {
    LsControl ctl;
    uint32_t since,started,channel;
    int conn[8]; /* ordered history; -1 means no longer owned */
    uint32_t total,offset,body_len,fd;
    uint8_t from_card,file_open,eof_sent;
    uint16_t lane_port;
    uint8_t requested,backoff,goal,policy;
    uint32_t lane_since,last_try;
    unsigned count,up,closed,accepted,parallel,segment,at,wire_n,repeated_sync;
    uint8_t key[16],digest[32];
    char task[15];
    uint8_t frame[LS_MAX_FRAME],plain[LS_MAX_FRAME],out[1100];
    uint8_t block[12400],sealed[12440];
} LsTransfer;
_Static_assert(sizeof(LsTransfer)<65536,"heap budget");
static LsTransfer *ft;
enum { PH_OPEN=0,PH_SYNC=1,PH_MODE=2,PH_KEY=3,PH_SERVICE=4,PH_PROXY=6,PH_HELLO,
       PH_LANES,PH_QUEUED,PH_INVITE,PH_STREAM,PH_PAYLOAD,PH_END,PH_CONFIRM };
static void ls_phase(unsigned next,const char *key){
    phase=next;stage_name=key;ft->since=sys->tick_ms();redraw();
}
static void ls_close_photo(void){
    if(ft&&ft->file_open){ft->file_open=0;photo_fs->close(ft->fd);}
}
static const char *ls_basename(void){
    return ft->from_card?selected_photo.name:EX_SAMPLE_NAME;
}
static void ls_release(int close_now){
    transfer_active=0;
    if(ft){
        ls_close_photo();
        for(unsigned i=0;i<ft->count;i++){
            if(close_now&&ft->conn[i]>=0)(void)net->tcp_close(ft->conn[i]);
        }
        lsc_zero(ft,sizeof(*ft));ls_heap->free(ft);ft=0;
    }
    ls_session_reset();ls_crypto_clear();chosen_ip=0;
}
static void ls_stop(const char *msg,int close_now){
    ls_release(close_now);finish(msg,close_now);
}
static int ls_seed(void){
    /* The same uncached service header used by the SDK's Lab plugin.
     * No fallback to a timestamp, MAC, constant or serial as entropy. */
    const volatile S5NetShmHdr *h=(const volatile S5NetShmHdr *)(uintptr_t)S5_NET_SHM_PHYS_ADDR;
    if(h->magic!=S5_NET_SHM_MAGIC||h->version!=S5_NET_SHM_VERSION||
       !h->rtos_enabled||!h->linux_ready||h->ipv4_be!=AP_ADDR)return 0;
    unsigned seq=h->entropy_seq;
    if(!seq)return 0;
    uint8_t seed[32];unsigned diff=0;
    __asm__ volatile ("dmb sy" ::: "memory");
    for(unsigned i=0;i<32;i++){seed[i]=h->entropy[i];diff|=seed[i]^seed[0];}
    __asm__ volatile ("dmb sy" ::: "memory");
    uint32_t personal[8]={ID,sys->tick_ms(),seq,h->linux_ticks,h->tx_frames,h->rx_frames,++job_serial,generation};
    int ok=diff&&seq==h->entropy_seq&&h->linux_ready&&ls_rng_init(seed,(const uint8_t*)personal,sizeof(personal));
    lsc_zero(seed,sizeof(seed));
    return ok;
}
static int ls_send_proxy(unsigned n){
    if(!n||n>sizeof(ft->out)-33||!ls_remote())return 0;
    uint8_t *p=ft->out;
    p[0]=33;p[1]=4;ex_put16(p+2,n+33);p[4]=(uint8_t)ls_remote();
    return ls_seal(p+5,ft->plain,n)&&ls_queue(&ft->ctl,p,n+33);
}
/* Responses are accepted only after the corresponding control frame
 * entered the SDK network queue. Never carry a prefetched response across
 * an approval boundary. */
static int ls_submit(unsigned n,unsigned next){
    if(ft->ctl.fill||ft->ctl.partial||ft->ctl.waiting_tx||!ls_send_proxy(n))return 0;
    ft->ctl.waiting_tx=next;
    ls_phase(PH_QUEUED,"lshr.queue");
    return 1;
}
static void ls_committed(void){
    if(!ft->ctl.waiting_tx)return;
    for(unsigned i=0;i<LS_WINDOW;i++)
        if(ft->ctl.q[i].used&&!ft->ctl.q[i].tries)return;
    unsigned next=ft->ctl.waiting_tx;ft->ctl.waiting_tx=0;
    ls_phase(next,next==PH_INVITE?"lshr.waitphone":next==PH_STREAM?"lshr.accept":"lshr.confirm");
}
static int ls_request(unsigned step){
    unsigned n=ls_session_build(step,ft->out,sizeof(ft->out),chosen.medium,
                                  LS_BUILD_MS+(uint64_t)sys->tick_ms(),ft->digest);
    return ls_queue(&ft->ctl,ft->out,n);
}
static void ls_lane(void *token,int32_t id,uint32_t ev,const uint8_t *data,uint32_t n){
    (void)data;(void)n;
    if((uintptr_t)token!=generation||!transfer_active||!ft){
        if(ev==S5_NET_EV_TICK&&id>=0)(void)net->tcp_close(id);
        return;
    }
    for(unsigned i=0;i<ft->count;i++){
        if(ft->conn[i]!=id)continue;
        if(ev==S5_NET_EV_CONNECTED)ft->up|=1u<<i;
        if(ev==S5_NET_EV_CLOSED){
            ft->conn[i]=-1;ft->closed|=1u<<i;
        }
        return;
    }
}
/* Snapshot counts only. Never retain the endpoint, key or wire contents for UI. */
static void ls_lane_snapshot(void){
    unsigned ready=0,closed=0;
    for(unsigned i=0;i<ft->count;i++){
        ready+=(ft->up>>i)&1u;closed+=(ft->closed>>i)&1u;
    }
    lane_stat=(unsigned)ft->requested|(ft->count<<4)|(ready<<8)|(closed<<12);
}
static const char *ls_lane_error(unsigned code,int rc){
    ls_lane_snapshot();
    lane_rc=rc;
    hs_error=code;
    switch(code){
    case 60:return "lshr.chhead";
    case 61:return "lshr.chrtm";
    case 62:return "lshr.chtlv";
    case 63:return "lshr.chport";
    case 64:return "lshr.chkey";
    case 65:return "lshr.chnum";
    case 66:return "lshr.chlimit";
    case 67:return "lshr.chslot";
    case 68:return "lshr.chconn";
    case 69:return "lshr.chlost";
    case 70:return "lshr.chwrite";
    case 71:return "lshr.chtime";
    case 72:return "lshr.chstall";
    case 73:return "lshr.recycle";
    case 74:return "lshr.nowait";
    default:return "lshr.noack";
    }
}
static const char *ls_lanes(unsigned n){
    unsigned code=ex_hello_error(ft->plain,n,&ft->lane_port,&ft->requested,ft->key);
    if(code)return ls_lane_error(code,0);
    if(ft->requested>sizeof(ft->conn)/sizeof(ft->conn[0]))return ls_lane_error(66,0);
    /* Never claim to have eight simultaneous sockets. Capped trials depend
     * on whether the phone processes the control invitation independently.
     * The receiver still chooses the stream mode and must approve the file. */
    ft->goal=ft->requested;
    if(ft->goal>LS_OPEN_MAX&&ft->policy!=1)ft->goal=LS_OPEN_MAX;
    ls_lane_snapshot();
    ls_phase(PH_LANES,"lshr.lanes");
    ft->lane_since=ft->since;
    return 0;
}
static int ls_transient(int rc){
    return rc==S5_NET_ERR_FULL||rc==S5_NET_ERR_AGAIN||rc==S5_NET_ERR_BUSY;
}
/* There is no lane index on the TCP handshake. Like the desktop sender,
 * serialize opens in receiver accept order. Never reissue a queued connect,
 * a refused session, a user invitation or a payload submitted successfully. */
static const char *ls_connect_next(void){
    uint32_t now=sys->tick_ms();
    if(ft->up!=(1u<<ft->count)-1u){
        if(now-ft->lane_since>=5000u)return ls_lane_error(71,0);
        return 0;
    }
    if(ft->count==ft->goal)return 0;
    /* Only the optional staged policy rotates excess lanes. Release one
     * confirmed idle socket, never either of the first two. Drop ownership
     * before close; the SDK may recycle its slot even on a queue error.
     * Reconnect only on a later tick and never after a failed release. */
    unsigned live=0;
    for(unsigned i=0;i<ft->count;i++)live+=ft->conn[i]>=0;
    if(live>=LS_OPEN_MAX){
        if(ft->policy!=1)return ls_lane_error(66,0);
        for(unsigned i=2;i<ft->count;i++){
            int cid=ft->conn[i];
            if(cid<0)continue;
            ft->conn[i]=-1;ft->closed|=1u<<i;
            int rc=net->tcp_close(cid);
            if(rc!=S5_NET_OK)return ls_lane_error(73,rc);
            return 0;
        }
        return ls_lane_error(66,0);
    }
    if(ft->backoff){
        if(now-ft->lane_since>=1200u)return ls_lane_error(67,lane_rc);
        if(now-ft->last_try<60u)return 0;
    }
    int id=net->tcp_connect(chosen_ip,ft->lane_port,ls_lane,(void*)(uintptr_t)generation);
    if(id<0){
        if(!ls_transient(id))return ls_lane_error(67,id);
        if(!ft->backoff){ft->backoff=1;ft->lane_since=now;}
        ft->last_try=now;lane_rc=id;
        return 0;
    }
    ft->backoff=0;ft->lane_since=now;lane_rc=0;
    ft->conn[ft->count++]=id;
    return 0;
}
/* Direct multi-block JPEG uses all connected lanes in parallel mode.
 * The diagnostic fixture has one body block and an empty trailer. Only
 * the trailer can require lane 1. An idle lane may be released by the phone.
 * Never redirect data to a different socket or infer success from EOF. */
static const char *ls_check_closed(void){
    if(!ft->closed||phase>=PH_END)return 0;
    if(ft->closed&~ft->up)return ls_lane_error(68,0);
    if(ft->from_card&&ft->parallel==2){
        /* Do not remap after a failure. Only tolerate closure when all
         * remaining blocks (including EOF) use different lanes. */
        unsigned remain=ft->total-ft->offset;
        unsigned blocks=1u+(remain+LS_JPG_BLOCK-1u)/LS_JPG_BLOCK;
        for(unsigned i=0;i<blocks&&i<ft->count;i++)
            if(ft->closed&(1u<<((ft->segment+i)%ft->count)))return ls_lane_error(69,0);
        return 0;
    }
    unsigned trailer=(ft->parallel==2&&ft->count>1)?2u:1u;
    unsigned required=ft->segment?trailer:(1u|trailer);
    if(ft->closed&required)return ls_lane_error(69,0);
    return 0;
}
static void ls_task_id(void){
    /* Unique request label, never used as key material. Avoid 64-bit division. */
    uint8_t random[8];
    if(!ls_random(random,sizeof(random)))return;
    ft->task[0]='1';
    for(unsigned i=1;i<14;i++)ft->task[i]=(char)('0'+((random[i/2]>>(4*(i&1)))&15)%10);
    ft->task[14]=0;
}
/* Returns null for progress. Terminal outcomes are shown separately. */
static const char *ls_process(unsigned n){
    uint8_t *p=ft->frame;
    if(p[0]==9){
        unsigned pong=ls_ping_reply(p,n,ft->out,sizeof(ft->out));
        if(pong)return ls_queue(&ft->ctl,ft->out,pong)?0:"lshr.ctrl";
    }
    if(phase>=PH_SYNC&&phase<=PH_SERVICE){
        if(phase==PH_MODE&&p[0]==9&&!ft->repeated_sync){
            const uint8_t *msg;
            unsigned len;
            if(ls_hs_unpack(p,n,9,&msg,&len)&&ls_sync_ok(msg,len)){
                ft->repeated_sync=1;
                return 0; /* No new request, deadline extension or phase change. */
            }
        }
        if(!ls_session_read(phase,p,n)){
            last_reason=ls_hs.reason;
            hs_error=ls_hs.detail;
            if(hs_error==27)return "lshr.endpeer";
            if(hs_error==31)return "lshr.visible";
            if(hs_error>=33&&hs_error<=39)return "lshr.handshake";
            if(hs_error==42)return "lshr.noservice";
            return "lshr.protocol";
        }
        if(phase<PH_SERVICE){
            unsigned next=phase+1;
            ls_phase(next,next==2?"lshr.mode":next==3?"lshr.key":"lshr.service");
            if(!ls_request(next))return "lshr.encode";
        }else{
            ls_phase(PH_PROXY,"lshr.proxy");
            if(!ls_request(5)||!ls_send_proxy(ex_start(ft->plain,sizeof(ft->plain))))return "lshr.encode";
        }
        return 0;
    }
    /* Preserve the first wire-format error without storing reply contents. */
    if(n<49||p[0]!=33||p[1]!=4||ex_u16(p+2)!=n){hs_error=50;return "lshr.auth";}
    if(p[4]!=1){hs_error=51;return "lshr.auth";}
    if(!ls_open(ft->plain,p+5,n-5)){hs_error=52;return "lshr.auth";}
    n-=33;
    switch(phase){
    case PH_PROXY:
        ft->channel=ex_channel(ft->plain,n);
        if(!ft->channel)return "lshr.protocol";
        ls_phase(PH_HELLO,"lshr.hello");break;
    case PH_HELLO:
        return ls_lanes(n);
    case PH_INVITE:{
        int r=ex_receipt(ft->plain,n,ft->task);
        if(r!=1)return r==0?"lshr.deny":"lshr.protocol";
        if(!ls_submit(ex_file_start(ft->plain,sizeof(ft->plain),ft->channel,ls_basename(),ft->total),PH_STREAM))return "lshr.encode";
        ft->accepted=1;
        break;
    }
    case PH_STREAM:
        ft->parallel=ex_mode(ft->plain,n);
        if(!ft->accepted||!(ft->parallel==1||ft->parallel==2))return "lshr.protocol";
        ls_phase(PH_PAYLOAD,"lshr.bytes");break;
    case PH_END:
        if(!ex_done(ft->plain,n)||!ft->eof_sent||ft->offset!=ft->total)return "lshr.protocol";
        if(!ls_submit(ex_finish(ft->plain,sizeof(ft->plain),ft->channel,ft->task),PH_CONFIRM))return "lshr.encode";
        break;
    case PH_CONFIRM:
        if(ex_complete(ft->plain,n,ft->task)!=1)return "lshr.nack";
        if(ft->from_card)photo_pct=100;
        return "lshr.done";
    default:return "lshr.protocol";
    }
    return 0;
}
/* A small bounded read per network tick. The file must remain the one
 * named in the on-camera confirmation and announced in the invitation. */
/* Consent can take seconds. Check just the selected directory once more
 * after phone approval, before opening the file. No nested FS calls. */
static int ls_match_entry(const S5DirEntry *e,void *ctx){
    if(lspl_cmp(e->name,selected_photo.name))return 1;
    uint32_t date,time;
    lspl_stamp(e,&date,&time);
    *(int*)ctx=!(e->attr&~(S5_DIR_ATTR_ARCHIVE|S5_DIR_ATTR_RDONLY))&&
        e->size==selected_photo.size&&date==selected_photo.date&&time==selected_photo.time;
    return 0;
}
static int ls_still_selected(void){
    char dir[17];int match=0;
    lspl_copy(dir,selected_photo.path,16);dir[16]=0;
    return photo_fs->dir_list(dir,ls_match_entry,&match)>=0&&match;
}
static int ls_size_matches(void){
    uint64_t size=0;
    return photo_fs->size64(ft->fd,&size)==0&&size==ft->total;
}
static const char *ls_block(void){
    if(!ft->accepted||phase!=PH_PAYLOAD||ft->eof_sent||ft->offset>ft->total)return "lshr.protocol";
    unsigned len=ft->total-ft->offset;
    if(len>LS_JPG_BLOCK)len=LS_JPG_BLOCK;
    if(ft->from_card){
        if(!ft->file_open){
            if(ls_panel&&ls_auto_file&&!ls_frame_current())return "lshr.pickagain";
            if(!ls_still_selected())return "lshr.moved";
            if(ft->offset||!len||photo_fs->open(selected_photo.path,S5_FOPEN_READ,&ft->fd)!=0)
                return "lshr.fileread";
            ft->file_open=1;
            if(!ls_size_matches())return "lshr.sizebad";
        }
        if(len){
            if(photo_fs->read(ft->fd,ft->block,len)!=len)return "lshr.fileread";
            if(!ft->offset&&(len<4||ft->block[0]!=255||ft->block[1]!=216||ft->block[2]!=255))
                return "lshr.badjpg";
        }else{
            if(!ls_size_matches())return "lshr.sizebad";
            ls_close_photo();
        }
    }else if(len)memcpy(ft->block,photo_sample,len);
    unsigned tail=ex_file_metadata(ft->block+len,sizeof(ft->block)-len,ft->offset,len,ft->total);
    if(!tail)return "lshr.encode";
    unsigned n=len+tail;
    uint8_t *w=ft->sealed;
    if(!ls_sample_seal(ft->key,w+10,ft->block,n))return "lshr.encode";
    /* 10-byte transport header, 12-byte IV, 16-byte tag, ciphertext. */
    memset(w,0,6);ex_put32(w+6,n+28);
    uint8_t tag[16];memcpy(tag,w+22+n,16);
    memmove(w+38,w+22,n);memcpy(w+22,tag,16);
    ft->at=0;ft->wire_n=n+38;ft->body_len=len;
    return 0;
}
static const char *ls_payload(void){
    if(!ft->accepted||ft->eof_sent||!ft->count)return "lshr.protocol";
    if(!ft->wire_n){
        const char *err=ls_block();
        if(err)return err;
    }
    /* Direct JPEG mode rotates through the actual live connections in
     * original order. A receiver requiring eight distinct concurrent
     * sockets may decline or time out. Never report success without ACK. */
    unsigned lanes=ft->from_card?ft->count:ft->requested;
    unsigned lane=ft->parallel==2?ft->segment%lanes:0;
    if(lane>=ft->count)return ls_lane_error(66,0);
    unsigned n=ft->wire_n-ft->at;
    if(!ft->from_card&&n>4096)n=4096;
    if(ft->conn[lane]<0)return ls_lane_error(69,0);
    if(pending_cancel||!ls_foreground())return "lshr.stop";
    int r=net->tcp_send(ft->conn[lane],ft->sealed+ft->at,n);
    if(ls_transient(r)){lane_rc=r;return 0;}
    if(r<=0||(unsigned)r>n)return ls_lane_error(70,r);
    lane_rc=0;
    ft->since=sys->tick_ms();
    ft->at+=(unsigned)r;
    if(ft->at==ft->wire_n){
        ft->wire_n=0;
        ft->segment++;
        if(!ft->body_len){
            ft->eof_sent=1;
            ls_phase(PH_END,"lshr.confirm");
        }else{
            ft->offset+=ft->body_len;
            if(ft->from_card)photo_pct=(ft->offset*99u)/ft->total;
        }
    }
    return 0;
}

static void ls_update(void *ctx,int32_t id,uint32_t ev,uint32_t ip,uint16_t port,const uint8_t *p,uint32_t len){
    if((uintptr_t)ctx!=generation||id!=sock||!transfer_active||!ft){
        if(ev==S5_NET_EV_TICK&&id!=sock&&id>=0)net->udp_close(id);
        return;
    }
    if(ev==S5_NET_EV_CLOSED){sock=-1;ls_stop("lshr.fail",1);return;}
    if(pending_cancel||!ls_foreground()){ls_stop("lshr.stop",1);return;}
    uint32_t now=sys->tick_ms();alive_ms=now;
    unsigned budget=phase==PH_INVITE?40000u:phase==PH_OPEN?2500u:phase==PH_LANES?25000u:phase==PH_PAYLOAD&&ft->from_card?15000u:8500u;
    if(now-ft->started>=(ft->from_card?480000u:85000u)||now-ft->since>=budget){
        const char *msg=phase==PH_LANES?ls_lane_error(71,0):
                        phase==PH_PAYLOAD?ls_lane_error(72,lane_rc):
                        phase==PH_INVITE&&ft->requested>LS_OPEN_MAX?ls_lane_error(74,0):"lshr.deadline";
        ls_stop(msg,1);return;
    }
    if(ev==S5_NET_EV_UDP_RECV){
        if(ip==chosen_ip&&port==chosen.port&&phase!=PH_OPEN&&!ls_input(&ft->ctl,p,len))ls_stop("lshr.ctrl",1);
        return;
    }
    if(ev!=S5_NET_EV_TICK)return;
    if(problem()){ls_stop("lshr.lost",1);return;}
    if(phase==PH_OPEN){
        if(!net->udp_get_port(id))return;
        ls_phase(PH_SYNC,"lshr.sync");
        if(!ls_request(1)){ls_stop("lshr.encode",1);return;}
    }
    int n=ls_pop(&ft->ctl,ft->frame);
    if(n<0){ls_stop("lshr.ctrl",1);return;}
    if(n){
        const char *error=ls_process((unsigned)n);
        if(error){ls_stop(error,1);return;}
    }
    const char *tcp_error=ls_check_closed();
    if(!tcp_error&&phase==PH_LANES)tcp_error=ls_connect_next();
    if(tcp_error){ls_stop(tcp_error,1);return;}
    if(phase==PH_LANES)ls_lane_snapshot();
    if(phase==PH_LANES&&ft->count==ft->goal&&ft->count&&ft->up==(1u<<ft->count)-1u){
        if(ft->requested>LS_OPEN_MAX&&(ft->closed&3u)){ls_stop(ls_lane_error(69,0),1);return;}
        ls_task_id();
        if(!ft->task[0]||!ls_submit(ex_file_invite(ft->plain,sizeof(ft->plain),ft->channel,ft->task,ls_basename(),ft->total),PH_INVITE)){
            ls_stop("lshr.encode",1);return;
        }
    }
    if(phase==PH_PAYLOAD){
        const char *err=ls_payload();
        if(err){ls_stop(err,1);return;}
    }
    if(!ls_flush(&ft->ctl,now)){
        const char *msg=phase==PH_INVITE&&ft->requested>LS_OPEN_MAX?ls_lane_error(75,0):"lshr.ctrl";
        ls_stop(msg,1);return;
    }
    ls_committed();
}
static void ls_begin(void){
    verify_peer=0;
    if(!HAS(tcp_connect)||!HAS(tcp_close)||!HAS(tcp_send)||!ls_heap||
       ls_heap->struct_size<offsetof(S5HeapSvc,free)+sizeof(ls_heap->free)||
       !ls_heap->alloc||!ls_heap->free){finish("lshr.missing",1);return;}
    int dns=sock;sock=-1;
    if(net->udp_close(dns)!=S5_NET_OK){finish("lshr.clean",0);return;}
    if(problem()||!chosen_ip||chosen.port<1024||chosen.port>65535||chosen.port==5353||
       (chosen_ip>>24)!=target||target<2||target>31){finish("lshr.changed",0);return;}
    if(!ls_seed()){chosen_ip=0;finish("lshr.entropy",0);return;}
    ft=ls_heap->alloc(sizeof(*ft),32);
    if(!ft){chosen_ip=0;finish("lshr.nomem",0);return;}
    memset(ft,0,sizeof(*ft));
    for(unsigned j=0;j<32;j++)ft->digest[j]=ls_executable_id[j];
    ls_session_reset();
    ft->policy=ls_panel?0:(uint8_t)lane_mode;
    ft->from_card=photo_pending?1:0;
    photo_pending=0;
    if(ft->from_card&&(ft->policy!=0||!photo_fs_ready()||selected_photo.size<4||
       selected_photo.size>LSPL_MAX_BYTES||!ex_jpg_name(selected_photo.name))){
        ls_stop("lshr.moved",0);return;
    }
    ft->total=ft->from_card?selected_photo.size:EX_SAMPLE_SIZE;
    photo_progress=ft->from_card;photo_pct=0;
    ls_hs.single_link=ft->policy==2;
    transfer_active=1;phase=PH_OPEN;
    ft->since=ft->started=alive_ms=sys->tick_ms();
    stage_name="lshr.open";result="lshr.running";
    ++generation;
    sock=net->udp_open(0,0,ls_update,(void*)(uintptr_t)generation);
    if(sock<0){ls_stop("lshr.fail",0);return;}
    redraw();
}
static void ls_deinit(const S5PluginCtx *ctx,s5_deinit_reason_t reason){
    (void)ctx;
    /* The SDK releases registered per-owner network slots and deferred jobs. */
    if(reason==S5_DEINIT_UNLOAD)ls_release(0);
    else {
        /* dram_sleep runs after SD unmount. No FS, heap or network service. */
        transfer_active=photo_pending=dialog_active=0;
        if(ft){lsc_zero(ft,sizeof(*ft));ft=0;}
        ls_session_reset();
    }
    ls_crypto_shutdown();
}
