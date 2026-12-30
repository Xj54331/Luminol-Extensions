#ifndef LUMISHARE_LYRA_H
#define LUMISHARE_LYRA_H

/* Read-only Lyra observation. Pass the entire DNS message, excluding UDP.
 * Source port and link checks belong to the transport. No identity is saved. */
typedef unsigned char lyra_octet;
typedef struct { unsigned instance,port,medium; } LyraEndpoint;

static unsigned lyra_be16(const lyra_octet *p)
{
    return ((unsigned)p[0] << 8) | p[1];
}

static int lyra_equal(const lyra_octet *s, unsigned n, const char *lower)
{
    while (n && *lower) {
        unsigned ch = *s++;
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        if (ch != (unsigned)*lower++) return 0;
        --n;
    }
    return !n && !*lower;
}

/* -1 malformed, 0 other name, 1 instance._lyra-mdns._udp.local.
 * Compressed suffixes have to finish before the referring pointer. */
static int lyra_name(const lyra_octet *d, unsigned len, unsigned *next, unsigned *id)
{
    unsigned p = *next, limit = len, resume = 0, jumps = 0;
    unsigned count = 0, expanded = 1, match = 1, key = 0;
    for (;;) {
        if (p >= limit) return -1;
        unsigned n = d[p++];
        if (!n) {
            *next = resume ? resume : p;
            *id = key;
            return match && count == 4;
        }
        if (n >= 192) {
            if (p >= limit || ++jumps > 24) return -1;
            unsigned offset = ((n & 63u) << 8) | d[p];
            if (offset < 12 || offset >= p-1) return -1;
            if (!resume) resume = p+1;
            limit = p-1;
            p = offset;
            continue;
        }
        expanded += n+1;
        if (n > 63 || n > limit-p || expanded > 255) return -1;
        if (!count && n == 8) {
            for (unsigned i=0; i<8; ++i) {
                unsigned c = d[p+i];
                if (c >= '0' && c <= '9') c -= '0';
                else if (c >= 'a' && c <= 'f') c -= 'a'-10;
                else if (c >= 'A' && c <= 'F') c -= 'A'-10;
                else { match=0; break; }
                key = (key << 4) | c;
            }
        } else if (count == 1) match &= lyra_equal(d+p,n,"_lyra-mdns");
        else if (count == 2) match &= lyra_equal(d+p,n,"_udp");
        else if (count == 3) match &= lyra_equal(d+p,n,"local");
        else match=0;
        ++count;
        p += n;
    }
}

/* One TXT string has room for at most 247 encoded bytes after "appdata=". */
static unsigned lyra_decode(const lyra_octet *s, unsigned n, lyra_octet *out)
{
    if (!n || n > 247) return 0;
    unsigned total = n, value = 0, bits = 0, used = 0;
    while (n && s[n-1] == '=') --n;
    if ((n & 3u) == 1 || total-n > 2 || (total != n && (total & 3u))) return 0;
    for (unsigned i=0; i<n; ++i) {
        unsigned c = s[i];
        if (c >= 'A' && c <= 'Z') c -= 'A';
        else if (c >= 'a' && c <= 'z') c -= 'a'-26;
        else if (c >= '0' && c <= '9') c = c-'0'+52;
        else if (c == '+') c = 62;
        else if (c == '/') c = 63;
        else return 0;
        value = (value << 6) | c;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out[used++] = (lyra_octet)(value >> bits);
        }
    }
    return (value & ((1u << bits)-1)) ? 0 : used;
}

/* The public phone label is untrusted UI text. Keep short, unambiguous
 * printable text only. Preserve complete UTF-8 characters, strip formatting
 * controls and reject invalid/truncated input instead of reinterpreting it. */
#define LYRA_LABEL_BYTES 24u
typedef struct {
    unsigned ttl_ms, withdrawn;
    char label[LYRA_LABEL_BYTES+1];
} LyraView;

