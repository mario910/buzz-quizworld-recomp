#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace buzz_profiles {
using Byte = unsigned char;
inline unsigned word(const Byte *p) {
    return unsigned(p[0])<<24 | unsigned(p[1])<<16 | unsigned(p[2])<<8 | p[3];
}
inline void put(Byte *p, unsigned n) {
    for (int i=3;i>=0;--i,n>>=8) p[i]=Byte(n);
}

// The retail profile contains BOTH the Character_N identifier and a zero-based
// position. Only the latter is used to index the active selection screen.
struct Cast {
    std::array<unsigned,32> ids{7,40,41,42,9,6,38,37,24,43,32,4};
    unsigned size=12;
    // Read the default LOADK list and its constant pool from the same overlay
    // the guest loads. Reject other chunk layouts without guessing indices.
    bool parse(const Byte *data, size_t length) {
        if (length<32 || std::memcmp(data,"\033Lua\121\0\0\4\4\4\4\0",12)) return false;
        unsigned words=word(data+28);
        if (words<51 || words>71 || length<36+4*words) return false;
        const Byte *p=data+32+4*words, *end=data+length;
        unsigned count=word(p);
        p+=4;
        if (count>128) return false;
        unsigned constants[128]{};
        for (unsigned i=0;i<count;++i) {
            if (end-p<5 || *p++!=4) return false;
            auto n=word(p); p+=4;
            if (!n || n>size_t(end-p) || p[n-1]) return false;
            if (n>=12 && n<=14 && !std::memcmp(p,"Character_",10)) {
                for (unsigned j=10;j<n-1;++j) {
                    if (p[j]<'0'||p[j]>'9') return false;
                    constants[i]=constants[i]*10+p[j]-'0';
                }
            }
            p+=n;
        }
        Cast result;
        result.size=words-39;
        for (unsigned i=0;i<result.size;++i) {
            const unsigned ins=word(data+32+4*(36+i)), key=ins>>14;
            if ((ins&16383)!=(1u|((i+2)<<6)) || key>=count || !constants[key]) return false;
            auto last=result.ids.begin()+i;
            if (std::find(result.ids.begin(),last,constants[key])!=last) return false;
            result.ids[i]=constants[key];
        }
        *this=result;
        return true;
    }
};

struct Profiles {
    Cast cast;
    struct Backup { Byte name[64]; unsigned id,slot,temporary; };
    std::array<Backup,32> pending{};
    static bool valid(const Byte *d,size_t n) {
        return n==196608 && !std::memcmp(d+16,"MAGICSAVESUPPORT",16) &&
            !std::memcmp(d+336,"ProfileManager\0",16) && word(d+352)==400 &&
            word(d+356)==34592 && word(d+35008)==0xd0d0baba &&
            !std::memcmp(d+63728,"[SENTINEL-BYTES]",16);
    }
    unsigned load(Byte *d,size_t n) {
        if (!valid(d,n)) return 0;
        pending={};
        unsigned changes=0;
        for (unsigned i=0;i<pending.size();++i) {
            auto *p=d+35060+896*i;
            unsigned id=word(p+172), slot=word(p+176);
            if ((!p[0]&&!p[1]) || slot<12 || slot>=32 || !id || id>999) continue;
            unsigned pos=0;
            while (pos<cast.size && cast.ids[pos]!=id) ++pos;
            if (pos==cast.size) {
                pos=i%12;
                auto &b=pending[i];
                std::memcpy(b.name,p,64);
                b.id=id; b.slot=slot; b.temporary=pos;
                put(p+172,cast.ids[pos]);
            }
            if (slot!=pos) { put(p+176,pos); ++changes; }
        }
        return changes;
    }
    // Never edit the game's live buffer when serializing. A deliberate switch
    // to another character or profile invalidates the remembered selection.
    void preserve(Byte *d,size_t n) {
        if (!valid(d,n)) return;
        for (unsigned i=0;i<pending.size();++i) {
            auto &b=pending[i];
            if (!b.id) continue;
            auto *p=d+35060+896*i;
            if (std::memcmp(p,b.name,64) || word(p+172)!=cast.ids[b.temporary] ||
                word(p+176)!=b.temporary) { b={}; continue; }
            put(p+172,b.id); put(p+176,b.slot);
        }
    }
};
}
