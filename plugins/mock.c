#define CLEAN_TEST
#include "lumicln.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int recording,xn;
static int dual,visible=1,fail=-1,done,n,pending;
static unsigned now;
static S5DirEntry files[120];
static const S5UiDialogSpec *dlg;
static int open_ui(void){return visible;}
static int exists(const char *path){return *path=='A' || dual;}
static int validate(const char *path){return xn?strncmp(path,ROOT "\\160XN001\\",17):strncmp(path,ROOT "\\100_PANA\\",17);}
static int fake_delete(const char *path){
    assert(!validate(path) && phase==DELETE_BATCH);
    if(fail==done)return -1;
    for(int i=0;i<n;i++)if(!strcmp(files[i].name,path+17)){
        assert(files[i].attr==32 && i<73);
        files[i].name[0]=0;done++;return 0;
    }
    assert(0);return -1;
}
static int list(const char *path,s5_dir_cb cb,void *v){
    if(!strcmp(path,ROOT)){
        S5DirEntry a={.name="100_PANA",.attr=16},b={.name="100_OTHER",.attr=16};
        if(xn)strcpy(a.name,"160XN001");cb(&b,v);cb(&a,v);return 2;
    }
    assert(!strcmp(path,xn?ROOT "\\160XN001":ROOT "\\100_PANA"));
    for(int i=0;i<n;i++)if(files[i].name[0] && !cb(&files[i],v))break;
    return n;
}
static int show(const S5UiDialogSpec *s){assert(!s->default_btn && s->btn_right);dlg=s;return 0;}
static void invalidate(void){}
static unsigned tick(void){return now;}
static int post(uint32_t t,uint8_t pr,s5_sched_job_cb cb,void *v){
    assert(cb==work && !pending);pending=1;return 0;
}
static void drain(void){int guard=50;while(pending){assert(--guard);pending=0;work(0);}}
static void sample(int m){
    set(0,m);done=n=0;fail=-1;
    memset(files,0,sizeof(files));
    for(;n<73;n++)sprintf(files[n].name,"P100%04d.%s",n+1,exts[n%4]);
    if(xn)for(int j=0;j<n;j++)memcpy(files[j].name,j%2?"PANA":"_ANA",4);
    const char *bad[]={"P1000021.S5P","P1000001.JPG.bak","P1010001.JPG","../a.JPG","P1000/01.JPG","P1000300.JPG","P1000400.MOV","P1000500.RW2","P1000600.MP4"};
    for(int i=0;i<9;i++)strcpy(files[n++].name,bad[i]);
    for(int i=0;i<n;i++){files[i].attr=32;files[i].size=1<<20;}
    for(int i=0;i<4;i++)files[n-1-i].attr|=1<<i;
    scan(0);drain();assert(phase==READY && !done && total==(m==0?73:m==1?37:36));
    assert(bytes==((uint64_t)total<<20));confirm(0);assert(phase==ASK);
}
static void answer(int yes){dlg->on_result(0,yes);drain();assert(phase==IDLE);}
int main(void){
    fs=&(S5FsSvc){.dir_list=list,.file_exists=exists,.dir_exists=exists,.validate_83=validate,.unlink=fake_delete};
    ui=&(S5UiSvc){.is_open=open_ui,.invalidate=invalidate,.show_dialog=show};
    sched=&(S5SchedSvc){.post_deferred=post};sys=&(S5SysSvc){.tick_ms=tick};
    sample(0);answer(0);assert(!done);
    sample(0);answer(-1);assert(!done);
    sample(0);files[4].attr|=1;answer(1);assert(!done);
    sample(0);files[4].size++;answer(1);assert(!done);
    sample(0);now+=60001;answer(1);assert(!done);
    sample(0);dual=1;answer(1);assert(!done);dual=0;
    sample(0);recording=1;answer(1);assert(!done);recording=0;
    sample(0);visible=0;answer(1);assert(!done);visible=1;
    sample(0);fail=33;answer(1);assert(done==33 && removed==33);
    for(int m=0;m<3;m++){sample(m);answer(1);assert(done==total && done==removed);}
    assert(!folder("160XN001x") && media("PANA001X.JPG","160XN001")==-1 && media("PANA0011.JPG","117_PANA")==-1);
    xn=1;
    for(int m=0;m<3;m++){sample(m);answer(1);assert(done==total && done==removed);}
    puts("PASS mock only: scopes, exclusions, cancel, timeout, recording, dual, exit, changed files, partial failure, multi-batch");
}
