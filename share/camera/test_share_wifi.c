/* SPDX-License-Identifier: MIT
 * No hardware, network, storage or credentials. The real SDK service table
 * is used with stubbed observations and a counting Lab activation function. */
#include "s5_plugin_abi.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static S5NetStatus status[2];
static unsigned calls,requests,registered,registration_busy;
static int failure[2],apply_rc,changed_during_start;
static void *s_http;
static int32_t s_enable_ap;
static uint8_t s_deinited,s_ap_net_held,lsw_ap_only,locked;
static int lab_state_trylock(uint32_t spins){assert(!spins);if(locked)return 0;locked=1;return 1;}
static void lab_state_unlock(void){assert(locked);locked=0;}
static struct { uint8_t ap_req_pending,bt_active,net_held,wifi_band_dirty; } s_ble;
static const S5CoreApi *s_api;
static int lab_apply_ap(int enable);

#define LS_LAB_PROVIDER 1
#include "share_wifi.h"

static const LsWifiSvc *service;
static int publish(uint32_t id,uint32_t ver,const void *table){
    assert(id==LS_WIFI_ID&&ver==1u&&table);
    ++registered;
    if(registration_busy)return -1;
    service=table;
    return 0;
}
static int read_status(S5NetStatus *out){
    unsigned i=calls?1:0;
    ++calls;
    *out=status[i];
    return failure[i];
}
static int forbidden_enable(int value){(void)value;assert(0);return -1;}
static int forbidden_ap(const S5NetWifiCtrlReq *req){(void)req;assert(0);return -1;}
static int lab_apply_ap(int enable){
    assert(enable==1&&!s_enable_ap&&!s_ap_net_held&&locked&&lsw_ap_only);
    ++requests;
    assert(service->request()==S5_NET_ERR_BUSY);
    if(changed_during_start)s_ap_net_held=1;
    return apply_rc;
}
static S5NetSvc net={
    .version=1,.struct_size=sizeof(net),.get_status=read_status,
    .set_enabled=forbidden_enable,.wifi_ctrl=forbidden_ap
};
static const S5CoreApi api={
    .net_get_status=read_status,.net_set_enabled=forbidden_enable,.net_wifi_ctrl=forbidden_ap
};
static void reset(void){
    s_api=&api;
    s_ble.ap_req_pending=s_ble.bt_active=s_ble.net_held=0;
    assert(!locked);s_deinited=lsw_ap_only=s_ble.wifi_band_dirty=s_ap_net_held=0;
    s_http=0;
    s_enable_ap=failure[0]=failure[1]=apply_rc=changed_during_start=0;
    calls=requests=0;
    memset(status,0,sizeof(status));
}
static void result(const LsWifiSvc *provider,const char *expected,unsigned starts){
    const char *text=ls_wifi_request(&net,provider);
    assert(expected?(text&&!strcmp(text,expected)):!text);
    assert(requests==starts);
}
int main(void){
    S5PluginCtx ctx={.register_service=publish};
    reset();
    assert(ls_wifi_publish(0)<0);
    registration_busy=1;
    assert(ls_wifi_publish(&ctx)<0&&!service);
    registration_busy=0;
    assert(ls_wifi_publish(&ctx)==0&&service&&registered==2&&!calls&&!requests);
    assert(service->version==1&&service->struct_size==sizeof(*service));
    result(0,"lshr.down",0);
    LsWifiSvc bad=*service;
    bad.version=2;result(&bad,"lshr.down",0);
    bad=*service;bad.struct_size=8;result(&bad,"lshr.down",0);
    bad=*service;bad.request=0;result(&bad,"lshr.down",0);
    net.struct_size=offsetof(S5NetSvc,get_status);result(service,"lshr.missing",0);
    net.struct_size=sizeof(net);
    assert(!strcmp(ls_wifi_request(0,service),"lshr.missing"));
    puts("PASS inactive registration, optional provider, old/missing services");
    const S5NetStatus ready={.enabled=1,.linux_ready=1,.wifi_up=1,
        .active_conns=2,.ipv4_be=LS_WIFI_AP,.if_name="ap0"};
    reset();status[0]=ready;
    result(0,0,0);
    assert(calls==1);
    reset();status[0]=ready;
    result(service,0,0);
    assert(calls==1);
    reset();status[1]=ready;
    result(service,0,0);
    assert(calls==2);
    for(int i=0;i<2;++i){
        reset();status[i]=ready;status[i].ipv4_be=0x0236a8c0u;
        result(service,"lshr.wrong",0);
        reset();status[i]=ready;memcpy(status[i].if_name,"ap01",5);
        result(service,"lshr.wrong",0);
        reset();status[i]=ready;status[i].linux_ready=0;
        result(service,"lshr.busy",0);
        reset();status[i].enabled=1;result(service,"lshr.busy",0);
        reset();status[i].active_conns=1;result(service,"lshr.busy",0);
        reset();status[i].if_name[0]='w';result(service,"lshr.busy",0);
        reset();failure[i]=S5_NET_ERR_NO_DAEMON;result(service,"lshr.daemon",0);
        reset();failure[i]=S5_NET_ERR_IO;result(service,"lshr.error",0);
        reset();failure[i]=LSW_READY;result(service,"lshr.error",0);
    }
    puts("PASS existing AP reuse, wrong interface, in-flight connection, second observation races");
    reset();s_enable_ap=1;result(service,"lshr.busy",0);
    reset();s_ble.wifi_band_dirty=1;result(service,"lshr.busy",0);
    reset();locked=1;result(service,"lshr.busy",0);locked=0;
    reset();s_ap_net_held=1;result(service,"lshr.busy",0);
    reset();s_http=&ctx;result(service,"lshr.busy",0);
    reset();s_ble.ap_req_pending=1;result(service,"lshr.busy",0);
    reset();s_ble.net_held=1;result(service,"lshr.busy",0);
    reset();s_ble.bt_active=1;result(service,"lshr.busy",0);
    reset();s_deinited=1;result(service,"lshr.error",0);
    reset();s_api=0;result(service,"lshr.error",0);
    puts("PASS no start during Lab AP/BLE/HTTP activity, teardown or missing API");
    reset();apply_rc=-4;result(service,"lshr.busy",1);assert(!s_enable_ap&&!lsw_ap_only&&!locked);
    reset();apply_rc=-3;result(service,"lshr.error",1);assert(!s_enable_ap);
    reset();apply_rc=S5_NET_ERR_NO_DAEMON;result(service,"lshr.daemon",1);assert(!s_enable_ap);
    reset();changed_during_start=1;
    result(service,"lshr.waking",1);assert(s_enable_ap&&lsw_ap_only&&!locked);
    result(service,"lshr.busy",1);
    status[1]=ready;
    result(service,0,1);
    puts("PASS one start only, no re-entry, failures never mark AP ready, no stop calls");
    return 0;
}
