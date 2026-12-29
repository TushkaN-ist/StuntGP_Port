"""PSP play kernel. Keep the original file order, FP rules and replay clock."""
import re

FILES = ("race_session_vehicle_world.cpp", "race_session_vehicle_tick.cpp",
         "impact_particle_lifetime.cpp", "retail_spline.cpp", "vehicle_reset_tick.cpp",
         "contact_solver.cpp", "retail_camera_transform.cpp", "retail_hud_layout_preparation.cpp")


def replace(body, old, new):
    if body.count(old) != 1:
        raise ValueError(f"Check PSP race source boundary: {old[:64]}")
    return body.replace(old, new)


def world(body):
    # The borrowed strings live in this session. Keep the view on this
    # traversal's stack so no pointers can survive a menu/track change.
    body = replace(body, "namespace sgn::retail\n{", """namespace sgn::retail
{
VehicleTickObservation psp_tick_vehicle(RaceSessionState &, const RaceSessionVehicleResources &,
                                        VehicleTickAudit *, const VehicleStuntRewards &);
""")
    body = replace(body, "    VehicleWorldTickAudit *audit;", """    VehicleWorldTickAudit *audit;
    const VehicleStuntRewards points;""")
    body = replace(body, "resources(r), audit(a)", "resources(r), audit(a), points(rewards(state))")
    # Same gate as update_replay_vehicle. Don't construct any replay
    # contexts for live cars. A playing TT ghost still runs playback.
    body = replace(body, "        stage(0x41af50, current);", """        stage(0x41af50, current);
        const auto &recording = s.vehicles.race[current].recording;
        if (!recording || s.replays.status(*recording) != 1)
            return;""")
    body = replace(body, "        const auto points = rewards(s);\n", "")
    return replace(body, "tick_session_vehicle(s, invocation, vehicle_audit());",
                   "psp_tick_vehicle(s, invocation, vehicle_audit(), points);")


def tick(body):
    body = replace(body, """VehicleTickObservation tick_session_vehicle(RaceSessionState &s, const RaceSessionVehicleResources &resources,
                                            VehicleTickAudit *audit)""", """VehicleTickObservation psp_tick_vehicle(RaceSessionState &s, const RaceSessionVehicleResources &resources,
                                         VehicleTickAudit *audit, const VehicleStuntRewards &rewards)""")
    lo = body.index("    VehicleStuntRewards rewards;")
    hi = body.index("    VehicleAirTickContext air", lo)
    if body[lo:hi].count("rewards.") != 6:
        raise ValueError("Check PSP stunt score/message binding")
    body = body[:lo] + body[hi:]
    # These messages are a subset of the already validated 92 strings.
    def message(match):
        i = (int(match[1], 16) - 0x6127a0) // 4
        if not 1 <= i <= 92:
            raise ValueError("Check PSP session message table")
        return f"rewards.messages[{i}]"
    body = re.sub(r"text\(s, (0x[0-9a-f]+)\)", message, body)
    return replace(body, "text(s, messages[j])", "rewards.messages.at((messages[j]-0x6127a0)/4)")


