/* SPDX-License-Identifier: GPL-3.0-only
 * Host fixture checks. Compile using test_express.py (no network or files sent).
 * Defining EX_ARM_SMOKE retains real symbols to inspect ARM link dependencies. */
#include "express.h"
#ifdef EX_ARM_SMOKE
unsigned exercise(uint8_t *o,unsigned cap,const uint8_t *p,unsigned n,const char *t){
    uint32_t ch=ex_channel(p,n);
    uint16_t port;
    uint8_t nr;
    unsigned stream=0;
#if EX_ENABLE_STREAM
    stream=ex_stream_start(o,cap,ch)+ex_mode(p,n)+ex_metadata(o,cap,0,EX_SAMPLE_SIZE)+ex_done(p,n)
         +ex_finish(o,cap,ch,t)+ex_complete(p,n,t);
#endif
    return stream+ex_start(o,cap)+ex_hello(p,n,&port,&nr)+ex_invite(o,cap,ch,t)+ex_receipt(p,n,t);
}
#else
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "build/express_cases.h"
#define FRAME(a) a,(unsigned)sizeof(a)
static const char *task="1730000001234";
int main(void){
    uint8_t out[320],key[16],count;
    uint16_t port;
    assert(ex_start(FRAME(out))==sizeof(start)&&!memcmp(out,start,sizeof(start)));
    assert(ex_start(NULL,sizeof(out))==0);
    assert(ex_channel(FRAME(channel))==7);
    assert(ex_channel(FRAME(failed_channel))==0);
    assert(ex_channel(FRAME(empty_channel))==0);
    assert(ex_channel(FRAME(huge_channel))==0);
    assert(ex_channel(FRAME(duplicate_channel))==0);
    assert(ex_stream_hello(FRAME(hello),&port,&count,key)==1);
    assert(count==4&&port==44001);
    for(unsigned i=0;i<16;++i)assert(key[i]==i);
    assert(ex_hello(FRAME(hello_min),&port,&count)==1&&port==1024&&count==1);
    assert(ex_hello(FRAME(hello_max),&port,&count)==1&&port==65535&&count==8);
    assert(ex_hello(FRAME(hello),NULL,&count)==0);
#define NOHELLO(arr) do {port=42;count=9;assert(!ex_hello(FRAME(arr),&port,&count));assert(!port&&!count);}while(0)
    NOHELLO(hello_small);NOHELLO(hello_huge);NOHELLO(hello_empty);
    NOHELLO(hello_many);NOHELLO(hello_bad_key);NOHELLO(hello_dup);
    assert(ex_hello(FRAME(hello_high),&port,&count)&&port==44001&&count==4);
    assert(ex_hello(FRAME(hello_64),&port,&count)&&port==44001&&count==4);
    NOHELLO(hello_65);NOHELLO(hello_high_dup);NOHELLO(hello_wrong_count);
    NOHELLO(hello_bad_type);NOHELLO(hello_bad_len);
    assert(ex_invite(FRAME(out),7,task)==sizeof(invite));
    assert(!memcmp(out,invite,sizeof(invite)));
    assert(ex_invite(FRAME(out),7,"1")==sizeof(invite_min));
    assert(!memcmp(out,invite_min,sizeof(invite_min)));
    assert(ex_invite(FRAME(out),7,"12345678901234567890")==sizeof(invite_max));
    assert(!memcmp(out,invite_max,sizeof(invite_max)));
    assert(!ex_invite(FRAME(out),0,task));
    assert(!ex_invite(FRAME(out),7,"123456789012345678901"));
    assert(!ex_invite(FRAME(out),7,NULL)&&!ex_invite(FRAME(out),7,""));
    assert(!ex_invite(FRAME(out),7,"1a")&&!ex_invite(NULL,sizeof(out),7,task));
    for(unsigned i=0;i<sizeof(invite);i++){
        memset(out,0x77,sizeof(out));
        assert(!ex_invite(out,i,7,task));
        for(unsigned j=i;j<sizeof(out);j++)assert(out[j]==0x77);
    }
    assert(ex_receipt(FRAME(approved),task)==1);
    assert(ex_receipt(FRAME(approved_task),task)==1);
    assert(ex_receipt(FRAME(approved_default),task)==1);
    assert(ex_receipt(FRAME(declined),task)==0);
    assert(ex_receipt(FRAME(approved_task),"1")==-1);
    assert(ex_receipt(FRAME(wrong_serial),task)==-1);
    assert(ex_receipt(FRAME(wrong_kind),task)==-1);
    assert(ex_receipt(FRAME(wrong_wire),task)==-1);
    assert(ex_receipt(FRAME(multipart),task)==-1);
    assert(ex_receipt(FRAME(duplicate_error),task)==-1);
    assert(ex_receipt(FRAME(duplicate_event),task)==-1);
    assert(ex_receipt(NULL,sizeof(approved),task)==-1);
    for(unsigned i=0;i<sizeof(channel);i++)assert(!ex_channel(channel,i));
    for(unsigned i=0;i<sizeof(hello);i++)assert(!ex_hello(hello,i,&port,&count));
    for(unsigned i=0;i<sizeof(approved);i++)assert(ex_receipt(approved,i,task)==-1);
    for(unsigned i=0;i<sizeof(hello);i++){
        memcpy(out,hello,sizeof(hello));
        for(unsigned j=0;j<256;j++){
            out[i]=j;
            int ok=ex_hello(out,sizeof(hello),&port,&count);
            assert(ok?(port>=1024&&count>=1&&count<=8):(!count&&!port));
        }
    }
    puts("PASS Express desktop wire equality, proxy, capabilities, invitation, receipts, malformed frames and bounds");
#if EX_ENABLE_STREAM
    assert(ex_stream_start(FRAME(out),7)==sizeof(stream_start)&&!memcmp(out,stream_start,sizeof(stream_start)));
    assert(!ex_stream_start(out,sizeof(stream_start)-1,7)&&!ex_stream_start(FRAME(out),0));
    assert(ex_mode(FRAME(mode1))==1&&ex_mode(FRAME(mode2))==2);
    assert(!ex_mode(FRAME(bad_mode))&&!ex_mode(FRAME(wrong_stream)));
    assert(ex_metadata(FRAME(out),0,12246)==68&&sizeof(meta)==68&&!memcmp(out,meta,68));
    assert(ex_metadata(FRAME(out),12246,0)==68&&sizeof(eof)==68&&!memcmp(out,eof,68));
    assert(!ex_metadata(FRAME(out),0,12245)&&!ex_metadata(FRAME(out),12247,0));
    assert(!ex_metadata(out,67,12246,0));
    assert(ex_done(FRAME(done))&&!ex_done(FRAME(bad_done)));
    assert(ex_finish(FRAME(out),7,task)==sizeof(finish)&&!memcmp(out,finish,sizeof(finish)));
    assert(!ex_finish(out,sizeof(finish)-1,7,task)&&!ex_finish(FRAME(out),0,task));
    assert(ex_complete(FRAME(complete),task)==1&&ex_complete(FRAME(complete_task),task)==1);
    assert(!ex_complete(FRAME(bad_complete),task)&&ex_complete(FRAME(invalid_complete),task)==-1);
    assert(ex_complete(FRAME(approved),task)==-1&&ex_receipt(FRAME(complete),task)==-1);
    for(unsigned i=0;i<sizeof(mode1);i++)assert(!ex_mode(mode1,i));
    for(unsigned i=0;i<sizeof(done);i++)assert(!ex_done(done,i));
    for(unsigned i=0;i<sizeof(complete);i++)assert(ex_complete(complete,i,task)==-1);
    assert(!ex_file_invite(FRAME(out),7,task,"../A.JPG",44));
    assert(!ex_file_invite(FRAME(out),7,task,"P1234567.RW2",4096));
    assert(!ex_file_invite(FRAME(out),7,task,"P1234567.JPG",0));
    assert(!ex_file_invite(FRAME(out),7,task,"P1234567.JPG",33554433));
    assert(ex_file_invite(FRAME(out),7,task,"P1000123.JPG",33554432));
    assert(ex_file_start(FRAME(out),7,"P1000123.JPG",33554432));
    assert(!ex_file_start(FRAME(out),7,"TOOLONG12.JPG",128));
    assert(ex_file_metadata(FRAME(out),12288,10,12298)==68);
    assert(ex_file_metadata(FRAME(out),12298,0,12298)==68);
    assert(!ex_file_metadata(FRAME(out),12298,1,12298));
    assert(!ex_file_metadata(FRAME(out),0,0,12298));
    assert(!ex_file_metadata(FRAME(out),UINT32_MAX,8,16));
    puts("PASS single-sample stream manifest, metadata, empty block, final status and completion receipt");
#endif
    return 0;
}
#endif
