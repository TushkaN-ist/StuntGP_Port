#pragma once
#include "scene.hpp"
#include <algorithm>
#include <stdexcept>

namespace sgpgu {
// The GE rejects whole triangles whose projected vertices overflow its
// viewport range. Trim only cells near the eye, keeping the static GE lists
// for the rest. Intersections remain in 3D so UV interpolation is perspective
// correct. The four side planes sit well outside the displayed viewport.
struct Plane {
    float x,y,z,d;
    inline float distance(const Vertex &v) const {
        return v.x*x+v.y*y+v.z*z+d;
    }
};
struct Clipper {
    Plane p[5];
    alignas(64) Vertex buffer[36*1024];
    unsigned used{};
    static inline Vertex mix(const Vertex &a,const Vertex &b,float t) {
        auto f=[t](float x,float y){return x+(y-x)*t;};
        unsigned c=a.color;
        if(c!=b.color) {
            c=0;
            for(unsigned s=0;s<32;s+=8)
                c|=unsigned(f(float((a.color>>s)&255),float((b.color>>s)&255))+.5f)<<s;
        }
        return {f(a.u,b.u),f(a.v,b.v),c,f(a.x,b.x),f(a.y,b.y),f(a.z,b.z)};
    }
    static int clip_plane(const Plane &plane,const Vertex *src,int n,Vertex *out) {
        unsigned count=0;
        const Vertex *a=&src[n-1];
        float start=plane.distance(*a);
        for(int i=0;i<n;++i) {
            const Vertex *b=src+i;
            const float end=plane.distance(*b);
            if((start<0)!=(end<0))
                out[count++]=mix(*a,*b,start/(start-end));
            if(end>=0)out[count++]=*b;
            a=b;start=end;
        }
        return count;
    }
    void append(const Vertex *v,unsigned flags) {
        if(used+18>std::size(buffer))throw std::runtime_error("GU clip buffer exhausted");
        if(flags==0) {
            buffer[used++]=v[0];buffer[used++]=v[1];buffer[used++]=v[2];
            return;
        }
        Vertex a[10],b[10];
        Vertex *out=a;
        int n=3;
        for(int i=0;i<5;++i)if(flags & (1u<<i)) {
            n=clip_plane(p[i],v,n,out);
            if(n<3)return;
            v=out;
            out=out==a?b:a;
        }
        for(int i=1;i+1<n;++i) {
            buffer[used++]=v[0];buffer[used++]=v[i];buffer[used++]=v[i+1];
        }
    }
    const Vertex *trim(const Vertex *src,unsigned &n) {
        const unsigned first=used;
        for(unsigned i=0;i<n;i+=3) {
            const Vertex *tri=src+i;
            unsigned flags=0;
            for(unsigned j=0;j<5;++j) {
                const auto &q=p[j];
                const unsigned outside=unsigned(q.distance(tri[0])<0)+unsigned(q.distance(tri[1])<0)+unsigned(q.distance(tri[2])<0);
                if(outside==3) {flags=32;break;}
                if(outside)flags|=1u<<j;
            }
            if(flags!=32)append(tri,flags);
        }
        n=used-first;
        return buffer+first;
    }
};
}
