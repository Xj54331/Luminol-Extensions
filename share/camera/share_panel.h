/* SPDX-License-Identifier: GPL-3.0-only
 * Playback only. Keys enqueue intents, the scheduler owns state and I/O.
 * The HUD draws snapshots only. A list position is never consent to send. */
#ifndef LSHR_PANEL_H
#define LSHR_PANEL_H
enum { LS_PREP=1, LS_AP, LS_LOOK, LS_FILES, LS_NUMBER, LS_REVIEW, LS_START,
       LS_SEND, LS_END, LS_ERROR, LS_STOP };
enum { LS_OK=1, LS_BACK, LS_UP, LS_DOWN, LS_LEFT, LS_RIGHT, LS_DISP };
static S5UiHandle ls_hud=-1;
static volatile unsigned ls_intent,ls_view;
static unsigned ls_seq,ls_last_key,ls_since,ls_paint_ms,ls_rx,ls_at,ls_src,ls_digit;
static unsigned ls_applied,ls_final_pct,ls_shown;
static LsPeer ls_dest,ls_painted;
static char ls_number[9];
static const char *ls_note;
static const LsQrSvc *ls_qr;
static unsigned ls_qr_on,ls_qr_ms,ls_qr_wait,ls_ip_help;
static const LsWifiNamed *ls_named;
static char ls_ap_name[14];
static unsigned ls_name_tick;
/* The optional, size-gated LSW1 extension returns the public AP name only.
 * A missing provider, transition, or unrecognised name gets no label. */
static void ls_update_name(unsigned now){
    if(!ls_named||now-ls_name_tick<950u)return;
    ls_name_tick=now;
    char name[14]={0};
    ls_ap_name[0]=0;
    if(ls_named->public_name(name,sizeof(name))!=0||name[13])return;
    const char *prefix=name[0]=='S'?"SHARE-S5-":"LUMIX-S5-";
    for(unsigned i=0;i<9;i++)if(name[i]!=prefix[i])return;
    for(unsigned i=9;i<13;i++)
        if(!((name[i]>='0'&&name[i]<='9')||(name[i]>='A'&&name[i]<='F')))return;
    memcpy(ls_ap_name,name,sizeof(name));
}
static unsigned ls_settle,ls_up_ms,ls_stable,ls_retry_at,ls_retries,ls_pause_scan;
static void ls_qr_hide(void){
    if(ls_qr_on&&ls_qr)ls_qr->show(0);
    ls_qr_on=ls_qr_wait=ls_ip_help=0;
}
/* The SDK can expose ap0 IPv4 during a transition. The optional, appended
 * daemon telemetry distinguishes starting/failed from the interface being UP.
 * State 0 is also used by v2 builds predating this field. */
static unsigned ls_ap_report(void){
    const volatile S5NetShmHdr *h=(const volatile S5NetShmHdr *)(uintptr_t)S5_NET_SHM_PHYS_ADDR;
    if(h->magic!=S5_NET_SHM_MAGIC||h->version!=S5_NET_SHM_VERSION||
       !h->rtos_enabled||!h->linux_ready)return 0;
    unsigned s=h->ap_state;
    return s<=3?s:0;
}
static int ls_eq(const char *a,const char *b){return a&&b&&!lspl_cmp(a,b);}
/* Quick03 / DC-S5 2.90 rear LCD descriptor checks from LumiSense.
 * No arbitrary surface is read. Both known overlay buffers must agree.
 * This is an optional suggestion, not a source of implicit consent. */
