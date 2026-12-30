/* SPDX-License-Identifier: GPL-3.0-only
 * Host interop entrypoints. No I/O and no device/network operations. */
#include "crypto.h"
#include "session.h"
#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API
#endif
API int test_begin(const uint8_t seed[32]){
    ls_crypto_shutdown();ls_session_reset();
    return ls_rng_init(seed,(const uint8_t *)"LumiShareTest",13);
}
API void test_single(unsigned on){ls_hs.single_link=on;}
API void test_cleanup(void){
    ls_session_reset();ls_crypto_shutdown();
}
API uint32_t test_remote(void){return ls_remote();}
API unsigned test_frame(unsigned phase,uint8_t *out,unsigned cap,unsigned mode,
                        uint64_t ms,const uint8_t *digest){
    return ls_session_build(phase,out,cap,mode,ms,digest);
}
API int test_reply(unsigned phase,const uint8_t *in,unsigned n){
    return ls_session_read(phase,in,n);
}
API unsigned test_ping(const uint8_t *in,unsigned n,uint8_t *out,unsigned cap){
    return ls_ping_reply(in,n,out,cap);
}
API int test_number(const uint8_t *in,unsigned n,unsigned tag,uint64_t *v){
    return pb_getnum(in,n,tag,v);
}
API unsigned test_encode(uint8_t *out,unsigned cap,unsigned tag,uint64_t v){
    Pb w={out,0,cap};
    return pb_num(&w,tag,v)?w.n:0;
}
