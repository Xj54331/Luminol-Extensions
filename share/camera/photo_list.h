/* SPDX-License-Identifier: GPL-3.0-only
 * Manual SD catalog only. Enumerate DCIM and up to eight recent DCF
 * directories. No nested SDK calls from callbacks, no file or network I/O. */
#ifndef LUMISHARE_PHOTO_LIST_H
#define LUMISHARE_PHOTO_LIST_H
#include "s5_plugin_abi.h"
#define LSPL_FILES 20u
#define LSPL_DIRS 8u
#define LSPL_MAX_BYTES (32u*1024u*1024u)

typedef struct {
    char dir[9], name[13], path[40];
    uint32_t size, date, time; /* byte length, YYYYMMDD, HHMMSS */
} LsPhoto;
static LsPhoto ls_photos[LSPL_FILES];
static unsigned ls_photo_count;

typedef struct {
    char name[9];
    uint32_t date, time;
} LsPhotoDir;
typedef struct {
    LsPhotoDir dirs[LSPL_DIRS];
    char path[17];
    unsigned nd, nf;
} LsPhotoScan;

static int lspl_cmp(const char *x,const char *y){
    while(*x&&*x==*y){++x;++y;}
    return (int)(unsigned char)*x-(int)(unsigned char)*y;
}
static void lspl_copy(char *out,const char *in,unsigned n){
    for(unsigned i=0;i<n;++i)out[i]=in[i];
}
static int lspl_digits(const char *s,unsigned n){
    for(unsigned i=0;i<n;++i)if(s[i]<'0'||s[i]>'9')return 0;
    return 1;
}
static int lspl_order(const S5DirEntry *e,uint32_t date,uint32_t time,const char *dir,
                      uint32_t old_date,uint32_t old_time,const char *old_dir,const char *old_name){
    if(date!=old_date)return date>old_date?1:-1;
    if(time!=old_time)return time>old_time?1:-1;
    int d=lspl_cmp(dir,old_dir);
    return d||!old_name?d:lspl_cmp(e->name,old_name);
}
static void lspl_stamp(const S5DirEntry *e,uint32_t *day,uint32_t *clock){
    uint32_t date=0,time=0;
    if(e->year>=1980u&&e->year<=2107u&&e->month>=1u&&e->month<=12u&&
       e->day>=1u&&e->day<=31u&&e->hour<24u&&e->minute<60u&&e->second<60u){
        date=e->year*10000u+e->month*100u+e->day;
        time=e->hour*10000u+e->minute*100u+e->second;
    }
    *day=date;*clock=time;
}
static int lspl_entry(const S5DirEntry *e,void *ctx){
    LsPhotoScan *c=(LsPhotoScan *)ctx;
    const char *s=e->name;
    if(e->attr & ~(S5_DIR_ATTR_ARCHIVE|S5_DIR_ATTR_RDONLY|S5_DIR_ATTR_DIR))return 1;
    uint32_t date,time;
    lspl_stamp(e,&date,&time);
    if(!c->path[7]){
        if(!(e->attr&S5_DIR_ATTR_DIR)||s[0]=='0'||!lspl_digits(s,3)||s[8]||
           (lspl_cmp(s+3,"_PANA")&&lspl_cmp(s+3,"XN001")))return 1;
        unsigned i=0;
        for(;i<c->nd;++i){
            LsPhotoDir *d=c->dirs+i;
            if(!lspl_cmp(s,d->name))return 1;
            if(lspl_order(e,date,time,s,d->date,d->time,d->name,0)>0)break;
        }
        if(i==LSPL_DIRS)return 1;
        if(c->nd<LSPL_DIRS)++c->nd;
        for(unsigned j=c->nd-1;j>i;--j)c->dirs[j]=c->dirs[j-1];
        lspl_copy(c->dirs[i].name,s,9);
        c->dirs[i].date=date;c->dirs[i].time=time;
        return 1;
    }
    const char *dir=c->path+8;
    const char *prefix=dir[3]=='X'?"ANA":dir;
    if((e->attr&S5_DIR_ATTR_DIR)||e->size<4||e->size>LSPL_MAX_BYTES||
       (s[0]!='P'&&s[0]!='_')||s[1]!=prefix[0]||s[2]!=prefix[1]||s[3]!=prefix[2]||
       !lspl_digits(s+4,4)||s[12]||lspl_cmp(s+8,".JPG"))return 1;
    unsigned i=0;
    for(;i<c->nf;++i){
        LsPhoto *f=ls_photos+i;
        if(lspl_order(e,date,time,dir,f->date,f->time,f->dir,f->name)>0)break;
    }
    if(i==LSPL_FILES)return 1;
    /* Even duplicate listings with different timestamps must not yield
     * two selectable copies. A FAT directory cannot change sort order here. */
    for(unsigned j=0;j<c->nf;++j)
        if(!lspl_cmp(dir,ls_photos[j].dir)&&!lspl_cmp(s,ls_photos[j].name))return 1;
    if(c->nf<LSPL_FILES)++c->nf;
    for(unsigned j=c->nf-1;j>i;--j)
        lspl_copy((char *)&ls_photos[j],(const char *)&ls_photos[j-1],sizeof(LsPhoto));
    LsPhoto *f=ls_photos+i;
    lspl_copy(f->dir,dir,9);lspl_copy(f->name,s,13);
    lspl_copy(f->path,c->path,16);f->path[16]='\\';lspl_copy(f->path+17,s,13);
    f->size=(uint32_t)e->size;f->date=date;f->time=time;
    return 1; /* Never assume a FAT directory is ordered. */
}

static int ls_photo_scan(const S5FsSvc *fs,char drive){
    ls_photo_count=0;
    if((drive!='A'&&drive!='B')||!fs||
       fs->struct_size<offsetof(S5FsSvc,dir_list)+sizeof(fs->dir_list)||!fs->dir_list)return -1;
    LsPhotoScan c;
    c.nd=c.nf=0;
    lspl_copy(c.path,"A:\\DCIM",8);c.path[0]=drive;
    int rc=fs->dir_list(c.path,lspl_entry,&c);
    if(rc<0)return rc;
    c.path[7]='\\';
    for(unsigned i=0;i<c.nd&&c.nf<LSPL_FILES;++i){
        lspl_copy(c.path+8,c.dirs[i].name,9);
        rc=fs->dir_list(c.path,lspl_entry,&c);
        if(rc<0)return rc;
    }
    ls_photo_count=c.nf;
    return 0;
}
#endif