def impacts(body):
    # Unlike a car probe the particle cast never reads travel_limit.
    # Publish the same final scratch value, retaining double sqrt once.
    body = replace(body, "    for (unsigned j = 0; j < bank.particles.size(); ++j)", """    Vec3 last_motion{};
    bool cast_motion = false;
    for (unsigned j = 0; j < bank.particles.size(); ++j)""")
    lo = body.index("            q.travel_limit =")
    hi = body.index("            if (audit)", lo)
    limit = body[lo:hi].strip().replace("q.travel_limit", "b.query.travel_limit").replace("p.velocity", "last_motion")
    if limit.count("last_motion") != 6:
        raise ValueError("Check PSP particle motion length")
    body = body[:lo] + """            last_motion = work.query_motion;
            cast_motion = true;
""" + body[hi:]
    body = replace(body, "        b.draw_list.slots[b.draw_list.count++] = j;\n    }",
                   "        b.draw_list.slots[b.draw_list.count++] = j;\n    }\n    if (cast_motion)\n        " + limit)
    # Binary32 sum/product immediately rounded back to binary32. Leave
    # compound RNG operations in double to preserve exact trail positions.
    for axis in "xyz":
        for op in (f"double(p.velocity.{axis}) + p.position.{axis}", f"double(p.decay) * p.velocity.{axis}"):
            body = replace(body, "vehicle_f32(" + op + ")", op.replace("double(", "").replace(")", ""))
    # Specialize the unit-alpha impact emission path. Consume each sample
    # exactly once, in XYZ order. The original RNG scale has 2 nonzero bits.
    anchor = "void update_impact_particles(ImpactParticleLifetimeBindings b)"
    body = replace(body, anchor, """static float psp_spark_velocity(VehicleRandom &random, float v, int amplitude)
{
    static_assert(3.051851e-05f == 0x1p-15f + 0x1p-30f);
    random.state = random.state * 0x343fdu + 0x269ec3u;
    int sample = int((random.state >> 16) & 0x7fffu) - 0x3fff;
    if (amplitude == 2) sample = std::abs(sample);
    const float scaled = float(sample*amplitude);
    const float a = scaled * 0x1p-15f;
    const float sum = v + a;
    // FastTwoSum: subtract the larger term first. If the rounded sum
    // lost nothing, just the final addition requires rounding.
    if (std::abs(v) >= std::abs(a) ? sum-v == a : sum-a == v)
        return sum + scaled * 0x1p-30f;
    return float(double(scaled)*double(3.051851e-05f) + v);
}
""" + anchor)
    return replace(body, "        if (p.initial_lifetime != 0)", """        if (p.initial_lifetime != 0 && p.alpha == 1)
        {
            p.velocity.x = psp_spark_velocity(b.random, p.velocity.x, 3);
            p.velocity.y = psp_spark_velocity(b.random, p.velocity.y, 2);
            p.velocity.z = psp_spark_velocity(b.random, p.velocity.z, 3);
        }
        else if (p.initial_lifetime != 0)""")


def projection(body):
    # Steering, automatic braking and guidance can sample the same point
    # with the same cursor. Cache a converged single-segment projection by
    # VALUE. No PMD pointer or direction assumption across segment changes.
    body = replace(body, "        const double projection =", """        struct Projected {
            Vec3 position, origin, tangent;
            std::int32_t segment;
            unsigned count;
            float length, percent;
        };
        static Projected recent[8]{}; // PSP simulation has one owner
        auto &cached = recent[spline.descriptor.id & 7u];
        static_assert(sizeof(Vec3) == 12);
        const auto origin = xyz(first.value), tangent = xyz(delta);
        if (examined == 1 && cached.count == count && cached.segment == segment &&
            cached.length == length && std::memcmp(&cached.position, &position, sizeof(Vec3)) == 0 &&
            std::memcmp(&cached.origin, &origin, sizeof(Vec3)) == 0 &&
            std::memcmp(&cached.tangent, &tangent, sizeof(Vec3)) == 0)
            return {segment, cached.percent, 1, adjacent};
        const double projection =""")
    anchor = '        require(std::isfinite(percent), "spline projection overflow");'
    return replace(body, anchor, anchor + """
        if (examined == 1)
            cached = {position, origin, tangent, segment, count, length, percent};""")


def bounds(body):
    # Across is normalized or exactly zero. The L1 distance therefore
    # bounds either lateral projection. Allow 1% plus a world unit for
    # FP rounding. Resolve any possible crossing by the original FP64 code.
    lo = body.index("        const auto across = vehicle_normalize(")
    hi = body.index("\n    }\n    bool placed", lo)
    original = body[lo:hi]
    index = "        const auto index = ((race.spline_index * 255u) / count) & 255u;\n"
    original = replace(original, index, "")
    return body[:lo] + index + """        const auto &position = s.position;
        const auto &origin = race.respawn_position;
        const float reach = (std::abs(position.x-origin.x) + std::abs(position.y-origin.y) +
                             std::abs(position.z-origin.z)) * 1.01f + 1.f;
        const auto within = [reach](float width) {
            return width >= .99f || reach < width * 10000.f;
        };
        if (s.contact_class != 0 ||
            (s.special_mode != 1 && (!within(bounds.right[index]) || !within(bounds.left[index]))))
        {
""" + "\n".join("    " + line for line in original.splitlines()) + "\n        }" + body[hi:]


