#pragma once
#include "sgn/assets.hpp"
#include <pspgu.h>
#include <pspkernel.h>
#include <algorithm>
#include <array>
#include <vector>

// The same WAD typeface and button masks are used both in front end pages
// and in the in-race overlays. All positions are in PSP viewport pixels.
namespace sgpplay::gui {
constexpr unsigned white=0xffffffff, gold=0xff34e9ff;
struct Image {
    unsigned w{},h{},offset{};
    std::vector<unsigned short> data;
    unsigned short *pixels() { return data.data()+offset; }
    void allocate(unsigned width,unsigned height) {
        w=width; h=height;
        data.resize(w*h+8);
        offset=((16-(uintptr_t(data.data())&15))&15)/2;
    }
    void publish() {sceKernelDcacheWritebackRange(pixels(),w*h*2);}
    void load(const sgn::AssetStore &assets,const std::string &key,const std::string &mask={}) {
        const auto texture=assets.texture(key);
        auto alpha=mask.empty()?sgn::Image{}:assets.texture(mask);
        allocate(texture.width,texture.height);
        if (!mask.empty() && (alpha.width!=w || alpha.height!=h)) throw sgn::FormatError("frontend mask size");
        for (unsigned i=0;i<w*h;++i) {
            const auto *c=texture.rgba.data()+4*i;
            const auto a=mask.empty()?c[3]:255-alpha.rgba[i*4];
            pixels()[i]=(c[0]>>4)|((c[1]>>4)<<4)|((c[2]>>4)<<8)|((a>>4)<<12);
        }
        publish();
    }
};
struct Point {float u,v;unsigned tint;float x,y,z;};
struct Font {
    Image atlas;
    struct Glyph {unsigned x{},y{},width{};};
    std::array<Glyph,256> glyphs{};
    void load(const sgn::AssetStore &assets) {
        // Same 160 glyph order and threshold as retail_frontend_font_metrics.
        auto raw=assets.texture("fonts\\i32_b05");
        auto map=assets.resource("graphics24\\fonts\\index.txt");
        if(raw.width!=32 || raw.height<32*160 || map.size()<160)
            throw sgn::FormatError("invalid frontend font");
        atlas.allocate(512,512);
        for(unsigned i=0;i<160;++i) {
            unsigned l=32,r=0,x0=i%16*32,y0=i/16*32;
            for(unsigned y=0;y<32;++y)for(unsigned x=0;x<32;++x) {
                const auto *color=&raw.rgba[4*((i*32+y)*32+x)];
                auto a=unsigned(color[0]);
                if (!color[3] || (color[0]>240 && color[1]<16 && color[2]>240)) a=0;
                atlas.pixels()[(y0+y)*512+x0+x]=0xfff|((a>>4)<<12);
                if (a>=96) { l=std::min(l,x); r=std::max(r,x); }
            }
            if (l<=r) glyphs[map[i]]={x0+l,y0,r-l+1};
        }
        atlas.publish();
    }
};
struct Canvas {
    Image *bound{};
    bool oblique{};
    void image(Image &img,float x,float y,float w,float h,unsigned color=white,
               float u=0,float v=0,float du=-1,float dv=-1,float slant=0) {
        if(w<=0 || h<=0)return;
        if(bound!=&img) {
            sceGuEnable(GU_TEXTURE_2D);
            sceGuTexMode(GU_PSM_4444,0,0,0);
            sceGuTexImage(0,img.w,img.h,img.w,img.pixels());
            bound=&img;
        }
        if(slant) {
            auto p=static_cast<Point*>(sceGuGetMemory(4*sizeof(Point)));
            p[0]={u,   v,   color,x+slant,  y,  0};
            p[1]={u,   v+dv,color,x-slant,  y+h,0};
            p[2]={u+du,v,   color,x+w+slant,y,  0};
            p[3]={u+du,v+dv,color,x+w-slant,y+h,0};
            sceGuDrawArray(GU_TRIANGLE_STRIP,GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D,4,nullptr,p);
            return;
        }
        auto p=static_cast<Point*>(sceGuGetMemory(2*sizeof(Point)));
        p[0]={u,v,color,x,y,0};
        p[1]={u+(du<0?img.w:du),v+(dv<0?img.h:dv),color,x+w,y+h,0};
        sceGuDrawArray(GU_SPRITES,GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D,2,nullptr,p);
    }
    void rect(float x,float y,float w,float h,unsigned color) {
        if (bound) {sceGuDisable(GU_TEXTURE_2D);bound=nullptr;}
        struct Solid {unsigned c;float x,y,z;};
        auto p=static_cast<Solid*>(sceGuGetMemory(2*sizeof(Solid)));
        p[0]={color,x,y,0}; p[1]={color,x+w,y+h,0};
        sceGuDrawArray(GU_SPRITES,GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D,2,nullptr,p);
    }
    Font font;
    Image blue,red;
    void skins(const sgn::AssetStore &assets) {
        font.load(assets);
        blue.load(assets,"frontend\\dialog\\boxes1");
        red.load(assets,"frontend\\dialog\\boxes2");
        // The second row of the game's pill strips is the inverse mask.
        for (auto *skin:{&blue,&red}) {
            for(unsigned i=0;i<32*256;++i) {
                const auto mask=skin->pixels()[i+32*256]&15;
                skin->pixels()[i]=(skin->pixels()[i]&4095)|((15-mask)<<12);
            }
            skin->publish();
        }
    }
    float advance(unsigned char c) const {
        return c==' '?10.f:float(font.glyphs[c].width)+2.f;
    }
    void text(float center,float y,const char *s,float height,unsigned tint=white,float limit=450) {
        float total=0;
        for(auto p=s;*p;++p) total+=advance(*p);
        if(!total)return;
        const float k=std::min(height/32.f,limit/total);
        for(int pass=1;pass>=0;--pass) {
            float px=center-total*k*.5f+pass;
            for(auto p=s;*p;++p) {
                auto g=font.glyphs[static_cast<unsigned char>(*p)];
                if(*p!=' ' && g.width)
                    image(font.atlas,px-.5f,y-height*.5f+pass*1.5f,g.width*k+1,height,
                        pass?0xde000000:tint,g.x-.5f/k,g.y,g.width+1/k,32,oblique?height*.18f:0);
                px+=advance(*p)*k;
            }
        }
    }
    void button(int cx,int cy,int w,int h,const char *name,bool selected) {
        Image &skin=selected?red:blue;
        image(skin,cx-w/2,cy-h/2,w,h,white,0,0,256,32);
        text(cx,cy,name,h*.77f,selected?gold:white,w-24);
    }
};
} // namespace sgpplay::gui