static void lyra_label(char *dst,const lyra_octet *src,unsigned n)
{
    unsigned pos=0,used=0,width=0,space=0,text=0,full=0;
    while(pos<n) {
        unsigned start=pos,ch=src[pos++],more=0,min=0;
        if(ch>=128) {
            if(ch<194||ch>244) goto invalid;
            if(ch<224){more=1;min=128;ch&=31;}
            else if(ch<240){more=2;min=2048;ch&=15;}
            else {more=3;min=65536;ch&=7;}
            if(n-pos<more)goto invalid;
            for(unsigned k=0;k<more;k++) {
                unsigned c=src[pos++];
                if((c&192)!=128)goto invalid;
                ch=(ch<<6)|(c&63);
            }
            if(ch<min||ch>0x10ffff||(ch>=0xd800&&ch<=0xdfff))goto invalid;
        }
        if(full)continue;
        unsigned basic=(ch>='0'&&ch<='9')||(ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z');
        unsigned wide=(ch>=0x3400&&ch<=0x9fff)||(ch>=0x3041&&ch<=0x3096)||
                      (ch>=0x30a1&&ch<=0x30fa)||(ch>=0xac00&&ch<=0xd7a3);
        if(!basic&&!wide&&ch!='-'&&ch!='_'&&ch!='+'&&ch!='.'&&ch!='('&&ch!=')'&&ch!='\''){
            space=used!=0;
            continue;
        }
        if(width+space+1+wide>16||used+space+(pos-start)>LYRA_LABEL_BYTES){full=1;continue;}
        if(space)dst[used++]=' ';
        width+=space+1+wide;
        space=0;
        if(basic||wide)text=1;
        while(start<pos)dst[used++]=(char)src[start++];
    }
    if(text){dst[used]=0;return;}
invalid:
    dst[0]=0;
}

static int lyra_txt(const lyra_octet *p, unsigned left, unsigned id, int live, LyraEndpoint *out, char *name)
{
    lyra_octet body[186];
    unsigned size=0, medium=0;
    while (left) {
        unsigned n=*p++, k=0;
        if (n > --left) return 0;
        while (k<n && p[k]!='=') ++k;
        int app = lyra_equal(p,k,"appdata"), med = lyra_equal(p,k,"mediumtype");
        if (app || med) {
            if (k == n) return 0;
            const lyra_octet *s = p+k+1;
            unsigned m = n-k-1;
            if (m && !s[m-1]) --m;
            if (app) {
                if (size) return 0;
                size = lyra_decode(s,m,body);
                if (!size) return 0;
            } else {
                if (medium || !(lyra_equal(s,m,"128") || lyra_equal(s,m,"256"))) return 0;
                medium = lyra_equal(s,m,"128") ? 128u : 256u;
            }
        }
        p += n;
        left -= n;
    }
    if (!medium || size<7 || body[2]!=1 ||
        ((lyra_be16(body+3)<<16) | lyra_be16(body+5)) != id) return 0;
    unsigned pos = 7, flags=body[1], share=0, port=0, label=0, label_n=0;
    if (flags & 1) pos += 2;
    if (flags & 2) pos += 2;
    if (flags & 4) pos += 3;
    while (pos<size) {
        if (size-pos<2) return 0;
        unsigned tag=body[pos], n=body[pos+1];
        pos+=2;
        if (n>size-pos) return 0;
        if (tag==1) {
            if (share || !n || n>4) return 0;
            share = (body[pos+n-1] & 128) ? 2 : 1;
        } else if (tag==2) {
            if (label || !n) return 0;
            label=pos;label_n=n;
        } else if (tag==10) {
            if (port || n<3 || !(body[pos]&1)) return 0;
            port=lyra_be16(body+pos+1);
            if (port<1024) return 0;
        }
        pos+=n;
    }
    if (!share || !port) return 0;
    if(out&&live&&share==2){
        out->instance=id;out->port=port;out->medium=medium;
        if(name){
            name[0]=0;
            /* The protected-label bit forbids treating tag 2 as a visible name. */
            if(label&&!(flags&8))lyra_label(name,body+label,label_n);
        }
    }
    return live ? (int)share : 1;
}

/* 0 damaged/unrelated; 1 phone off/goodbye; 2 at least one live phone.
 * Observation only, not permission to contact a device. */
static int lyra_records_view(const unsigned char *data, unsigned len, LyraEndpoint *out,
                             const LyraEndpoint *watch, LyraView *view)
{
    if(view){view->ttl_ms=0;view->withdrawn=0;view->label[0]=0;}
    if (!data || len<12 || len>9000 || (lyra_be16(data+2)&0xfa0fu)!=0x8000u) return 0;
    unsigned questions=lyra_be16(data+4), answers=lyra_be16(data+6);
    unsigned authority=lyra_be16(data+8), extra=lyra_be16(data+10), p=12, id;
    int status=0;
    LyraEndpoint active={0,0,0},item={0,0,0};
    for (unsigned i=0; i<questions; ++i) {
        if (lyra_name(data,len,&p,&id)<0 || len-p<4) return 0;
        p+=4;
    }
    for (unsigned i=0; i<answers+authority+extra; ++i) {
        int match=lyra_name(data,len,&p,&id);
        if (match<0 || len-p<10) return 0;
        const lyra_octet *rr=data+p;
        unsigned n=lyra_be16(rr+8);
        p+=10;
        if (n>len-p) return 0;
        if ((i<answers || i>=answers+authority) && (lyra_be16(rr+2)&0x7fffu)==1) {
            unsigned type=lyra_be16(rr);
            int live=lyra_be16(rr+4)||lyra_be16(rr+6);
            /* While rechecking an already chosen endpoint, fail closed
             * on its withdrawal even in a mixed live/goodbye packet. */
            if(watch&&match&&id==watch->instance&&!live&&(type==16||type==33)){
                if(view)view->withdrawn=1;
                return 1;
            }
            if (match && type==16) {
                if (rr[4]&128) { if(out)return 0; }
                else {
                    char name[LYRA_LABEL_BYTES+1];
                    int state=lyra_txt(data+p,n,id,live,&item,view?name:0);
                    if(watch&&id==watch->instance&&state==1){
                        if(view)view->withdrawn=1;
                        return 1;
                    }
                    if(out){
                        if(!state||(status&&state!=status))return 0;
                        if(state==2){
                            if(active.port&&(active.port!=item.port||active.medium!=item.medium||
                                             active.instance!=item.instance))return 0;
                            if(view){
                                unsigned ttl=(lyra_be16(rr+4)<<16)|lyra_be16(rr+6);
                                unsigned ms=ttl>=50u?50000u:ttl*1000u;
                                if(!active.port){
                                    unsigned j=0;
                                    do{view->label[j]=name[j];}while(name[j++]);
                                    view->ttl_ms=ms;
                                }else{
                                    if(ms<view->ttl_ms)view->ttl_ms=ms;
                                    unsigned j=0;
                                    while(name[j]&&name[j]==view->label[j])j++;
                                    if(name[j]!=view->label[j])view->label[0]=0;
                                }
                            }
                            active.instance=item.instance;active.port=item.port;active.medium=item.medium;
                        }
                    }
                    if (state>status) status=state;
                }
            }
            if(out&&!live){
                /* Never use a TXT record if this answer also withdraws a
                 * Lyra instance via SRV or PTR, regardless of RR order. */
                if(match&&type==33)return 0;
                if(type==12){
                    unsigned next=p,rid;
                    int inst=lyra_name(data,p+n,&next,&rid);
                    if(watch&&inst==1&&next==p+n&&rid==watch->instance){
                        if(view)view->withdrawn=1;
                        return 1;
                    }
                    if(inst!=0||next!=p+n)return 0;
                }
            }
        }
        p+=n;
    }
    if(p!=len)return 0;
    if(out&&status==2){
        out->instance=active.instance;out->port=active.port;out->medium=active.medium;
    }
    return status;
}
static inline int lyra_records_ex(const unsigned char *data, unsigned len, LyraEndpoint *out,
                                  const LyraEndpoint *watch)
{
    return lyra_records_view(data,len,out,watch,0);
}
/* The observation-only API retains v0.3 behavior. Selection requires an
 * unambiguous live tuple and the transport still checks the source IP. */
static inline int lyra_parse(const unsigned char *data,unsigned len)
{
    return lyra_records_ex(data,len,0,0);
}
static inline int lyra_endpoint(const unsigned char *data,unsigned len,LyraEndpoint *out)
{
    if(!out)return 0;
    out->instance=0;out->port=0;out->medium=0;
    return lyra_records_ex(data,len,out,0);
}
#endif