def pairs(body):
    # find_contact_partner reads only three fields of the 96-byte records.
    # Keep its order and cooldown stores, including the early return in TT.
    lo = body.index("    if (vehicle.race.collision_hold == 0)\n")
    hi = body.index("    effects::update_pair_counters", lo)
    if "effects::find_contact_partner(" not in body[lo:hi]:
        raise ValueError("Check PSP vehicle collision scan")
    return body[:lo] + """    if (vehicle.race.collision_hold == 0 && world.parameters.race_mode != 4)
    {
        work.selected_partner.reset();
        const auto &a = s.previous_position;
        for (unsigned i = 0; i < 6; ++i)
        {
            auto &other = world.vehicles[i];
            if (i == index || other.race.active != 1) continue;
            const auto &b = other.state.previous_position;
            const float x = a.x-b.x, y = a.y-b.y, z = a.z-b.z;
            if (!((z*z + y*y) + x*x < 90000.f)) continue;
            auto &hold = other.race.collision_hold;
            if (!hold)
            {
                work.selected_partner = i;
                collide_pair(world, index, i);
                break;
            }
            if (hold < 10) hold += 60;
        }
    }
""" + body[hi:]


def camera(body):
    # Only the world (identity model) view is used on the GU. The first
    # three columns multiply by 0/1 only. Keep the four-term order, signed
    # zero and double accumulation for the translated column.
    return replace(body, "    return camera_model_view(camera, CameraModelTransform{});", """    const auto &r = camera.world_to_camera_rotation;
    CameraMatrix m{};
    for (unsigned col = 0; col < 3; ++col)
    {
        const float x = col == 0, y = col == 1, z = col == 2;
        const auto i = col * 4;
        m[i]   = ((0.f*r[12] + r[8]*z) + r[4]*y) + r[0]*x;
        m[i+1] = ((0.f*r[13] + r[5]*y) + z*r[9]) + x*r[1];
        m[i+2] = ((r[10]*z + y*r[6]) + 0.f*r[14]) + r[2]*x;
        m[i+3] = ((0.f*r[15] + z*r[11]) + r[3]*x) + y*r[7];
    }
    const double x = 0.f-camera.position.x, y = 0.f-camera.position.y, z = 0.f-camera.position.z;
    m[12] = float(((r[12] + r[8]*z) + r[4]*y) + r[0]*x);
    m[13] = float(((r[13] + r[5]*y) + z*r[9]) + x*r[1]);
    m[14] = float(((r[10]*z + y*r[6]) + r[14]) + r[2]*x);
    m[15] = float(((r[15] + z*r[11]) + r[3]*x) + y*r[7]);
    return m;""")


def hud(body):
    # For finite binary32 operands the source adds and rounds straight
    # back to binary32. Keep its explicit NaN path for malformed values.
    anchor = "        auto &output = hud.elements[element];"
    return replace(body, anchor, anchor + """
        const auto u = std::bit_cast<float>(output.word_1c);
        const auto v = std::bit_cast<float>(output.word_20);
        if (std::isfinite(u) && std::isfinite(v))
        {
            output.word_1c = std::bit_cast<std::uint32_t>(float(x) + u);
            output.word_20 = std::bit_cast<std::uint32_t>(float(y) + v);
            continue;
        }""")


def transform(name, body):
    return dict(zip(FILES, (world, tick, impacts, projection, bounds, pairs, camera, hud)))[name](body)
