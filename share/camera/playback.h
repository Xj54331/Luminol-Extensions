/* SPDX-License-Identifier: GPL-3.0-only
 * Resolve a specific, externally supplied S5 DCF number on one card.
 * This helper does not infer what the stock playback screen displays.
 * Call from a deferred job, never a key, graphics or directory callback.
 * No writes, file reads, nested list calls, or changes to the recent list. */
#ifndef LUMISHARE_PLAYBACK_H
#define LUMISHARE_PLAYBACK_H
#include "photo_list.h"
#include "common/s5_mem.h"

typedef struct {
    unsigned folder, number, matches, hdr, numbered;
    LsPhoto photo;
} LsPbQuery;

static unsigned ls_pb_num(const char *text,unsigned n){
    unsigned v=0;
    for(unsigned i=0;i<n;i++){
        if(text[i]<'0'||text[i]>'9')return 0;
        v=10u*v+(unsigned)(text[i]-'0');
    }
    return v;
}

static int ls_pb_dir(const S5DirEntry *e,void *opaque){
    LsPbQuery *q=(LsPbQuery *)opaque;
    const char *s=e->name;
    if(!(e->attr&S5_DIR_ATTR_DIR)||
       (e->attr&~(S5_DIR_ATTR_ARCHIVE|S5_DIR_ATTR_RDONLY|S5_DIR_ATTR_DIR))||
       ls_pb_num(s,3)!=q->folder||
       (lspl_cmp(s+3,"_PANA")&&lspl_cmp(s+3,"XN001")))return 1;
    if(++q->matches!=1)return 0;
    lspl_copy(q->photo.dir,s,9);
    return 1;
}

static int ls_pb_file(const S5DirEntry *e,void *opaque){
    LsPbQuery *q=(LsPbQuery *)opaque;
    const char *s=e->name;
    const char *prefix=q->photo.dir[3]=='X'?"ANA":q->photo.dir;
    if((e->attr&~(S5_DIR_ATTR_ARCHIVE|S5_DIR_ATTR_RDONLY))||
       (s[0]!='P'&&s[0]!='_'&&s[0]!='H'&&s[0]!='h')||
       s[1]!=prefix[0]||s[2]!=prefix[1]||s[3]!=prefix[2]||
       ls_pb_num(s+4,4)!=q->number)return 1;
    if(s[8]=='.')q->numbered=1;
    /* hdrgm.c copies the basename and replaces byte 0 with 'H'. A DCF
     * number cannot distinguish the original and its HDR derivative.
     * Never offer an H file as the original, even when it is alone. */
    if(s[0]=='H'||s[0]=='h'){
        if(s[8]=='.'&&(s[9]|32)=='j'&&(s[10]|32)=='p'&&(s[11]|32)=='g'&&!s[12])
            q->hdr=1;
        return 1;
    }
    if(lspl_cmp(s+8,".JPG"))return 1;
    /* Do not prefer a smaller file when two names share the same DCF id. */
    if(++q->matches!=1)return 0;
    if(e->size<4||e->size>LSPL_MAX_BYTES)return 1;
    lspl_copy(q->photo.name,s,13);
    q->photo.size=(uint32_t)e->size;
    lspl_stamp(e,&q->photo.date,&q->photo.time);
    return 1;
}

/* 1 unique match, 0 absent/unsupported, -1 I/O/invalid, -2 ambiguous.
 * A failure leaves no sendable file in out. No fallback to a recent file. */
/* During suggestion, a non-JPEG or failed read in an existing DCF
 * directory is a conflict too. Do not infer that the other card wins. */
static int ls_pb_lookup(const S5FsSvc *fs,char drive,unsigned folder,unsigned number,LsPhoto *out,int suggest){
    if(!out)return -1;
    s5_memzero(out,sizeof(*out));
    if((drive!='A'&&drive!='B')||folder<100||folder>999||number<1||number>9999||
       !fs||fs->struct_size<offsetof(S5FsSvc,dir_list)+sizeof(fs->dir_list)||!fs->dir_list)return -1;
    LsPbQuery q;s5_memzero(&q,sizeof(q));q.folder=folder;q.number=number;
    char *p=q.photo.path;
    lspl_copy(p,"A:\\DCIM",8);p[0]=drive;
    if(fs->dir_list(p,ls_pb_dir,&q)<0)return -1;
    if(q.matches!=1)return q.matches?-2:0;
    p[7]='\\';lspl_copy(p+8,q.photo.dir,9);
    q.matches=0;
    if(fs->dir_list(p,ls_pb_file,&q)<0)return suggest?-2:-1;
    if(q.matches>1||(q.matches&&q.hdr))return -2;
    if(!q.photo.size)return suggest&&q.numbered?-2:0;
    p[16]='\\';lspl_copy(p+17,q.photo.name,13);
    lspl_copy((char*)out,(const char*)&q.photo,sizeof(*out));
    return 1;
}

static int ls_pb_find(const S5FsSvc *fs,char drive,unsigned folder,unsigned number,LsPhoto *out){
    return ls_pb_lookup(fs,drive,folder,number,out,0);
}

/* Reconstruct only a whitelisted path, never enumerate an arbitrary caller
 * string. Same name, size and timestamp are metadata checks, not content ID. */
static int ls_pb_same(const S5FsSvc *fs,const LsPhoto *picked){
    if(!picked||picked->dir[8]||picked->name[12]||picked->path[29])return 0;
    LsPhoto now;
    if(ls_pb_find(fs,picked->path[0],ls_pb_num(picked->dir,3),ls_pb_num(picked->name+4,4),&now)!=1)return 0;
    return now.size==picked->size&&now.date==picked->date&&now.time==picked->time&&
           !lspl_cmp(now.dir,picked->dir)&&!lspl_cmp(now.name,picked->name)&&!lspl_cmp(now.path,picked->path);
}
#endif