static int ls_read_number(unsigned *d,unsigned *f){
    *d=*f=0;
    if(!ls_play_screen()||*(const volatile uint32_t *)0x0b14bfc0u)return 0;
    for(unsigned i=0;i<2;i++){
        const volatile uint32_t *slot=(const volatile uint32_t *)(uintptr_t)(0x0b352de8u+0x38u*i);
        if(slot[6]!=S5_OSD_FB_WIDTH||slot[7]!=S5_OSD_FB_HEIGHT)continue;
        unsigned win=slot[11];
        if(win<0x08000000u||win>0x0fffffe8u||(win&3u))continue;
        const volatile uint32_t *p=(const volatile uint32_t *)(uintptr_t)win;
        if(!p[1]||(p[3]>>16)>1)continue;
        unsigned a=p[4]&0x3fffffffu,b=p[5]&0x3fffffffu;
        if(!((a==S5_VA_OSD_FB0&&b==S5_VA_OSD_FB1)||
             (a==S5_VA_OSD_FB1&&b==S5_VA_OSD_FB0)))continue;
        if(!ls_osd_pair((const volatile uint32_t *)S5_VA_OSD_FB0,
                        (const volatile uint32_t *)S5_VA_OSD_FB1,d,f))return 0;
        return ls_play_screen()&&slot[11]==win;
    }
    return 0;
}
static int ls_frame_current(void){
    unsigned d,f;
    return ls_osd_image&&ls_read_number(&d,&f)&&d==ls_osd_folder&&f==ls_osd_image;
}
static void ls_move(unsigned view){
    if(view!=LS_LOOK)ls_qr_hide();
    ls_view=view;ls_dirty=1;ls_intent=0;ls_note=0;ls_shown=0;
    ls_since=sys->tick_ms();
}
static int ls_present(void){
    if(ls_view<LS_FILES||ls_view>LS_START)return 1;
    unsigned now=sys->tick_ms();
    for(unsigned j=0;j<ls_nearby.count;j++){
        const LsPeer *p=ls_nearby.items+j;
        if(p->ip==ls_dest.ip&&p->ep.instance==ls_dest.ep.instance&&
           p->ep.port==ls_dest.ep.port&&p->ep.medium==ls_dest.ep.medium&&
           ls_eq(p->label,ls_dest.label)&&now-p->seen_ms<p->ttl_ms){
            ls_dest.seen_ms=p->seen_ms;ls_dest.ttl_ms=p->ttl_ms;return 1;
        }
    }
    return 0;
}
static void ls_panel_error(const char *msg){
    ls_move(LS_ERROR);ls_note=msg;
}
/* Only retry discovery, never a transfer, a connection or a radio command. */
static void ls_scan_error(const char *why){
    if(ls_view==LS_LOOK&&!ls_nearby.count&&ls_retries<2&&
       (ls_eq(why,"lshr.fail")||ls_eq(why,"lshr.timeout")||
        ls_eq(why,"lshr.drop")||ls_eq(why,"lshr.lost"))){
        ls_retries++;ls_retry_at=sys->tick_ms();ls_pause_scan=1;
        ls_note="lshr.retrydns";ls_dirty=1;return;
    }
    ls_panel_error(why);
}
static void ls_scan(void){
    ls_collecting=1;
    search(0);
    if(sock<0){ls_collecting=0;ls_scan_error(result);}
}
static void ls_wifi_job(void *ctx){
    if((uintptr_t)ctx!=ls_seq||!ls_panel||ls_view!=LS_PREP||!ls_foreground())return;
    if(!photo_fs_ready()){ls_panel_error("lshr.nofs");return;}
    const LsWifiSvc *lab=ls_query(LS_WIFI_ID,1);
    if(lab&&lab->version==1u&&lab->struct_size>=sizeof(LsWifiNamed)){
        const LsWifiNamed *named=(const LsWifiNamed *)lab;
        if(named->public_name)ls_named=named;
    }
    unsigned ap=ls_ap_report();
    const char *msg=ap==1?"lshr.waking":ls_wifi_request(net,lab);
    ls_settle=msg!=0;ls_stable=0;
    if(!ls_foreground()){ls_wants_exit=1;return;}
    if(msg&&!ls_eq(msg,"lshr.waking")&&!ls_eq(msg,"lshr.busy")){
        ls_panel_error(ls_eq(msg,"lshr.down")?"lshr.manual":msg);return;
    }
    ls_move(LS_AP);
}
static void ls_begin_panel(void){
    ls_qr_hide();ls_pause_scan=ls_retries=0;
    ls_named=0;ls_ap_name[0]=0;
    ++ls_seq;
    ls_rx=0;ls_src=(photo_drive==2)?2:1;
    ls_nearby.count=0;ls_collecting=0;ls_wants_exit=0;
    dialog_active=photo_pending=0;chosen_ip=0;
    ls_applied=0;ls_final_pct=0;ls_auto_file=0;
    if(!ls_read_number(&ls_osd_folder,&ls_osd_image))ls_osd_folder=ls_osd_image=0;
    clear_stats();result=stage_name="lshr.idle";
    ls_move(LS_PREP);
    if(sched->post_deferred(0,S5_SCHED_PRIO_LOW,ls_wifi_job,(void*)(uintptr_t)ls_seq))
        ls_panel_error("lshr.busy");
}
static void ls_end_panel(void){
    ls_qr_hide();ls_pause_scan=0;
    ls_named=0;ls_ap_name[0]=0;
    ++ls_seq;ls_collecting=0;ls_panel=0;ls_wants_exit=0;
    ls_intent=ls_view=0;ls_note=0;
    ls_peers_clear(&ls_nearby);ls_dest=(LsPeer){0};ls_painted=(LsPeer){0};
    selected_photo=(LsPhoto){0};ls_shown=0;chosen_ip=0;photo_pending=0;
    if(ls_applied){ls_photo_count=0;photo_index=1;}
    ui->set_hud_visible(ls_hud,0);
}
static void ls_file_page(void){
    ls_auto_file=0;ls_move(LS_FILES);ls_at=0;ls_applied=1;photo_index=1;
    int n=ls_photo_scan(photo_fs,ls_src==1?'A':'B');
    if(n<0)ls_note="lshr.nodir";
    else if(!ls_photo_count)ls_note="lshr.emptyjpg";
}
static void ls_choose_playback(void){
    if(ls_frame_current()){
        LsPhoto a,b;
        int ra=ls_pb_lookup(photo_fs,'A',ls_osd_folder,ls_osd_image,&a,1);
        int rb=ls_pb_lookup(photo_fs,'B',ls_osd_folder,ls_osd_image,&b,1);
        /* An unmounted other drive may report -1. An ambiguous or duplicated
         * identity must be resolved by the photographer using card and name. */
        if((ra==1&&(rb==0||rb==-1))||(rb==1&&(ra==0||ra==-1))){
            ls_src=ra==1?1:2;ls_at=0;
            selected_photo=ra==1?a:b;ls_auto_file=1;
            ls_move(LS_REVIEW);return;
        }
    }
    ls_file_page();
    if(!ls_note)ls_note="lshr.osdmiss";
}
static void ls_edit_number(void){
    ls_move(LS_NUMBER);ls_digit=0;
    memcpy(ls_number,"100-0001",9);
    if(ls_photo_count)memcpy(ls_number,ls_photos[0].dir,3);
}
static void ls_number_step(unsigned op){
    if(op==LS_LEFT||op==LS_RIGHT)ls_digit=(ls_digit+(op==LS_RIGHT?1:6))%7;
    if(op==LS_UP||op==LS_DOWN){
        unsigned i=ls_digit+(ls_digit>2),min=i?0:1;
        unsigned digit=ls_number[i]-'0';
        ls_number[i]=(char)('0'+min+(digit-min+(op==LS_UP?1:9-min))%(10-min));
        ls_note=0;
    }
    if(op==LS_OK){
        int rc=ls_pb_find(photo_fs,ls_src==1?'A':'B',ls_pb_num(ls_number,3),
                          ls_pb_num(ls_number+4,4),&selected_photo);
        if(rc==1)ls_move(LS_REVIEW);
        else ls_note=rc==-2?"lshr.dup":rc<0?"lshr.nodir":"lshr.notfound";
    }
}
static int ls_painted_match(void){
    if(!ls_shown||ls_rx>=ls_nearby.count)return 0;
    const LsPeer *p=&ls_nearby.items[ls_rx];
    return p->ip==ls_painted.ip&&p->ep.instance==ls_painted.ep.instance&&
       p->ep.port==ls_painted.ep.port&&p->ep.medium==ls_painted.ep.medium&&
       ls_eq(p->label,ls_painted.label);
}
static void ls_nav(unsigned op,unsigned now){
    if(ls_qr_on){ls_qr_hide();return;}
    if(ls_ip_help){
        ls_qr_hide();
        if(op==LS_OK&&ls_view==LS_LOOK&&!ls_nearby.count){
            suffix=31;ls_since=now;
            if(sock<0&&!ls_pause_scan)ls_scan();
        }
        return;
    }
    if(ls_view==LS_LOOK&&op==LS_RIGHT&&!ls_nearby.count){ls_ip_help=1;return;}
    if(ls_view==LS_LOOK&&op==LS_DISP){
        ls_qr=ls_query(LS_QR_ID,1);
        if(ls_qr&&ls_qr->version==1&&ls_qr->struct_size>=sizeof(*ls_qr)&&ls_qr->draw&&
           ls_qr->show&&!ls_qr->show(1)){ls_qr_on=1;ls_qr_ms=now;
               ls_qr_wait=!ls_nearby.count;ls_note=0;ls_shown=0;}
        else ls_note="lshr.qrfail";
        return;
    }
    int next=op==LS_RIGHT||op==LS_DOWN,prev=op==LS_LEFT||op==LS_UP;
    if(op==LS_BACK){
        if(ls_view==LS_REVIEW&&ls_auto_file){ls_auto_file=0;ls_move(LS_LOOK);}
        else if(ls_view==LS_REVIEW||ls_view==LS_NUMBER)ls_move(LS_FILES);
        else if(ls_view==LS_FILES)ls_move(LS_LOOK);
        else ls_wants_exit=1;
        return;
    }
    if(ls_view==LS_LOOK){
        unsigned n=ls_nearby.count;
        if((next||prev)&&n){ls_rx=(ls_rx+(next?1:n-1))%n;ls_shown=0;}
        if(op==LS_OK&&n){
            if(!ls_painted_match()){ls_note="lshr.stalepeer";return;}
            ls_dest=ls_nearby.items[ls_rx];
            ls_choose_playback();
        }else if(op==LS_OK&&sock<0&&!ls_pause_scan){
            ls_since=now;ls_retries=0;ls_note=0;ls_scan();
        }
    }else if(ls_view==LS_FILES){
        unsigned count=ls_photo_count+1u;
        if(next||prev)ls_at=(ls_at+(next?1:count-1))%count;
        if(op==LS_DISP){ls_src=3-ls_src;ls_file_page();}
        if(op==LS_OK){
            if(!ls_at)ls_edit_number();
            else if(ls_at<=ls_photo_count){
                selected_photo=ls_photos[ls_at-1];ls_move(LS_REVIEW);
            }
        }
    }else if(ls_view==LS_NUMBER)ls_number_step(op);
    else if(op==LS_DISP&&ls_view==LS_REVIEW)ls_file_page();
    else if(op==LS_OK&&ls_view==LS_REVIEW&&now-ls_since>=300u&&ls_shown){
        if(!ls_present()){ls_move(LS_LOOK);ls_note="lshr.stalepeer";return;}
        ls_move(LS_START);
        if(sock>=0)pending_cancel=1;
    }else if(op==LS_OK&&ls_view==LS_ERROR&&sock<0)ls_begin_panel();
    else if(op==LS_OK&&ls_view==LS_END)ls_wants_exit=1;
}
static void ls_invite_pick(void){
    if(!ls_present()){ls_panel_error("lshr.stalepeer");return;}
    if(ls_auto_file&&!ls_frame_current()){ls_panel_error("lshr.pickagain");return;}
    if(ls_at==0?!ls_pb_same(photo_fs,&selected_photo):!ls_still_selected()){ls_panel_error("lshr.moved");return;}
    if(!ls_foreground())return;
    chosen=ls_dest.ep;chosen_ms=ls_dest.seen_ms;chosen_ip=ls_dest.ip;
    suffix=(int32_t)(chosen_ip>>24);photo_pending=1;
    ls_move(LS_SEND);search(1);
}
static void ls_live_step(unsigned now){
    if(ls_qr_on&&now-ls_qr_ms>=28500u){ls_qr_hide();ls_dirty=1;}
    if(ls_view==LS_AP){
        unsigned report=ls_ap_report();
        const char *bad=problem();
        if(report==3&&now-ls_since>=1800u){ls_panel_error("lshr.apfailed");return;}
        if(report==1||report==3||bad){ls_stable=0;ls_settle=1;}
        else{
            if(!ls_stable){ls_up_ms=now;ls_stable=1;ls_dirty=1;}
            if(!ls_settle||now-ls_up_ms>=(report==2?1000u:1600u)){
                ls_name_tick=now-950u;ls_update_name(now);
                ls_move(LS_LOOK);ls_scan();return;
            }
        }
        if(now-ls_since>=26000u)ls_panel_error("lshr.apwait");
    }else if(ls_view>=LS_LOOK&&ls_view<=LS_START){
        if(ls_peers_prune(&ls_nearby,now)){ls_dirty=1;ls_shown=0;}
        if(ls_rx>=ls_nearby.count)ls_rx=0;
        if(ls_view==LS_LOOK){
            if(!ls_nearby.count)ls_update_name(now);
            /* Only dismiss a QR opened on an empty list. A later explicit
             * request with visible peers might be for a second phone. */
            if(ls_qr_on&&ls_qr_wait&&ls_nearby.count){ls_qr_hide();ls_dirty=1;}
        }
        if(!ls_present()){
            ls_move(LS_LOOK);ls_note="lshr.stalepeer";
        }
        if(sock<0){
            ls_collecting=0;
            if(ls_view==LS_START)ls_invite_pick();
            else if(problem())ls_panel_error(problem());
            else if(ls_pause_scan){
                if(now-ls_retry_at>=1200u){ls_pause_scan=0;ls_note=0;ls_scan();}
            }
            else if(ls_view!=LS_LOOK||now-ls_since<85000||ls_nearby.count){
                if(now-start_ms>=9200)ls_scan();
                else if(now-start_ms<9000&&!ls_eq(result,"lshr.found"))
                    ls_scan_error(result);
            }
        }
    }else if(ls_view==LS_SEND){
        if(sock<0){ls_last_key=now;ls_move(LS_END);}
        else if(photo_pct!=ls_final_pct){ls_final_pct=photo_pct;ls_dirty=1;}
    }
}
static void ls_panel_tick(void *ctx,uint32_t now){
    (void)ctx;(void)now;
    if(!ls_panel)return;
    now=sys->tick_ms();
    if(!ls_play_screen()||(ls_view!=LS_SEND&&now-ls_last_key>=90000))ls_wants_exit=1;
    if(ls_view==0&&!ls_wants_exit){
        ls_begin_panel();
        if(ui->set_hud_visible(ls_hud,1)<0)ls_wants_exit=1;
    }
    unsigned op=ls_intent;ls_intent=0;
    if(!ls_wants_exit&&op){ls_nav(op,now);ls_dirty=1;}
    if(ls_wants_exit){
        ls_qr_hide();
        if(sock>=0){pending_cancel=1;if(ls_view!=LS_STOP)ls_move(LS_STOP);}
        else{ls_end_panel();return;}
    }else ls_live_step(now);
    if(ls_dirty||(now-ls_paint_ms>=400&&(ls_view==LS_LOOK||ls_view==LS_AP||ls_view==LS_SEND))){
        ls_dirty=0;ls_paint_ms=now;ui->invalidate();
    }
}
static int ls_panel_key(void *ctx,const S5KeyEvent *e){
    (void)ctx;
    if(!e||e->screen_mask!=S5_KEY_SCOPE_PLAYBACK||e->screen_id!=0x3001||
       ui->is_open())return S5_KEY_PASS;
    unsigned k=e->ui_key,id=e->key_id,press=e->ev_flags&S5_KEY_EV_PRESS;
    if((e->b0_trig&0xf20u)||k==S5_UI_KEY_SHUTTER_HALF||k==S5_UI_KEY_SHUTTER_FULL||
       k==S5_UI_KEY_MOVIE||k==S5_UI_KEY_PLAY||k==S5_UI_KEY_AF_ON){
        if(ls_panel)ls_wants_exit=1;
        return S5_KEY_PASS;
    }
    if(!ls_panel){
        if(id!=S5_KEY_ID_FN2||!press||sock>=0)return S5_KEY_PASS;
        ls_last_key=sys->tick_ms();ls_panel=1;return S5_KEY_CONSUME_ALL;
    }
    if(id==S5_KEY_ID_FN2&&press){ls_wants_exit=1;return S5_KEY_CONSUME_ALL;}
    unsigned op=0;
    if(k==S5_UI_KEY_Q_MENU||k==S5_UI_KEY_DELETE||k==S5_UI_KEY_DELETE_LONG||id==S5_KEY_ID_BACK_ALT){
        if(press)op=LS_BACK;
    }else if(k==S5_UI_KEY_CENTER||k==S5_UI_KEY_SET){
        if(press)op=LS_OK;
    }else if(k==S5_UI_KEY_LEFT)op=LS_LEFT;
    else if(k==S5_UI_KEY_RIGHT)op=LS_RIGHT;
    else if(k==S5_UI_KEY_DOWN||k==S5_UI_KEY_DIAL_R||id==S5_KEY_ID_CTRL_DIAL_R)op=LS_DOWN;
    else if(k==S5_UI_KEY_UP||k==S5_UI_KEY_DIAL_L||id==S5_KEY_ID_CTRL_DIAL_L)op=LS_UP;
    else if(k==S5_UI_KEY_DISP&&press)op=LS_DISP;
    if(op&&ls_view){
        ls_last_key=sys->tick_ms();
        if(op==LS_BACK&&ls_view>=LS_START)ls_wants_exit=1;
        else if(!ls_intent||op==LS_BACK)ls_intent=op;
    }
    return S5_KEY_CONSUME_ALL;
}
#include "share_draw.h"
static void ls_panel_install(void){
    if(!ls_keys||ls_keys->struct_size<offsetof(S5KeySvc,get_screen_state)+sizeof(ls_keys->get_screen_state)||
       !sys||sys->struct_size<offsetof(S5SysSvc,tick_ms)+sizeof(sys->tick_ms)||
       !sched||sched->struct_size<offsetof(S5SchedSvc,post_deferred)+sizeof(sched->post_deferred)||
       !ls_keys->register_hook||!ls_keys->set_active||!ls_keys->get_screen_state||
       !sys->tick_ms||!sched->add_timer||!sched->post_deferred||
       !ui->gfx_fill_rrect||!ui->gfx_measure_text||!ui->gfx_draw_text||
       !ui->register_hud||!ui->set_hud_visible)return;
    static const S5UiHudSpec hud={.plugin_fourcc=ID,.name="Share",.on_render=ls_draw};
    static const S5KeyHookSpec spec={.plugin_fourcc=ID,.key_id=S5_KEY_ID_ANY,
        .scope_mask=S5_KEY_SCOPE_PLAYBACK,.ev_mask=S5_KEY_EV_PRESS|S5_KEY_EV_REPEAT,
        .priority=54,.on_key=ls_panel_key};
    ls_hud=ui->register_hud(&hud);
    if(ls_hud<0||sched->add_timer(80,ls_panel_tick,0)<0)return;
    S5KeyHandle key=ls_keys->register_hook(&spec);
    if(key>=0&&ls_keys->set_active(key,1)>=0)ls_key_ready=1;
}
#endif
