#pragma once
#include "catalog.hpp"
#include "gui.hpp"
#include "progress.hpp"
#include <cmath>

namespace sgpplay {
// 43D810. The Vita UI approaches its target every frontend tick.
inline float approach_menu(float from,float to,float minimum=.001f) {
    const float step=std::abs(to-from)*.1f+minimum;
    return from<to?std::min(from+step,to):std::max(from-step,to);
}

struct Workshop {
    struct Row {
        unsigned kind,group,low,high,tile;
        float fitted;
    };
    gui::Image atlas;
    std::array<Row,std::size(catalogue_groups)> rows{};
    unsigned count{};
    float x{},y{};
    // 487DB8 lists Suspension, BMS, Battery, Engine, Chassis, Brakes,
    // Horns, Gears, Boost, Tyres, Drive. Horns are fixed on every car.
    // These are the corresponding CarSetup columns, not frontend IDs.
    static constexpr unsigned kinds[]{4,9,1,0,5,3,10,8,2,6};
    static_assert(std::size(kinds)==std::size(catalogue_groups));

    static const CataloguePart &part(const Row &r,unsigned level) {
        return catalogue_parts[catalogue_groups[r.group].start+level-1];
    }
    void thumbnail(const sgn::AssetStore &assets,const CataloguePart &p,unsigned index) {
        // Descriptor 4418FA uses the centre of each 256 px catalogue box.
        // Reduce it once on entry, preserving coverage on the transparent edges.
        const auto src=assets.texture(p.thumbnail);
        if(src.width!=256 || src.height!=256)throw sgn::FormatError("garage thumbnail");
        auto *dst=atlas.pixels()+(index/8)*64*512+(index%8)*64;
        for(unsigned v=0;v<64;++v)for(unsigned u=0;u<64;++u) {
            unsigned red=0,green=0,blue=0,n=0;
            for(unsigned dy=0;dy<3;++dy) {
                auto *c=src.rgba.data()+4*((32+v*3+dy)*256+32+u*3);
                for(unsigned dx=0;dx<3;++dx,c+=4)if(c[3]) {
                    red+=c[0];green+=c[1];blue+=c[2];++n;
                }
            }
            dst[v*512+u]=n?((red/n)>>4)|((green/n>>4)<<4)|((blue/n>>4)<<8)|(((n*15+4)/9)<<12):0;
        }
    }
    bool open(const sgn::AssetStore &assets) {
        count=0;x=y=0;
        unsigned tiles=0;
        for(unsigned i=0;i<rows.size();++i) {
            const unsigned k=kinds[i],lo=part_min(k),hi=part_max(k);
            if(!lo || lo>=hi)continue;
            if(hi>catalogue_groups[i].count)throw sgn::FormatError("garage component range");
            rows[count++]={k,i,lo,hi,tiles,float(series().parts[k])};
            tiles+=hi-lo+1;
        }
        if(!count)return false;
        atlas.allocate(512,tiles<=32?256:512);
        for(unsigned i=0;i<count;++i) {
            const auto &r=rows[i];
            for(unsigned level=r.low;level<=r.high;++level)
                thumbnail(assets,part(r,level),r.tile+level-r.low);
        }
        atlas.publish();
        return true;
    }
    void tick(unsigned cursor,unsigned level) {
        y=approach_menu(y,float(cursor));
        x=approach_menu(x,float(int(level)-int(series().parts[rows[cursor].kind])));
        for(unsigned i=0;i<count;++i)
            rows[i].fitted=approach_menu(rows[i].fitted,float(series().parts[rows[i].kind]));
    }
};
} // namespace sgpplay
