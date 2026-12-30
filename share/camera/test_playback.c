/* SPDX-License-Identifier: GPL-3.0-only
 * Host-only metadata fixtures. No access to real files or network. */
#include "playback.h"
#ifdef LS_PB_ARM
int arm_playback(const S5FsSvc *fs,char drive,unsigned folder,unsigned num,LsPhoto *out){
    (void)ls_photo_scan;
    return ls_pb_find(fs,drive,folder,num,out)==1&&ls_pb_same(fs,out);
}
#else
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { NORMAL, NO_DIR, EXTRA_DIR, DIR_FAIL, FILE_FAIL, NO_FILE, DUP_NAME,
       DUP_DIR, CHANGED, RENAMED, WRONG_CARD, HDR_BEFORE, HDR_AFTER, HDR_ONLY, HDR_XN,
       RAW_ONLY, RAW_JPEG, MOVIE_ONLY, OTHER_NUMBER };
static unsigned mode, calls, depth;
static uint64_t bytes;
static char drive;

static int row(s5_dir_cb cb,void *ctx,const char *name,unsigned attr,uint64_t size,unsigned second){
    S5DirEntry e={.attr=attr,.size=size,.year=2026,.month=12,.day=31,.hour=23,.minute=55,.second=second};
    assert(strlen(name)<sizeof(e.name));strcpy(e.name,name);
    return cb(&e,ctx);
}
static int fixture(const char *path,s5_dir_cb cb,void *ctx){
    assert(path[0]==drive);
    if(!strcmp(path+1,":\\DCIM")){
        if(mode==NO_DIR)return 0;
        /* More than the recent catalog's eight directories. */
        for(unsigned i=120;i>101;i--){
            char dir[16];sprintf(dir,"%03u_PANA",i);
            assert(row(cb,ctx,dir,16,0,2));
        }
        assert(row(cb,ctx,"100_PANA_more",16,0,1));
        assert(row(cb,ctx,"100/../X",16,0,1));
        assert(row(cb,ctx,"100_PANA",18,0,1));
        assert(row(cb,ctx,"100_PANA",32,0,1));
        assert(row(cb,ctx,"999XN001",48,0,1));
        assert(row(cb,ctx,"100_PANA",16,0,1));
        if(mode==EXTRA_DIR)assert(!row(cb,ctx,"100XN001",16,0,1));
        if(mode==DUP_DIR)assert(!row(cb,ctx,"100_PANA",16,0,1));
        return mode==DIR_FAIL?-8:26;
    }
    if(!strcmp(path+1,":\\DCIM\\999XN001")){
        assert(row(cb,ctx,"P9999999.JPG",32,4096,1));
        assert(row(cb,ctx,"_ANA9999.JPG",33,bytes,58));
        if(mode==HDR_XN)assert(row(cb,ctx,"HANA9999.JPG",32,bytes,59));
        return 2;
    }
    assert(!strcmp(path+1,":\\DCIM\\100_PANA"));
    if(mode==RAW_ONLY||mode==RAW_JPEG){
        assert(row(cb,ctx,"P1000123.RW2",32,8192,56));
        if(mode==RAW_ONLY)return 1;
        assert(row(cb,ctx,"P1000123.JPG",32,bytes,56));
        return 2;
    }
    if(mode==MOVIE_ONLY||mode==OTHER_NUMBER){
        assert(row(cb,ctx,mode==MOVIE_ONLY?"P1000123.MOV":"P1000124.MOV",32,8192,56));
        return 1;
    }
    /* More than the recent catalog's twenty JPEGs, all newer. */
    for(unsigned i=0;i<60;i++){
        char name[18];sprintf(name,"P100%04u.JPG",751+i);
        assert(row(cb,ctx,name,32,4096,59));
    }
    assert(row(cb,ctx,"P1000123.JPG",16,4096,1));
    assert(row(cb,ctx,"P1000123.JPG",34,4096,1));
    assert(row(cb,ctx,"P1000123.JPG",36,4096,1));
    assert(row(cb,ctx,"P1000123.RW2",32,4096,1));
    assert(row(cb,ctx,"P1000123.MP4",32,4096,1));
    assert(row(cb,ctx,"P1000123.JPG.bak",32,4096,1));
    assert(row(cb,ctx,"P1010123.JPG",32,4096,1));
    assert(row(cb,ctx,"P1000123.jpg",32,4096,1));
    assert(row(cb,ctx,"H1000124.JPG",32,bytes,59));
    assert(row(cb,ctx,"H1000123.JPG.bak",32,bytes,59));
    if(mode==HDR_BEFORE||mode==HDR_ONLY)assert(row(cb,ctx,"H1000123.JPG",32,bytes,56));
    if(mode==NO_FILE||mode==WRONG_CARD||mode==HDR_ONLY)return 68;
    assert(row(cb,ctx,mode==RENAMED?"_1000123.JPG":"P1000123.JPG",32,bytes,mode==CHANGED?55:56));
    if(mode==DUP_NAME)assert(!row(cb,ctx,"_1000123.JPG",1,4096,1));
    if(mode==HDR_AFTER)assert(row(cb,ctx,"h1000123.jPg",1,bytes,52));
    return mode==FILE_FAIL?-9:69;
}
static int list(const char *path,s5_dir_cb cb,void *ctx){
    ++calls;assert(++depth==1);
    int rc=fixture(path,cb,ctx);
    --depth;return rc;
}
static const S5FsSvc fs={.version=2,.struct_size=sizeof(fs),.dir_list=list};

