"""Experimental PSP arithmetic. Generate only selected implementations, never public headers."""
import re
from pathlib import Path
from common import save

# Do not change the ABI, data layouts, load formats or the shared inline functions.
FILES = set("""
contact_sphere_cast.cpp contact_solver.cpp contact_response.cpp contact_cast.cpp
track_contact.cpp track_collision.cpp contact_particle_cast.cpp contact_effects.cpp
contact_surface.cpp vehicle.cpp vehicle_tick_routes.cpp vehicle_ai_automatic.cpp
vehicle_ai_rival.cpp vehicle_segments.cpp vehicle_trails.cpp vehicle_shadow.cpp
vehicle_presentation.cpp vehicle_wake.cpp vehicle_stunt.cpp
vehicle_air_tick.cpp vehicle_tick.cpp vehicle_model_pose.cpp vehicle_model_effects.cpp
vehicle_ai.cpp vehicle_skid_strip.cpp vehicle_progression.cpp vehicle_dynamics_tick.cpp
contact_ai_stunts.cpp contact_surface_particles.cpp contact_rail.cpp contact_rail_projection.cpp
contact_tire_particles.cpp contact_engine_particles.cpp effect_particle_lifetime.cpp
""".split())
TOKENS = re.compile(r'''//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|'''
                    r'''std::optional<double>|\bdouble(?=\s+driven_mass\b)|'''
                    r'''(?P<real>\bdouble\b)|(?P<num>\b\d+\.\d+(?:[eE][+-]?\d+)?\b)''', re.S)


def rewrite(match):
    if match.lastgroup == "real":
        return "float"
    if match.lastgroup == "num":
        return match.group()+"f"
    return match.group()


# Use separate identifiers for the specialized arithmetic to keep the shared inline
# functions identical across all translation units. Keep the RNG and sine table index.
MATH_NAMES = ("f32","normalize","cross","orthogonalize","premultiply","rotate",
              "multiply_basis","level_matrix")
MATH = re.compile(r"\bvehicle_(?:" + "|".join(MATH_NAMES) + r")\b(?=\s*\()")

def specialize(body):
    return MATH.sub(lambda m: "psp_"+m.group(), TOKENS.sub(rewrite,body))


def prepare_math():
    original = Path("source/include/sgn/vehicle_math.hpp").read_text(encoding="utf-8")
    helpers = [part for part in re.findall(r"^inline [^\n]+\n\{.*?^\}", original, re.M | re.S)
               if MATH.search(part.splitlines()[0])]
    if len(helpers) != len(MATH_NAMES):
        raise ValueError("Check the Vita vector helpers before using the PSP float variant")
    save(Path("out/fp32-src/psp_math.hpp"),
         '#pragma once\n#include "sgn/vehicle_math.hpp"\nnamespace sgn::retail {\n'
         + specialize("\n".join(helpers)) + "\n}\n")
    rotation = re.search(r"^inline VehicleMatrix vehicle_rotation\(.*?^\}", original, re.M | re.S).group()
    if "0x41b60b61" not in original:
        raise ValueError("Check PSP sine index scaling before using angle_index.hpp")
    rotate = next(h for h in helpers if "vehicle_rotate(" in h)
    angles = (rotation + "\n" + specialize(rotate)).replace("vehicle_rotation(", "psp_rotation(")
    angles = angles.replace("vehicle_angle_index(", "psp_angle_index(").replace("psp_vehicle_rotate(", "psp_angle_rotate(")
    save(Path("out/fp32-src/psp_angles.hpp"),
         '#pragma once\n#include "../../race/angle_index.hpp"\nnamespace sgn::retail {\n' + angles + "\n}\n")


AUDIO = {"vehicle_audio.cpp", "retail_audio_driver.cpp"}

def generate(src, audio=False,kernels=()):
    patches=[]
    if "ai" in kernels:
        from . import ai_fast
        if src.name in ai_fast.FILES: patches.append(ai_fast)
    if "contact" in kernels:
        from . import contact_fast
        if src.name in contact_fast.FILES: patches.append(contact_fast)
    if "tick" in kernels:
        from . import tick_fast
        if src.name in tick_fast.FILES: patches.append(tick_fast)
    convert=src.name in FILES or (audio and src.name in AUDIO)
    if not convert and not patches:
        return src
    body = src.read_text(encoding="utf-8")
    if convert and any(w in body for w in ("bit_cast<double>", "long double", "sizeof(double)")):
        raise ValueError(f"{src} needs a manual precision audit")
    target = Path("out/fp32-src") / src.name
    if convert: body = specialize(body)
    if src.name in AUDIO:
        # Keep the recovered signed 64-bit truncation on large pan values.
        # Ordinary pitch and gain conversions fit a native PSP trunc.w.s.
        body = body.replace("using audio_detail::integer;", "using audio_detail::psp_integer;")
        body = re.sub(r"\binteger\(", "psp_integer(", body)
        body = '#include "../../play/audio_math.hpp"\n'+body
    for patch in patches:
        body=patch.transform(src.name,body)
    if "angles" in kernels and convert:
        if src.name == "vehicle_segments.cpp":
            # Keep 417F10 and its six individual springs in the physics tick.
            # Only specialize the rotation used to propagate their directions.
            loop = "    for (auto &segment : segments.items)"
            call = "camera_rotate_degrees({angles.x, angles.y, angles.z, angles.w}, direction, audit_rotation)"
            if body.count(loop) != 1 or body.count(call) != 1:
                raise ValueError("Check PSP antenna segment rotation")
            body = '#include "../../race/segment_rotation.hpp"\n' + body.replace(
                loop, "    SegmentRotation rotate_segment;\n" + loop).replace(
                call, "rotate_segment(angles, direction, audit_rotation)")
        replacements={"vehicle_rotation":"psp_rotation", "psp_vehicle_rotate":"psp_angle_rotate"}
        body,n=re.subn(r"\b(vehicle_rotation|psp_vehicle_rotate)(?=\()",lambda m: replacements[m[0]],body)
        if n: body='#include "psp_angles.hpp"\n'+body
    save(target,('#include "psp_math.hpp"\n' if convert else '')+body)
    return target
