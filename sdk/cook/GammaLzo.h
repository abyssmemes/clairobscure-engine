#pragma once
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace GammaLzo {
using Byte=unsigned char;
using Bytes=std::vector<Byte>;
inline void require(bool ok){
    if(!ok)throw std::runtime_error("Invalid X-Ray resource");
}
// LZO1X resource payload. Short match codes depend on the preceding literal run.
inline void expand(const Bytes& src, Byte* dst, size_t size) {
    size_t p=0, written=0;
    auto next=[&]() -> unsigned { require(p<src.size()); return src[p++]; };
    auto pair=[&]() { unsigned low=next(); return low|(next()<<8); };
    auto literals=[&](size_t n) {
        require(n<=src.size()-p && n<=size-written);
        std::memcpy(dst+written,src.data()+p,n);
        p+=n;
        written+=n;
    };
    auto length=[&](unsigned field,unsigned mask) -> size_t {
        if (field) return field;
        size_t n=mask;
        unsigned b;
        while (!(b=next())) { n+=255; require(n<=size); }
        return n+b;
    };
    unsigned state=0;
    require(!src.empty());
    if (src[0]>17) {
        unsigned n=next()-17;
        literals(n);
        state=std::min(n,4u);
    }
    for (;;) {
        unsigned c=next(), back;
        size_t count;
        if (c<16 && !state) {
            literals(length(c,15)+3);
            state=4;
            continue;
        }
        if (c>=64) {
            count=(c>>5)+1;
            back=1+((c>>2)&7)+(next()<<3);
        } else if (c>=32) {
            count=length(c&31,31)+2;
            back=1+(pair()>>2);
        } else if (c>=16) {
            count=length(c&7,7)+2;
            back=((c&8)<<11)+(pair()>>2);
            if (!back) {
                require(c==17 && written==size && p==src.size());
                return;
            }
            back+=16384;
        } else {
            back=1+(c>>2)+(next()<<2)+(state==4?2048:0);
            count=state==4?3:2;
        }
        require(back<=written && count<=size-written);
        while (count--) {
            dst[written]=dst[written-back];
            ++written;
        }
        state=src[p-2]&3;
        literals(state);
    }
}
}
