#ifndef LUMISHARE_LYRA_PTR_H
#define LUMISHARE_LYRA_PTR_H
#include "lyra.h"

/* Expand just enough of a DNS name to identify a Lyra service or instance.
 * limit includes only the uncompressed part within this RR; a pointer can
 * reference a prior suffix elsewhere in the packet. */
static int lyra_ptr_name(const lyra_octet *d, unsigned limit, unsigned *pos,
                         lyra_octet *wire, unsigned *id)
{
    unsigned p=*pos, resume=0, jumps=0, n=0;
    for (;;) {
        if (p>=limit) return -1;
        unsigned k=d[p++];
        if (k>=192) {
            if (p>=limit || ++jumps>24) return -1;
            unsigned ref=((k&63u)<<8) | d[p];
            if (ref<12 || ref>=p-1) return -1;
            if (!resume) resume=p+1;
            limit=p-1;
            p=ref;
            continue;
        }
        if (k>63 || k>limit-p || n+1+k>255) return -1;
        if (n+1+k<=32) {
            wire[n]=(lyra_octet)k;
            for (unsigned j=0;j<k;j++) wire[n+1+j]=d[p+j];
        }
        n+=1+k;
        p+=k;
        if (!k) break;
    }
    *pos=resume?resume:p;
    if (n!=23 && n!=32) return 0;
    if (!lyra_equal(wire+n-23,22,"\012_lyra-mdns\004_udp\005local")) return 0;
    if (n==23) return 1;
    if (wire[0]!=8) return 0;
    unsigned x=0;
    for (unsigned i=1;i<=8;i++) {
        unsigned c=wire[i];
        if (c>='0' && c<='9') c-='0';
        else if ((c|32u)>='a' && (c|32u)<='f') c=(c|32u)-'a'+10;
        else return 0;
        x=(x<<4)|c;
    }
    *id=x;
    return 2;
}

/* Return one TXT/QU query for the first live PTR with no associated TXT.
 * Validate the entire message before writing output, even when TXT occurs
 * before PTR. Process small batches to bound stack use on the camera. */
static unsigned lyra_txt_query(const unsigned char *data, unsigned len,
                               unsigned char *out, unsigned cap)
{
    if (!data || !out || cap<48 || len<12 || len>9000 ||
        (lyra_be16(data+2)&0xfa0fu)!=0x8000u) return 0;
    unsigned q=lyra_be16(data+4), an=lyra_be16(data+6), ns=lyra_be16(data+8);
    unsigned count=an+ns+lyra_be16(data+10), start=12, id=0, cursor=0;
    lyra_octet wire[32];
    for (unsigned i=0;i<q;i++) {
        if (lyra_ptr_name(data,len,&start,wire,&id)<0 || len-start<4) return 0;
        start+=4;
    }
    while (cursor<count) {
        unsigned ids[8], offsets[8], used=0, skip=0;
        for (unsigned pass=0; pass<2; pass++) {
            unsigned p=start;
            for (unsigned i=0;i<count;i++) {
                int owner=lyra_ptr_name(data,len,&p,wire,&id);
                if (owner<0 || len-p<10) return 0;
                const lyra_octet *rr=data+p;
                unsigned type=lyra_be16(rr), n=lyra_be16(rr+8);
                int eligible=(i<an || i>=an+ns) && (lyra_be16(rr+2)&0x7fffu)==1;
                p+=10;
                if (n>len-p) return 0;
                int suppress=0;
                if (type==12) {
                    unsigned target=p;
                    int inst=lyra_ptr_name(data,p+n,&target,wire,&id);
                    if (inst<0 || target!=p+n) return 0;
                    if (eligible && owner==1 && inst==2) {
                        if (rr[4]&128) return 0;
                        if (!lyra_be16(rr+4) && !lyra_be16(rr+6)) suppress=1;
                        else if (!pass && i>=cursor && used<8) {
                            ids[used]=id;
                            offsets[used++]=p;
                            cursor=i+1;
                        }
                    }
                } else if (type==16 && eligible && owner==2) {
                    if (!n || (rr[4]&128)) return 0;
                    for (unsigned j=0; j<n;) {
                        j+=1u+data[p+j];
                        if (j>n) return 0;
                    }
                    suppress=1;
                }
                if (pass && suppress) {
                    for (unsigned j=0;j<used;j++)
                        if (ids[j]==id) skip|=1u<<j;
                }
                p+=n;
            }
            if (p!=len || !used) return 0;
        }
        for (unsigned j=0;j<used;j++) {
            if (skip&(1u<<j)) continue;
            unsigned p=offsets[j];
            if (lyra_ptr_name(data,len,&p,wire,&id)!=2) return 0;
            for (unsigned k=0;k<12;k++) out[k]=(lyra_octet)(k==5);
            for (unsigned k=0;k<32;k++) out[12+k]=wire[k];
            out[44]=0; out[45]=16; out[46]=128; out[47]=1;
            return 48;
        }
        if (used<8) return 0;
    }
    return 0;
}
#endif
