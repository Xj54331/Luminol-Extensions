/* SPDX-License-Identifier: MIT
 * Optional LUMIX Lab service. Only an explicit user action may call request.
 * All AP state, settings, references and credentials remain owned by Lab.
 * No API here for stop, restart, credential extraction or configuration. */
#ifndef LS_SHARE_WIFI_H
#define LS_SHARE_WIFI_H
#include <stddef.h>
#include "s5_plugin_abi.h"

#define LS_QR_ID 0x3151534cu /* "LSQ1". Optional display-only service. */
typedef struct {
    uint32_t version,struct_size;
    int (*show)(int visible);
    void (*draw)(int x,int y);
} LsQrSvc;

#define LS_WIFI_ID 0x3157534cu  /* "LSW1" */
#define LS_WIFI_AP 0x0136a8c0u  /* 192.168.54.1 on ap0 */
typedef struct {
    uint32_t version,struct_size;
    int (*request)(void);
} LsWifiSvc;
/* Optional trailing method of LSW1. Check base.struct_size first. */
typedef struct {
    LsWifiSvc base;
    int (*public_name)(char *out,uint32_t cap);
} LsWifiNamed;

enum {
    LSW_IDLE=1,LSW_PENDING=2,LSW_READY=3,LSW_WRONG=4
};

/* The daemon restarts an AP whenever it receives START_AP. An existing
 * network with no address might still be starting or owned by another
 * plugin. Fail closed in that case rather than replaying START_AP. */
static inline int lsw_observe(int (*get_status)(S5NetStatus *)){
    S5NetStatus st={0};
    if(!get_status)return S5_NET_ERR_INVAL;
    int rc=get_status(&st);
    if(rc!=S5_NET_OK)return rc<0?rc:S5_NET_ERR_IO;
    if(st.wifi_up||st.ipv4_be){
        if(st.ipv4_be!=LS_WIFI_AP||st.if_name[0]!='a'||st.if_name[1]!='p'||
           st.if_name[2]!='0'||st.if_name[3])return LSW_WRONG;
        return st.enabled&&st.linux_ready&&st.wifi_up?LSW_READY:S5_NET_ERR_BUSY;
    }
    if(st.enabled||st.linux_ready||st.active_conns||st.if_name[0])return S5_NET_ERR_BUSY;
    return LSW_IDLE;
}

/* Call once from a user-triggered deferred job. For readiness polling use
 * get_status alone. Never treat a successful enqueue as a connected phone. */
static inline const char *ls_wifi_request(const S5NetSvc *net,const LsWifiSvc *lab){
    if(!net||net->struct_size<offsetof(S5NetSvc,get_status)+sizeof(net->get_status)||
       !net->get_status)return "lshr.missing";
    int rc=lsw_observe(net->get_status);
    if(rc==LSW_IDLE){
        if(!lab||lab->version!=1u||lab->struct_size<sizeof(LsWifiSvc)||!lab->request)
            return "lshr.down";
        rc=lab->request();
    }
    switch(rc){
    case LSW_READY:return 0;
    case LSW_PENDING:return "lshr.waking";
    case LSW_WRONG:return "lshr.wrong";
    case S5_NET_ERR_NO_DAEMON:return "lshr.daemon";
    case S5_NET_ERR_BUSY:return "lshr.busy";
    default:return "lshr.error";
    }
}

#ifdef LS_LAB_PROVIDER
#ifdef LS_LAB_GATE
/* An independent network profile for FN2 cold starts. The original Lab
 * credentials are immutable, and a normal Lab AP is always reused as-is.
 * Only the non-secret public name is cached; PSK stays in Lab. */
static char lsw_share_ssid[16];
static int lsw_name_valid(const char *p,const char *prefix){
    for(unsigned i=0;i<9;i++)if(p[i]!=prefix[i])return 0;
    for(unsigned i=9;i<13;i++)
        if(!((p[i]>='0'&&p[i]<='9')||(p[i]>='A'&&p[i]<='F')))return 0;
    return !p[13];
}
static int lsw_prepare_name(void){
    static const char prefix[]="SHARE-S5-";
    const char *p=s_ble.wifi_ssid;
    if(!lsw_name_valid(p,"LUMIX-S5-")||s_ble.wifi_psk[8])return 0;
    for(unsigned i=0;i<8;i++)
        if(s_ble.wifi_psk[i]<'0'||s_ble.wifi_psk[i]>'9')return 0;
    for(unsigned i=0;i<9;i++)lsw_share_ssid[i]=prefix[i];
    for(unsigned i=9;i<=13;i++)lsw_share_ssid[i]=p[i];
    return 1;
}
static const char *lsw_ssid(void){
    return lsw_ap_only?lsw_share_ssid:s_ble.wifi_ssid;
}
/* Lab's Linux helper tears down the old AP (including DHCP leases) on
 * every AP command. Keep a fingerprint of the request accepted by NET,
 * not the actual radio band: an automatic fallback to 2.4 GHz is valid.
 * Nothing here stores credentials or alters the user's chosen profile. */
static struct {
    uint32_t sent,observed;
    uint8_t owned,channel,wpa2,sharing,sampling,ready;
} lsw_gate;

