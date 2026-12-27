#pragma once
#include "clip.hpp"
#include <cstdint>
#include <vector>

namespace sgpgu {
// A static batch can reference a position many times, e.g. on UV seams and
// across the two triangles of a quad. Only their plane tests are shared.
class TrackClipCache {
    std::vector<std::uint16_t> indices;
    std::vector<std::uint8_t> masks;
public:
    // ID zero always selects the ordinary path, including for moving cars.
    unsigned add(const Vertex *src,unsigned n);

    const Vertex *trim(unsigned id,Clipper &clipper,const Vertex *src,unsigned &n) {
        if(!id)return clipper.trim(src,n);
        const auto *index=indices.data()+id;
        const auto *representatives=index+n;
        const unsigned unique=index[-1];
        auto *flags=masks.data();
        const auto *p=clipper.p;
        unsigned affected=0;
        for(unsigned i=0;i<unique;++i) {
            const auto &v=src[representatives[i]];
            unsigned bits=0;
            for(unsigned j=0;j<5;++j)
                bits|=unsigned(p[j].distance(v)<0)<<j;
            flags[i]=bits;
            affected|=bits;
        }
        // Every original corner passed all five original comparisons. This
        // immutable array was flushed at scene setup, just like far batches.
        if(!affected)return src;
        const unsigned first=clipper.used;
        for(unsigned i=0;i<n;i+=3) {
            const unsigned a=flags[index[i]],b=flags[index[i+1]],c=flags[index[i+2]];
            if(!(a&b&c))clipper.append(src+i,a|b|c);
        }
        n=clipper.used-first;
        return clipper.buffer+first;
    }
};
} // namespace sgpgu
