/* SPDX-License-Identifier: MIT
 * Synthetic Lab plugin, NetSvc, clock, registration and HUD surface. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "s5_plugin_abi.h"
static uint32_t now,draws,invalidations;
static uint8_t state;
static S5NetStatus status;
static int8_t locked,denied;
static int32_t s_enable_ap;
static uint8_t s_deinited,s_ap_net_held,lsw_ap_only;
static void *s_http;
static struct {
    uint8_t ap_req_pending,bt_active,net_held,wifi_band_dirty,ble_connected;
    char wifi_ssid[16],wifi_psk[12];
} s_ble;
static uint8_t image[222][222];
static const S5CoreApi *s_api;
static int lab_state_trylock(uint32_t count){
    assert(!count&&!locked);
    if(denied)return 0;
    return locked=1;
}
static void lab_state_unlock(void){assert(locked);locked=0;}
static int lab_apply_ap(int enable){(void)enable;assert(0);return -1;}
#define LS_LAB_PROVIDER 1
#define LS_LAB_QR 1
#define LS_LAB_GATE 1
static unsigned mock_state(void){return state;}
#define LSW_AP_STATE() mock_state()
#include "share_wifi.h"
static int get_status(S5NetStatus *out){*out=status;return 0;}
static uint32_t tick(void){return now;}
static void invalidate(void){invalidations++;}
static void rect(int32_t x,int32_t y,int32_t w,int32_t h,int32_t r,uint32_t rgba){
    assert(!r&&!locked&&x>=321&&y>=72&&w>0&&h>0&&x+w<=321+222&&y+h<=72+222);
    assert(rgba==0x000000ffu||rgba==0xffffffffu);
    assert((x-321)%6==0&&(y-72)%6==0&&w%6==0&&h%6==0);
    if(!draws)assert(w==222&&h==222&&rgba==0xffffffffu);
    draws++;
    for(int32_t j=0;j<h;j++)for(int32_t i=0;i<w;i++)
        image[y-72+j][x-321+i]=(uint8_t)(rgba==0x000000ffu);
}
static const S5CoreApi api={.gfx_fill_rrect=rect,.ui_invalidate=invalidate,.net_get_status=get_status,.tick_ms=tick};
static const LsQrSvc *qr;
static const LsWifiSvc *wifi;
static void check_name(const char *expected){
    assert(wifi&&wifi->struct_size==sizeof(LsWifiNamed));
    const LsWifiNamed *named=(const LsWifiNamed *)wifi;
    assert(named->public_name);
    char dst[15];memset(dst,0x2e,sizeof(dst));
    assert(named->public_name(NULL,14)<0);
    assert(named->public_name(dst,0)<0&&dst[0]==0x2e);
    assert(named->public_name(dst,13)<0&&!dst[0]&&dst[13]==0x2e);
    int rc=named->public_name(dst,14);
    assert(dst[14]==0x2e&&dst[13]==0&&!locked);
    if(expected)assert(!rc&&!strcmp(dst,expected));
    else assert(rc<0&&!dst[0]);
}
static int regsvc(uint32_t id,uint32_t version,const void *ptr){
    assert(version==1&&ptr);
    if(id==LS_QR_ID)qr=ptr;
    else{assert(id==LS_WIFI_ID);wifi=ptr;}
    return 0;
}
static void empty(void){
    assert(!lsq_visible&&!lsq_since&&!locked);
    for(unsigned i=0;i<29;i++)assert(!lsqr_rows[i]);
    draws=0;qr->draw(321,72);assert(draws==0);
}
static void verify(void){
    memset(image,0x55,sizeof(image));draws=0;
    qr->draw(321,72);assert(draws>50&&draws<400);
    for(unsigned y=0;y<222;y++)for(unsigned x=0;x<222;x++){
        unsigned expected=(unsigned)ls_qr_get(x/6-4u,y/6-4u);
        assert(image[y][x]==expected);
    }
}
int main(void){
    S5PluginCtx ctx={.register_service=regsvc};
    s_api=&api;
    assert(lsq_publish(0)<0&&lsq_publish(&ctx)==0&&qr);
    assert(ls_wifi_publish(&ctx)==0&&wifi&&wifi->version==1);
    check_name(0);
    assert(qr->version==1&&qr->struct_size==sizeof(*qr)&&qr->show&&qr->draw);
    strcpy(s_ble.wifi_ssid,"LUMIX-S5-11F9");
    strcpy(s_ble.wifi_psk,"00660435");
    assert(lsw_prepare_name()&&!strcmp(lsw_ssid(),"LUMIX-S5-11F9"));
    assert(!strcmp(lsw_share_ssid,"SHARE-S5-11F9"));
    s_ble.wifi_ssid[9]='X';assert(!lsw_prepare_name());s_ble.wifi_ssid[9]='1';
    s_ble.wifi_psk[2]='a';assert(!lsw_prepare_name());s_ble.wifi_psk[2]='6';
    assert(lsw_prepare_name());
    empty();assert(qr->show(1));empty();
    s_enable_ap=1;s_ap_net_held=1;
    assert(qr->show(1));empty();
    assert(lsw_ap_conflict());status.enabled=1;
    assert(!lsw_ap_conflict());status.active_conns=1;
    assert(lsw_ap_conflict());status.active_conns=0;state=1;
    assert(lsw_ap_conflict());state=2;
    assert(lsw_ap_conflict());state=0;
    assert(!lsw_ap_repeat(36,0));
    lsw_ap_sent(36,0);
    assert(lsw_ap_repeat(36,0)&&!lsw_ap_repeat(6,0)&&!lsw_ap_repeat(36,1));
    state=1;assert(lsw_ap_repeat(36,0));
    status=(S5NetStatus){.enabled=1,.linux_ready=1,.wifi_up=1,.if_name="ap0",.ipv4_be=LS_WIFI_AP};
    assert(!lsw_ap_sample(&status));now+=2000;
    assert(!lsw_ap_sample(&status)&&!lsw_ap_ready()&&qr->show(1));
    check_name(0);
    state=2;
    assert(!lsw_ap_sample(&status));now+=399;
    assert(!lsw_ap_sample(&status)&&!lsw_ap_ready()&&qr->show(1));now++;
    assert(lsw_ap_sample(&status)&&lsw_ap_ready()&&lsw_ap_repeat(36,0));
    check_name("LUMIX-S5-11F9");
    denied=1;check_name(0);denied=0;
    status.ipv4_be++;check_name(0);status.ipv4_be--;
    s_ble.ap_req_pending=1;check_name(0);s_ble.ap_req_pending=0;
    assert(!qr->show(1));state=1;lsq_tick();empty();
    assert(lsw_ap_sample(&status)&&!lsw_ap_ready());
    state=3;assert(!lsw_ap_repeat(36,0));lsw_ap_sent(36,0);assert(lsw_ap_repeat(36,0));
    state=0;now=0xfffffe20u;
    assert(!lsw_ap_sample(&status));now+=899;
    assert(!lsw_ap_sample(&status)&&!lsw_ap_ready());now++;
    assert(lsw_ap_sample(&status)&&lsw_ap_ready());
    assert(lsw_ap_sample(0)&&!lsw_ap_ready());
    state=2;assert(!lsw_ap_sample(&status));now+=500;
    assert(lsw_ap_sample(&status)&&lsw_ap_ready());
    assert(invalidations==1);invalidations=0;
    puts("PASS Lab AP race, same request reuse, changed band/security, pending/failed/legacy daemon, delayed QR");
    assert(qr->show(2));empty();
    denied=1;assert(qr->show(1));empty();denied=0;
    s_deinited=1;assert(qr->show(1));empty();s_deinited=0;
    s_ble.bt_active=1;assert(qr->show(1));empty();
    s_http=&ctx;assert(!qr->show(1));verify();assert(!qr->show(0));
    s_ble.ble_connected=1;assert(qr->show(1));empty();
    s_ble.ble_connected=0;s_http=0;s_ble.bt_active=0;
    s_ble.wifi_psk[4]=';';assert(qr->show(1));empty();s_ble.wifi_psk[4]='0';
    status.ipv4_be++;assert(qr->show(1));empty();status.ipv4_be--;
    assert(!qr->show(1));verify();assert(!qr->show(0));empty();
    now=0xfffffe20u;assert(!qr->show(1));now+=29999;lsq_tick();verify();
    now++;lsq_tick();empty();assert(invalidations==1);
    assert(!qr->show(1));now+=30000;qr->draw(321,72);empty();
    assert(!qr->show(1));status.wifi_up=0;qr->draw(321,72);empty();status.wifi_up=1;
    assert(!qr->show(1));s_enable_ap=0;lsq_tick();empty();s_enable_ap=1;
    lsw_ap_only=1;
    check_name(0);
    assert(!strcmp(lsw_ssid(),"SHARE-S5-11F9")&&!lsw_ap_repeat(36,0));
    assert(qr->show(1));empty();
    lsw_ap_sent(36,1);assert(!lsw_ap_sample(&status));now+=1000;
    assert(lsw_ap_sample(&status)&&lsw_ap_repeat(36,1));
    check_name("SHARE-S5-11F9");
    assert(!qr->show(1));draws=0;
    qr->draw(-1,0);qr->draw(739,419);assert(!draws);verify();
    lsq_reset();empty();
    lsw_ap_only=0;lsw_ap_forget();
    check_name(0);
    assert(!strcmp(lsw_ssid(),"LUMIX-S5-11F9")&&qr->show(1));empty();
    puts("PASS LSQ1 explicit display, 222x222 pixels, AP ownership, 30s wraparound expiry, early close and inactive cleanup");
    return 0;
}