#ifndef LSW_AP_STATE
static uint8_t lsw_ap_state(void){
    const volatile S5NetShmHdr *sh=(const volatile S5NetShmHdr *)(uintptr_t)S5_NET_SHM_PHYS_ADDR;
    if(sh->magic!=S5_NET_SHM_MAGIC||sh->version!=S5_NET_SHM_VERSION)return 0;
    return sh->ap_state;
}
#define LSW_AP_STATE() lsw_ap_state()
#endif

static void lsw_ap_forget(void){
    lsw_gate.owned=lsw_gate.sampling=lsw_gate.ready=0;
    lsw_gate.channel=lsw_gate.wpa2=lsw_gate.sharing=0;
    lsw_gate.sent=lsw_gate.observed=0;
}
static void lsw_ap_sent(uint8_t channel,uint8_t wpa2){
    lsw_ap_forget();
    lsw_gate.channel=channel;
    lsw_gate.wpa2=wpa2;
    lsw_gate.sharing=lsw_ap_only;
    lsw_gate.sent=s_api->tick_ms();
    lsw_gate.owned=1;
}
static int lsw_ap_repeat(uint8_t channel,uint8_t wpa2){
    if(!s_enable_ap||!s_ap_net_held||!lsw_gate.owned||lsw_ap_only!=lsw_gate.sharing||
       channel!=lsw_gate.channel||wpa2!=lsw_gate.wpa2)return 0;
    /* A failed operation may be retried by another explicit request.
     * The previous failure byte can linger while a new start is queued. */
    return LSW_AP_STATE()!=3u||(uint32_t)(s_api->tick_ms()-lsw_gate.sent)<1500u;
}
/* Second observation after taking our NET reference. A concurrent user
 * may have claimed the interface between the idle check and that call. */
static int lsw_ap_conflict(void){
    S5NetStatus st={0};
    if(!s_api->net_get_status||s_api->net_get_status(&st)!=S5_NET_OK||!st.enabled||
       st.wifi_up||st.ipv4_be||st.if_name[0]||st.active_conns)return 1;
    unsigned state=LSW_AP_STATE();
    return state==1u||state==2u;
}
/* The radio advertises its SSID before interface setup and DHCP launch.
 * Heartbeats observe ap0 with a valid IPv4 twice, separated in time.
 * Legacy v2 daemons have a zero telemetry byte. This is never proof of a
 * client lease: only discovery of a receiver can establish reachability. */
static int lsw_ap_sample(const S5NetStatus *st){
    unsigned ast=LSW_AP_STATE();
    unsigned old=lsw_gate.ready;
    if(!lsw_gate.owned||!s_enable_ap||!s_ap_net_held||!st||
       !st->enabled||!st->linux_ready||!st->wifi_up||st->ipv4_be!=LS_WIFI_AP||
       st->if_name[0]!='a'||st->if_name[1]!='p'||st->if_name[2]!='0'||st->if_name[3]||
       (ast!=0u&&ast!=2u)){
        lsw_gate.ready=lsw_gate.sampling=0;
    }else{
        uint32_t now=s_api->tick_ms();
        if(!lsw_gate.sampling){
            lsw_gate.observed=now;lsw_gate.sampling=1;
        }
        lsw_gate.ready=(uint32_t)(now-lsw_gate.observed)>=(ast==2u?400u:900u);
    }
    return lsw_gate.ready!=old;
}
static int lsw_ap_ready(void){
    unsigned ast=LSW_AP_STATE();
    return lsw_gate.owned&&lsw_gate.ready&&(ast==0u||ast==2u);
}
static int lsw_public_name(char *out,uint32_t cap){
    if(!out||!cap)return -1;
    for(unsigned i=0;i<14u&&i<cap;i++)out[i]=0;
    if(cap<14u||!s_api||s_deinited||!lab_state_trylock(0u))return -1;
    int rc=-1;
    const char *p=lsw_ssid();
    if(s_enable_ap&&s_ap_net_held&&!s_deinited&&!s_ble.ap_req_pending&&
       !s_ble.wifi_band_dirty&&lsw_gate.sharing==lsw_ap_only&&
       lsw_ap_ready()&&lsw_observe(s_api->net_get_status)==LSW_READY&&
       lsw_name_valid(p,lsw_ap_only?"SHARE-S5-":"LUMIX-S5-")){
        for(unsigned i=0;i<13;i++)out[i]=p[i];
        rc=0;
    }
    lab_state_unlock();
    return rc;
}
#endif
#ifdef LS_LAB_QR
#include "ls_qr.h"
static uint8_t lsq_visible;
static uint32_t lsq_since;
static void lsq_reset(void){
    lsq_visible=0;
    lsq_since=0;
    ls_qr_clear();
}
static int lsq_owner(void){
#ifdef LS_LAB_GATE
    if(!lsw_ap_ready()||lsw_ap_only!=lsw_gate.sharing||s_ble.ble_connected)return 0;
    /* Manual Lab also advertises BLE. A listener with no connected peer
     * does not prevent showing that AP's own QR on explicit request. */
    if((s_ble.bt_active||s_ble.net_held)&&(lsw_ap_only||!s_http))return 0;
#else
    if(s_ble.bt_active||s_ble.net_held)return 0;
#endif
    return s_api&&!s_deinited&&s_api->tick_ms&&s_api->gfx_fill_rrect&&
           s_enable_ap&&s_ap_net_held&&
           !s_ble.ap_req_pending&&!s_ble.wifi_band_dirty;
}
/* Called by Lab's existing scheduler, even if the HUD closed abnormally.
 * Also gate draw directly so a late scheduler callback cannot extend TTL. */