static void expect(unsigned scenario,int status,unsigned expected){
    LsPhoto out;
    memset(&out,0x5a,sizeof(out));
    calls=0;mode=scenario;
    assert(ls_pb_find(&fs,drive,100,123,&out)==status);
    assert(calls==expected&&!depth);
    if(status!=1){
        assert(!out.size&&!out.path[0]&&!out.name[0]&&!out.dir[0]);
    }else{
        assert(!strcmp(out.path+1,":\\DCIM\\100_PANA\\P1000123.JPG"));
        assert(out.path[0]==drive&&out.size==bytes&&out.date==20261231&&out.time==235556);
    }
}
static void suggestion(unsigned scenario,int status){
    LsPhoto out;
    memset(&out,0x5a,sizeof(out));
    calls=0;mode=scenario;
    assert(ls_pb_lookup(&fs,drive,100,123,&out,1)==status);
    assert(calls>=1&&calls<=2&&!depth);
    if(status==1){
        assert(out.path[0]==drive&&out.size==bytes);
        assert(!strcmp(out.path+1,":\\DCIM\\100_PANA\\P1000123.JPG"));
    }else{
        assert(!out.size&&!out.path[0]&&!out.name[0]&&!out.dir[0]);
    }
}
int main(void){
    (void)ls_photo_scan;
    LsPhoto out;
    S5FsSvc empty={0};
    assert(ls_pb_find(NULL,'A',100,123,&out)==-1);
    assert(ls_pb_find(&empty,'A',100,123,&out)==-1);
    assert(ls_pb_find(&fs,'A',100,123,NULL)==-1);
    assert(ls_pb_find(&fs,'C',100,123,&out)==-1);
    assert(ls_pb_find(&fs,'A',99,123,&out)==-1);
    assert(ls_pb_find(&fs,'A',1000,123,&out)==-1);
    assert(ls_pb_find(&fs,'A',100,0,&out)==-1);
    assert(ls_pb_find(&fs,'A',100,10000,&out)==-1);
    assert(!ls_pb_same(&fs,&out)&&!ls_pb_same(&fs,NULL)&&!calls);
    ls_photo_count=1;ls_photos[0].size=73;
    for(drive='A';drive<='B';drive++){
        bytes=4096;
        expect(NORMAL,1,2);
        /* An unmatched same-number RAW/movie on the other card blocks
         * automatic suggestions. Explicit lookup retains its 0 result.
         * A pair on the requested card still selects its actual JPEG. */
        expect(RAW_ONLY,0,2);expect(MOVIE_ONLY,0,2);expect(RAW_JPEG,1,2);
        suggestion(RAW_ONLY,-2);suggestion(MOVIE_ONLY,-2);suggestion(RAW_JPEG,1);
        suggestion(OTHER_NUMBER,0);suggestion(NO_DIR,0);suggestion(DIR_FAIL,-1);
        suggestion(FILE_FAIL,-2);suggestion(HDR_ONLY,-2);suggestion(HDR_BEFORE,-2);
        suggestion(DUP_NAME,-2);suggestion(EXTRA_DIR,-2);
        bytes=LSPL_MAX_BYTES+1u;suggestion(RAW_JPEG,-2);bytes=4096;
        expect(NO_DIR,0,1);expect(EXTRA_DIR,-2,1);expect(DUP_DIR,-2,1);
        expect(DIR_FAIL,-1,1);expect(FILE_FAIL,-1,2);expect(NO_FILE,0,2);
        expect(DUP_NAME,-2,2);
        expect(HDR_BEFORE,-2,2);expect(HDR_AFTER,-2,2);expect(HDR_ONLY,0,2);
        mode=HDR_XN;assert(ls_pb_find(&fs,drive,999,9999,&out)==-2&&!out.path[0]);
        bytes=3;expect(NORMAL,0,2);
        bytes=4;expect(NORMAL,1,2);
        bytes=LSPL_MAX_BYTES;expect(NORMAL,1,2);
        bytes=LSPL_MAX_BYTES+1u;expect(NORMAL,0,2);
        bytes=0x100001000ull;expect(NORMAL,0,2);
        bytes=4096;mode=NORMAL;
        assert(ls_pb_find(&fs,drive,999,9999,&out)==1&&ls_pb_same(&fs,&out));
        assert(!strcmp(out.path+1,":\\DCIM\\999XN001\\_ANA9999.JPG"));
        assert(ls_pb_find(&fs,drive,100,123,&out)==1&&ls_pb_same(&fs,&out));
        bytes++;assert(!ls_pb_same(&fs,&out));bytes--;
        mode=CHANGED;assert(!ls_pb_same(&fs,&out));
        mode=RENAMED;assert(!ls_pb_same(&fs,&out));
        mode=WRONG_CARD;assert(!ls_pb_same(&fs,&out));
        mode=DUP_NAME;assert(!ls_pb_same(&fs,&out));
        mode=HDR_AFTER;assert(!ls_pb_same(&fs,&out));
        mode=NORMAL;out.path[5]='.';assert(!ls_pb_same(&fs,&out));
        assert(ls_photo_count==1&&ls_photos[0].size==73);
    }
    puts("PASS suggestion A/B: RAW-only, movie-only, RAW+JPEG, other id, missing/error, HDR, duplicates, oversized");
    puts("PASS strict DCF lookup A/B, old images, exact metadata, no fallback, duplicate/error/HDR handling, recent list intact");
    return 0;
}
#endif
