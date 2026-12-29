"""Specialize the two PSP FP32 contact loops without changing Vita headers."""

FILES = ("contact_solver.cpp", "contact_sphere_cast.cpp")


def _replace(body, old, new):
    if body.count(old) != 1:
        raise ValueError(f"Check PSP contact specialization: {old[:60]}")
    return body.replace(old, new)


def transform(name, body):
    if name not in FILES:
        return body
    active = "#if defined(__PSP__) && !defined(SGP_CONTACT_SCALAR)"
    body = '#include "../../race/contact_fast.hpp"\n' + body
    if name == "contact_solver.cpp":
        # Snapshot the validated count for both loops, including the ASM
        # bottom-tested loop. A zero count must not enter that loop.
        check = "    if (c.rig.count < 4 || c.rig.count > 6)"
        body = _replace(body, check, """    const unsigned probe_count = c.rig.count;
    if (probe_count < 4 || probe_count > 6)""")
        body = _replace(body, "for (unsigned i = 0; i < c.rig.count; ++i)",
                         "for (unsigned i = 0; i < probe_count; ++i)")
        anchor = "    Vec3 sum{};"
        body = _replace(body, anchor, anchor + "\n" + active + """
    fast::Terms terms[6];
    fast::transform_probes(c.body,c.rig.probes.data(),probe_count,terms);
#endif""")
        scalar = """        update_probe_position(c.body, probe);
        update_probe_velocity(c.body, probe);"""
        return _replace(body, scalar, active + """
        probe.previous = probe.current;
        const auto &pos = terms[i].position;
        const auto &dv = terms[i].rotation_delta;
        probe.current.x = pos.x;
        probe.current.y = pos.y;
        probe.current.z = pos.z;
        probe.velocity.x = dv.x + c.body.velocity.x;
        probe.velocity.y = dv.y + c.body.velocity.y;
        probe.velocity.z = dv.z + c.body.velocity.z;
#else
""" + scalar + "\n#endif")

    signature = "                      Corner corner, TestEdge test_edge, Inside inside)"
    body = _replace(body, signature, active + "\n" + signature[:-1] + """,
                      const PreparedContactFaces::Edge *quad = nullptr)
#else
""" + signature + "\n#endif")
    call = "                }); });"
    body = _replace(body, call, active + """
                }); }, edges);
#else
""" + call + "\n#endif")
    # Keep both visit orders and every side effect of vertex/edge acceptance.
    # Degenerate faces, other polygon sizes and unprepared meshes use zero masks.
    top = "            for (unsigned j = 0; j < p.vertex_count; ++j)\n"
    body = _replace(body, top + "                if (vertex(corner(j)))", active + """
            auto skip = quad && p.vertex_count == 4 ? fast::quad(quad,s) : fast::Reject{};
            if (skip.vertices != 15u)
            for (unsigned j = 0; j < p.vertex_count; ++j, skip.vertices >>= 1)
                if (!(skip.vertices & 1u) && vertex(corner(j)))
#else
""" + top + "                if (vertex(corner(j)))\n#endif")
    return _replace(body, top + "                if (test_edge(j))", active + """
            if (skip.edges != 15u)
            for (unsigned j = 0; j < p.vertex_count; ++j, skip.edges >>= 1)
                if (!(skip.edges & 1u) && test_edge(j))
#else
""" + top + "                if (test_edge(j))\n#endif")