static void lsq_tick(void){
    if(!lsq_visible)return;
    if(!lsq_owner()||(uint32_t)(s_api->tick_ms()-lsq_since)>=30000u){
        lsq_reset();
        if(s_api&&!s_deinited&&s_api->ui_invalidate)s_api->ui_invalidate();
    }
}
static int lsq_show(int visible){
    lsq_reset();
    if(!visible)return 0;
    if(visible!=1||!lsq_owner()||!lab_state_trylock(0u))return -1;
#ifdef LS_LAB_GATE
    const char *ssid=lsw_ssid();
#else
    const char *ssid=s_ble.wifi_ssid;
#endif
    if(lsq_owner()&&lsw_observe(s_api->net_get_status)==LSW_READY&&
       ls_qr_make(ssid,s_ble.wifi_psk)){
        lsq_since=s_api->tick_ms();
        lsq_visible=1;
    }
    lab_state_unlock();
    return lsq_visible?0:-1;
}
static void lsq_draw(int x,int y){
    if(!lsq_visible)return;
    if(!lsq_owner()||(uint32_t)(s_api->tick_ms()-lsq_since)>=30000u||
       lsw_observe(s_api->net_get_status)!=LSW_READY){
        lsq_reset();return;
    }
    if((unsigned)x>960u-222u||(unsigned)y>640u-222u)return;
    /* Exact 6 px modules + 4 white modules per edge. Combine dark runs
     * horizontally so rendering needs no heap or bitmap scratch surface. */
    s_api->gfx_fill_rrect(x,y,222,222,0,0xffffffffu);
    for(unsigned row=0;row<LS_QR_SIDE;row++){
        unsigned col=0;
        while(col<LS_QR_SIDE){
            if(!ls_qr_get(col,row)){++col;continue;}
            unsigned start=col++;
            while(ls_qr_get(col,row))++col;
            s_api->gfx_fill_rrect(x+24+(int)start*6,y+24+(int)row*6,
                (int)(col-start)*6,6,0,0x000000ffu);
        }
    }
}
static int lsq_publish(const S5PluginCtx *ctx){
    static const LsQrSvc svc={1u,sizeof(LsQrSvc),lsq_show,lsq_draw};
    if(!ctx||!ctx->register_service)return -1;
    return ctx->register_service(LS_QR_ID,1u,&svc);
}
#endif
/* Compiled only inside Lab, next to lab_on_register. This uses the very
 * same AP parameters as the non-persistent independent-AP toggle.
 * The generated Lab copy skips HTTP, BLE and gallery work while lsw_ap_only
 * is set. Only Lab's regular manual OFF switch tears down the AP. */
static int lsw_lab_request(void){
    if(!s_api||s_deinited||!s_api->net_get_status||!s_api->net_set_enabled||
       !s_api->net_wifi_ctrl)return S5_NET_ERR_IO;
    if(!lab_state_trylock(0u))return S5_NET_ERR_BUSY;
    int rc=lsw_observe(s_api->net_get_status);
    if(rc==LSW_IDLE){
        if(s_enable_ap||s_ap_net_held||s_ble.ap_req_pending||s_ble.wifi_band_dirty||
           s_ble.bt_active||s_ble.net_held||s_http||s_deinited)rc=S5_NET_ERR_BUSY;
#ifdef LS_LAB_GATE
        else if(!lsw_prepare_name())rc=S5_NET_ERR_INVAL;
#endif
        else {
            lsw_ap_only=1u;
            rc=lab_apply_ap(1);
            if(rc==0){
                s_enable_ap=1;
                rc=LSW_PENDING;
            }else{
                lsw_ap_only=0u;
                if(rc==-4)rc=S5_NET_ERR_BUSY; /* Lab's stock Wi-Fi/BT conflict. */
                else if(rc!=S5_NET_ERR_NO_DAEMON)rc=S5_NET_ERR_IO;
            }
        }
    }
    lab_state_unlock();
    return rc;
}
static int ls_wifi_publish(const S5PluginCtx *ctx){
#ifdef LS_LAB_GATE
    static const LsWifiNamed svc={{1u,sizeof(LsWifiNamed),lsw_lab_request},lsw_public_name};
#else
    static const LsWifiSvc svc={1u,sizeof(LsWifiSvc),lsw_lab_request};
#endif
    /* Registry reclaims this table only after consumers are released. */
    if(!ctx||!ctx->register_service)return -1;
    return ctx->register_service(LS_WIFI_ID,1u,&svc);
}
#endif
#endif
