#pragma once
#include "sgn/contact_cast.hpp"
#include <bit>
#include <cstddef>

#if defined(__PSP__) && !defined(SGP_CONTACT_SCALAR)
namespace sgn::retail::contact::fast {

// Only scratch matrices M000, M100 and M200. These structures are naturally
// word-aligned, not guaranteed quad-aligned. Never load a packed W as a float.
struct Terms {
    struct XYZ { float x,y,z; } position, rotation_delta;
};

inline void transform_probes(const ContactBody &body, const ContactProbe *probe,
                             unsigned count, Terms *dst) {
    static_assert(sizeof(ContactProbe)==76 && offsetof(ContactProbe,local)==0);
    static_assert(offsetof(ContactBody,position)==0 && offsetof(ContactBody,orientation)==48 &&
                  offsetof(ContactBody,incremental)==112 && sizeof(Terms)==24);
    if (count<4 || count>6) throw FormatError("invalid PSP contact probe count");
    // Both rotations accumulate (z + y) + x, exactly as in the two scalar
    // track_contact helpers. Rounding the position before subtracting the
    // translation is observable. A wall hit can change body.velocity, so
    // the final translation of each velocity stays in the original loop.
    asm volatile(
        ".set push\n.set noreorder\n"
        "lv.s S000,48(%[b])\n lv.s S001,52(%[b])\n lv.s S002,56(%[b])\n"
        "lv.s S010,64(%[b])\n lv.s S011,68(%[b])\n lv.s S012,72(%[b])\n"
        "lv.s S020,80(%[b])\n lv.s S021,84(%[b])\n lv.s S022,88(%[b])\n"
        "lv.s S030,0(%[b])\n lv.s S031,4(%[b])\n lv.s S032,8(%[b])\n"
        "lv.s S100,112(%[b])\n lv.s S101,116(%[b])\n lv.s S102,120(%[b])\n"
        "lv.s S110,128(%[b])\n lv.s S111,132(%[b])\n lv.s S112,136(%[b])\n"
        "lv.s S120,144(%[b])\n lv.s S121,148(%[b])\n lv.s S122,152(%[b])\n"
        "1:\n"
        "lv.s S132,8(%[p])\n lv.s S131,4(%[p])\n lv.s S130,0(%[p])\n"
        "vscl.t C200,C020,S132\n"
        "vscl.t C210,C010,S131\n"
        "vscl.t C220,C000,S130\n"
        "vadd.t C230,C200,C210\n"
        "addiu %[p],%[p],76\n"
        "vadd.t C230,C230,C220\n"
        "addiu %[n],%[n],-1\n"
        "vadd.t C230,C230,C030\n"
        "vsub.t C130,C230,C030\n"
        "sv.s S230,0(%[d])\n sv.s S231,4(%[d])\n sv.s S232,8(%[d])\n"
        "vscl.t C200,C120,S132\n"
        "vscl.t C210,C110,S131\n"
        "vscl.t C220,C100,S130\n"
        "vadd.t C230,C200,C210\n"
        "vadd.t C230,C230,C220\n"
        "vsub.t C200,C230,C130\n"
        "sv.s S200,12(%[d])\n sv.s S201,16(%[d])\n sv.s S202,20(%[d])\n"
        "bnez %[n],1b\n"
        "addiu %[d],%[d],24\n"
        ".set pop\n"
        : [p] "+&r"(probe), [d] "+&r"(dst), [n] "+&r"(count)
        : [b] "r"(&body) : "memory");
}

struct Reject {
    unsigned vertices, edges;
};
inline Reject quad(const PreparedContactFaces::Edge *edges, const ContactCastState &s) {
    using Edge=PreparedContactFaces::Edge;
    static_assert(sizeof(Edge)==40 && offsetof(Edge,start)==0 && offsetof(Edge,axis)==12);
    const float reach=s.step_length+s.radius;
    // Keep the entire rounding interval of sqrt(distance2) == reach. The
    // original scalar edge test resolves the boundary and any possible hit.
    const float upper=std::bit_cast<float>(std::bit_cast<unsigned>(reach)+1u);
    const unsigned limit=std::bit_cast<unsigned>(reach*reach);
    const unsigned expanded=std::bit_cast<unsigned>(upper*upper);
    unsigned vertices, lines;
    // One lane per corner. Evaluate first the squared distance to each
    // corner, then to its infinite edge line. Preserve (z + y) + x.
    asm volatile(
        "lv.s S130,0(%[s])\n lv.s S131,4(%[s])\n lv.s S132,8(%[s])\n"
        "lv.s S000,0(%[e])\n lv.s S001,40(%[e])\n lv.s S002,80(%[e])\n lv.s S003,120(%[e])\n"
        "lv.s S010,4(%[e])\n lv.s S011,44(%[e])\n lv.s S012,84(%[e])\n lv.s S013,124(%[e])\n"
        "lv.s S020,8(%[e])\n lv.s S021,48(%[e])\n lv.s S022,88(%[e])\n lv.s S023,128(%[e])\n"
        "vsub.q C000,C130[x,x,x,x],C000\n"
        "vsub.q C010,C130[y,y,y,y],C010\n"
        "vsub.q C020,C130[z,z,z,z],C020\n"
        "mtv %[l],S230\n mtv %[u],S231\n"
        "vmul.q C200,C020,C020\n vmul.q C210,C010,C010\n vmul.q C220,C000,C000\n"
        "vadd.q C200,C200,C210\n vadd.q C200,C200,C220\n"
        "lv.s S120,20(%[e])\n lv.s S121,60(%[e])\n lv.s S122,100(%[e])\n lv.s S123,140(%[e])\n"
        "vcmp.q LT,C230[x,x,x,x],C200\n"
        "lv.s S110,16(%[e])\n lv.s S111,56(%[e])\n lv.s S112,96(%[e])\n lv.s S113,136(%[e])\n"
        "lv.s S100,12(%[e])\n lv.s S101,52(%[e])\n lv.s S102,92(%[e])\n lv.s S103,132(%[e])\n"
        "mfvc %[v],$131\n"
        "vmul.q C200,C020,C120\n vmul.q C210,C010,C110\n vmul.q C220,C000,C100\n"
        "vadd.q C200,C200,C210\n vadd.q C200,C200,C220\n"
        "vmul.q C120,C200,C120\n vmul.q C110,C200,C110\n vmul.q C100,C200,C100\n"
        "vsub.q C020,C020,C120\n vsub.q C010,C010,C110\n vsub.q C000,C000,C100\n"
        "vmul.q C200,C020,C020\n vmul.q C210,C010,C010\n vmul.q C220,C000,C000\n"
        "vadd.q C200,C200,C210\n vadd.q C200,C200,C220\n"
        "vcmp.q LT,C230[y,y,y,y],C200\n"
        "mfvc %[a],$131\n"
        : [v] "=&r"(vertices), [a] "=r"(lines)
        : [s] "r"(&s.start), [e] "r"(edges), [l] "r"(limit), [u] "r"(expanded)
        : "memory");
    return {vertices & 15u,lines & 15u};
}
} // namespace sgn::retail::contact::fast
#endif
