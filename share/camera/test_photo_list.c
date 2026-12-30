/* SPDX-License-Identifier: GPL-3.0-only
 * Host-only directory metadata fixtures; no storage API except dir_list. */
#include "photo_list.h"
#ifdef LSPL_ARM
int arm_probe(const S5FsSvc *fs, char drive){return ls_photo_scan(fs,drive);}
#else
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int mode,calls;
static char drive;
static void row(s5_dir_cb cb,void *ctx,const char *s,unsigned attr,uint64_t bytes,unsigned day){
    S5DirEntry e={.attr=attr,.size=bytes,.year=2026,.month=12,.day=day};
    assert(strlen(s)<sizeof(e.name));
    strcpy(e.name,s);
    assert(cb(&e,ctx)==1);
}
static int list(const char *path,s5_dir_cb cb,void *ctx){
    assert(path[0]==drive);
    ++calls;
    if(mode==1)return -94;
    if(mode==2)return 0;
    if(calls==1){
        assert(!strcmp(path+1,":\\DCIM"));
        row(cb,ctx,"999_PANA",18,0,27);
        row(cb,ctx,"199_PANAx",16,0,27);
        row(cb,ctx,"100/../x",16,0,27);
        if(mode==3||mode==4){
            for(int i=11;i>0;--i){
                char name[16];sprintf(name,"%03d_PANA",100+i);
                row(cb,ctx,name,16,0,12-i);
            }
        }else{
            row(cb,ctx,"160XN001",48,0,1);
            row(cb,ctx,"100_PANA",16,0,13);
            row(cb,ctx,"100_PANA",16,0,13);
        }
        return 1;
    }
    if(mode==3||mode==4){
        assert(calls<=9);
        char dir[32];sprintf(dir,":\\DCIM\\%03d_PANA",99+calls);
        assert(!strcmp(path+1,dir));
        if(mode==4){
            assert(calls==2);
            for(unsigned i=1;i<=53;++i){
                char name[16];sprintf(name,"P101%04u.JPG",i);
                row(cb,ctx,name,32,4096u,i%23+1);
            }
        }
        return 0;
    }
    if(calls==2){
        assert(!strcmp(path+1,":\\DCIM\\100_PANA"));
        row(cb,ctx,"P1000123.JPG",32,4,2);
        row(cb,ctx,"P1000123.JPG",32,4,2);
        row(cb,ctx,"_1000124.JPG",33,33554432u,4);
        row(cb,ctx,"P1000125.JPG",32,33554433u,9);
        row(cb,ctx,"P1000126.JPG",32,3,9);
        row(cb,ctx,"P1000127.JPG",32,UINT64_C(0x100000004),9);
        row(cb,ctx,"P1000128.JPG",16,4096,9);
        row(cb,ctx,"P1000129.JPG",2,4096,9);
        row(cb,ctx,"P1000130.JPG",4,4096,9);
        row(cb,ctx,"P1000131.JPG",8,4096,9);
        row(cb,ctx,"P1000132.JPG.exe",0,4096,9);
        row(cb,ctx,"P1000133.RW2",32,4096,9);
        row(cb,ctx,"P1010134.JPG",32,4096,9);
        row(cb,ctx,"P100\\000.JPG",32,4096,9);
        row(cb,ctx,"P1000/01.JPG",32,4096,9);
        row(cb,ctx,"PANA0001.JPG",32,4096,9);
        return 16;
    }
    assert(calls==3&&!strcmp(path+1,":\\DCIM\\160XN001"));
    if(mode==5)return -27;
    row(cb,ctx,"_ANA0121.JPG",0,56,6);
    row(cb,ctx,"PANA0122.JPG",0,56,3);
    row(cb,ctx,"P1600123.JPG",0,56,7);
    return 3;
}
int main(void){
    S5FsSvc fs={.version=2,.struct_size=sizeof(fs),.dir_list=list};
    assert(ls_photo_scan(0,'A')<0&&ls_photo_scan(&fs,'C')<0&&!calls);
    for(drive='A';drive<='B';++drive){
        for(mode=0;mode<=5;++mode){
            calls=0;
            int r=ls_photo_scan(&fs,drive);
            if(mode==1||mode==5){
                assert(r==(mode==1?-94:-27)&&!ls_photo_count);
                continue;
            }
            assert(!r);
            if(mode==0){
                assert(ls_photo_count==4&&calls==3);
                assert(!strcmp(ls_photos[0].name,"_ANA0121.JPG"));
                assert(!strcmp(ls_photos[1].name,"_1000124.JPG")&&ls_photos[1].size==33554432u);
                assert(!strcmp(ls_photos[2].name,"PANA0122.JPG"));
                assert(!strcmp(ls_photos[3].path+1,":\\DCIM\\100_PANA\\P1000123.JPG"));
                assert(ls_photos[3].path[0]==drive&&ls_photos[3].size==4);
            }else if(mode==4){
                assert(calls==2&&ls_photo_count==20);
                assert(!strcmp(ls_photos[0].name,"P1010045.JPG"));
                for(unsigned i=1;i<20;++i)assert(ls_photos[i].date<=ls_photos[i-1].date);
            }else assert(!ls_photo_count&&calls==(mode==2?1:9));
        }
    }
    puts("PASS photo_list: A/B, exact paths, naming, attributes, length limits, ordering, 8 dirs, 20 files, error rollback");
    return 0;
}
#endif
