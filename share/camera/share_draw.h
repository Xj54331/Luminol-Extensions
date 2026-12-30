/* SPDX-License-Identifier: GPL-3.0-only
 * Right-side floating sheet. No allocation or disk/network work in render. */
#ifndef LSHR_DRAW_H
#define LSHR_DRAW_H
#define LS_SUN 0xffcf38ffu
#define LS_INK 0x12171dfau
#define LS_TILE 0x282f39ffu
#define LS_MINT 0x4ce4bdffu
#define LS_TR(k) S5_UI_TR(ui,"lshr." k)
static void ls_box(int x,int y,int w,int h,int r,unsigned color){
    if(w>0&&h>0)ui->gfx_fill_rrect(x,y,w,h,r,color);
}
static void ls_text(int x,int y,int w,unsigned col,const char *s,int style,int align){
    if(!s||!*s||w<=0)return;
    char buf[80];unsigned n=0;
    while(s[n]&&n<sizeof(buf)-1){buf[n]=s[n];++n;}
    while(n&&((unsigned char)s[n]&192)==128)--n;
    buf[n]=0;
    int pixels=ui->gfx_measure_text(style,buf);
    while(n&&(pixels>w||pixels<0)){
        --n;while(n&&((unsigned char)buf[n]&192)==128)--n;
        buf[n]=0;pixels=ui->gfx_measure_text(style,buf);
    }
    if(n)ui->gfx_draw_text(x+(align==1?(w-pixels)/2:align==2?w-pixels:0),y,style,col,buf);
}
static void ls_line(int x,int y,int w,unsigned c,const char *s){
    ls_text(x,y,w,c,s,1,0);
}
static void ls_center(int x,int y,int w,unsigned c,const char *s){
    ls_text(x,y,w,c,s,1,1);
}
static void ls_phone(int x,int y,int active){
    unsigned a=active?0x252316ffu:0xdbe1ecffu,b=active?LS_SUN:LS_TILE;
    ls_box(x,y,18,30,4,a);ls_box(x+2,y+3,14,22,2,b);ls_box(x+6,y+26,6,2,1,b);
}
static void ls_logo(int x,int y){
    ls_box(x,y,36,36,10,LS_SUN);
    unsigned c=0x24231cffu;
    for(int d=0;d<12;d+=2){
        ls_box(x+10+d,y+16-d/2,4,3,1,c);
        ls_box(x+10+d,y+18+d/2,4,3,1,c);
    }
    ls_box(x+6,y+14,8,8,4,c);ls_box(x+20,y+7,8,8,4,c);ls_box(x+20,y+21,8,8,4,c);
}
static void ls_ip_label(char b[6],unsigned ip){b[0]='.';digits(b+1,ip>>24);}
static void ls_dotwave(int x,int y,unsigned now){
    int sel=(now/400)%3;
    for(int i=0;i<3;i++)ls_box(x+16*i,y,9,9,4,sel==i?LS_SUN:0x545b66ffu);
}
static void ls_identity(int x,int y,const LsPeer *p,int on){
    unsigned c=on?S5_UI_COL_DARK:S5_UI_COL_WHITE;
    char ip[6];ls_ip_label(ip,p->ip);
    ls_box(x,y,354,54,10,on?LS_SUN:LS_TILE);
    ls_phone(x+16,y+12,on);
    ls_line(x+49,y+14,236,c,p->label);
    ls_text(x+284,y+14,55,c,ip,1,2);
}
static void ls_details(int x,int y,const LsPhoto *photo){
    char info[34];char *s=info;
    *s++=photo->path[0];*s++='/';
    memcpy(s,photo->dir,8);s+=8;*s++=' ';*s++=' ';
    unsigned kb=(photo->size+1023u)>>10;
    if(kb<1024){s=digits(s,kb);memcpy(s," KiB",5);}
    else{s=digits(s,kb>>10);*s++='.';s=digits(s,((kb&1023)*10u)>>10);memcpy(s," MiB",5);}
    ls_line(x,y,354,S5_UI_COL_WHITE,photo->name);
    ls_line(x,y+31,354,S5_UI_COL_MUTED,info);
}
static void ls_draw(void *ctx,int32_t w,int32_t h){
    (void)ctx;
    if(!ls_panel||!ls_view||w<408||h<392||!ls_play_screen())return;
    const int W=390,H=372;
    int X=w-W-(w>=460?30:8),Y=(h-H)/2,x=X+18,y=Y+18;
    const char *foot=LS_TR("exit"),*title=LS_TR("tab");
    const char *caption=0;
    unsigned v=ls_view,now=sys->tick_ms();
    int done=v==LS_END&&ls_eq(result,"lshr.done");
    if(v==LS_FILES)title=LS_TR("filelist");
    if(v==LS_NUMBER)title=LS_TR("input");
    if(v==LS_REVIEW)title=ls_auto_file?LS_TR("detected"):LS_TR("approve");
    if(v==LS_START||v==LS_SEND)title=LS_TR("sendnow");
    if(v==LS_END)title=done?LS_TR("end"):LS_TR("failed");
    if(ls_qr_on)title=LS_TR("codeinfo");
    if(ls_ip_help)title=LS_TR("helpip");
    ls_box(X+2,Y+5,W,H,19,0x00000044u);ls_box(X,Y,W,H,19,0x79818e88u);
    ls_box(X+1,Y+1,W-2,H-2,18,LS_INK);
    ls_logo(x,y);
    ls_text(x+47,y-1,244,S5_UI_COL_WHITE,title,0,0);
    if(v==LS_FILES||v==LS_NUMBER){
        char c[2]={(char)('A'+ls_src-1),0};
        ls_box(x+304,y+1,50,34,9,LS_TILE);ls_center(x+304,y+5,50,S5_UI_COL_AMBER,c);
    }else if(v==LS_REVIEW||v==LS_END||v==LS_ERROR){
        ls_box(x+303,y+1,51,34,8,LS_TILE);ls_center(x+303,y+5,51,S5_UI_COL_MUTED,"JPG");
    }else ls_dotwave(x+310,y+13,now);
    ls_box(x,y+51,354,1,0,0x3a414bffu);
    if(ls_qr_on){
        ls_qr->draw(x+66,y+60);
        foot=LS_TR("hideqr");
    }else if(ls_ip_help){
        ls_center(x,y+68,354,S5_UI_COL_AMBER,LS_TR("ipnote"));
        for(int k=0;k<3;k++){
            int r=y+111+k*55;
            ls_box(x,r,354,47,8,LS_TILE);
            ls_line(x+12,r+9,120,S5_UI_COL_MUTED,k==0?LS_TR("ipaddr"):k==1?LS_TR("ipgate"):LS_TR("ipmask"));
            ls_text(x+132,r+9,210,S5_UI_COL_WHITE,k==0?"192.168.54.31":k==1?"192.168.54.1":"24",1,2);
        }
        foot=LS_TR("ipdone");
    }else if(v==LS_LOOK&&ls_nearby.count){
        unsigned n=ls_nearby.count;
        if(n>LS_PEER_MAX||ls_rx>=n)return;
        char total[9];char *q=digits(total,ls_rx+1);*q++='/';digits(q,n);
        ls_line(x,y+62,275,S5_UI_COL_MUTED,ls_note?S5_UI_TR(ui,ls_note):LS_TR("near"));
        ls_text(x+280,y+62,74,S5_UI_COL_MUTED,total,1,2);
        unsigned first=ls_rx<3?0:ls_rx-2;
        for(unsigned j=first;j<n&&j<first+3;j++){
            LsPeer p=ls_nearby.items[j];int ry=y+101+62*(j-first);
            ls_identity(x,ry,&p,j==ls_rx);
            if(j==ls_rx){ls_painted=p;ls_shown=1;}
        }
        if(n<3){
            if(ls_osd_image){
                char num[10];char *q=digits(num,ls_osd_folder);*q++='-';
                for(unsigned e=1000;e>0;e/=10)*q++=(char)('0'+(ls_osd_image/e)%10);
                *q=0;
                ls_line(x,y+257,211,S5_UI_COL_MUTED,LS_TR("checkname"));
                ls_text(x+211,y+257,143,S5_UI_COL_WHITE,num,1,2);
            }else ls_line(x,y+257,354,S5_UI_COL_MUTED,LS_TR("unpicked"));
        }
        foot=LS_TR("chooseqr");
    }else if(v==LS_FILES){
        ls_line(x,y+62,354,S5_UI_COL_MUTED,ls_note?S5_UI_TR(ui,ls_note):LS_TR("checkname"));
        unsigned first=ls_at<4?0:ls_at-3;
        for(unsigned j=first;j<=ls_photo_count&&j<first+4;j++){
            int on=j==ls_at,ry=y+99+47*(j-first);
            unsigned c=on?S5_UI_COL_DARK:S5_UI_COL_WHITE;
            ls_box(x,ry,354,42,8,on?LS_SUN:LS_TILE);
            ls_line(x+12,ry+8,j?196:329,c,j?ls_photos[j-1].name:LS_TR("myfile"));
            if(j)ls_text(x+213,ry+8,128,on?c:S5_UI_COL_MUTED,ls_photos[j-1].dir,1,2);
        }
        foot=LS_TR("tipcard");
    }else if(v==LS_NUMBER){
        ls_line(x,y+72,354,S5_UI_COL_MUTED,LS_TR("checkname"));
        int at=ls_digit+(ls_digit>2);
        for(int i=0;i<8;i++){
            int col=x+2+i*44;char b[2]={ls_number[i],0};
            if(i!=3)ls_box(col,y+127,39,62,9,at==i?LS_SUN:LS_TILE);
            ls_text(col,y+140,39,at==i?S5_UI_COL_DARK:S5_UI_COL_WHITE,b,0,1);
        }
        ls_center(x,y+222,354,ls_note?S5_UI_COL_AMBER:S5_UI_COL_MUTED,
                   ls_note?S5_UI_TR(ui,ls_note):LS_TR("tipback"));
        foot=LS_TR("tipnum");
    }else if(v==LS_REVIEW){
        ls_details(x,y+70,&selected_photo);
        ls_identity(x,y+148,&ls_dest,0);
        ls_box(x,y+229,4,24,2,LS_SUN);
        ls_line(x+13,y+228,340,S5_UI_COL_AMBER,LS_TR("fixed"));
        ls_shown=1;foot=ls_auto_file?LS_TR("autotip"):LS_TR("sconfirm");
    }else if(v==LS_SEND||v==LS_START||v==LS_END){
        ls_identity(x,y+70,&ls_dest,0);
        ls_line(x,y+143,252,S5_UI_COL_WHITE,selected_photo.name);
        char pct[8];char *p=digits(pct,photo_progress?photo_pct:0);*p++='%';*p=0;
        ls_text(x+255,y+143,99,done?S5_UI_COL_GREEN:S5_UI_COL_AMBER,pct,1,2);
        ls_box(x,y+187,354,7,3,LS_TILE);
        ls_box(x,y+187,354*(int)(photo_progress?photo_pct:0)/100,7,3,done?LS_MINT:LS_SUN);
        char status[70];
        format((void*)(uintptr_t)(v==LS_END?2:9),status,sizeof(status));
        ls_line(x,y+223,354,v==LS_END?(done?S5_UI_COL_GREEN:S5_UI_COL_RED):S5_UI_COL_WHITE,
                 v==LS_START?LS_TR("check"):status);
        foot=v==LS_END?LS_TR("donekey"):LS_TR("cncl");
    }else{
        const char *hint=LS_TR("linking");
        if(v==LS_PREP||v==LS_AP){
            caption=(v==LS_AP&&ls_stable)?LS_TR("stable"):LS_TR("waking");
            hint=LS_TR("prepnet");
        }
        else if(v==LS_STOP)caption=LS_TR("canceling");
        else if(v==LS_ERROR){caption=S5_UI_TR(ui,ls_note);foot=LS_TR("retry");}
        else if(sock<0&&now-ls_since>=85000){caption=LS_TR("empty");foot=LS_TR("again");}
        else caption=LS_TR("look");
        if(v==LS_ERROR)hint=LS_TR("fixnet");
        if(v==LS_LOOK){
            if(now-ls_since<6000u)caption=LS_TR("ready72");
            if(ls_note)caption=S5_UI_TR(ui,ls_note);
            if(now-ls_since<85000u||sock>=0)foot=LS_TR("codekey");
            if(now-ls_since<6000u)hint=LS_TR("join73");
            else hint=(now-ls_since>=18000u&&((now-ls_since)/6000u)%3==0)?LS_TR("nodhcp"):LS_TR("enablemi");
        }
        int named=v==LS_LOOK&&ls_ap_name[0];
        int cx=x+177,cy=y+(named?103:124),r=named?38:50;
        if(named)ls_center(x,y+151,354,S5_UI_COL_AMBER,ls_ap_name);
        ls_box(cx-r,cy-r,2*r,2*r,r,0x54472affu);
        r-=9;ls_box(cx-r,cy-r,2*r,2*r,r,0x8a7025ffu);
        r-=8;ls_box(cx-r,cy-r,2*r,2*r,r,LS_SUN);
        ls_phone(cx-9,cy-15,1);
        ls_center(x,y+196,354,S5_UI_COL_WHITE,caption);
        ls_center(x,y+238,354,S5_UI_COL_MUTED,hint);
    }
    ls_box(x,y+294,354,1,0,0x3a414bffu);
    ls_line(x,y+309,354,S5_UI_COL_WHITE,foot);
}
#undef LS_TR
#endif
