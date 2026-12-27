"""Specialize the PSP race loop after its normal per-file precision choices.

The shared spline source still uses binary64 for the segment test and final
Z interpolation. Narrowing those calculations changes the AI's commands.
"""

FILES = ("vehicle_ai_automatic.cpp", "vehicle_ai_rival.cpp", "vehicle_ai.cpp",
         "contact_ai_stunts.cpp", "retail_spline.cpp")


def _replace(body, old, new, count=1):
    if body.count(old) != count:
        raise ValueError(f"Check PSP AI source boundary: {old[:64]}")
    return body.replace(old, new)


def _route(body):
    return _replace(body, """    std::array<Vec3, 3> points;
    for (unsigned i = 0; i < 3; ++i)
        points[i] = xyz(sample_spline(splines[i], f32(float(g.route_distances[i]) + distance)).value);
    const auto &middle = points[1];
    const auto &edge = points[lateral < 0 ? 2 : 0];""", """    // All three projection cursors still advance. Only the chosen edge
    // contributes to this interpolation of the already validated PMD.
    const auto sample = [&](unsigned i) {
        return xyz(sample_spline(splines[i], f32(float(g.route_distances[i]) + distance)).value);
    };
    const auto middle = sample(1);
    // Preserve the source's sign of zero at points on a coordinate plane.
    if (lateral == 0 && middle.x != 0 && middle.y != 0 && middle.z != 0)
        return middle;
    const auto edge = sample(lateral < 0 ? 2 : 0);""")


def _rivals(body):
    # Follow/pass/yield need the whole field. After that, the steering and
    # stall handlers only read field[current]. Refresh this row after each
    # of the live control changes (stunts and pedals) in the original order.
    body = _replace(body, """AiField observations(const AiRivalWorld &w)
{
    AiField field{};
    for (unsigned j = 0; j < 6; ++j)
    {""", """void psp_observe_rival(AiField &field, const AiRivalWorld &w, unsigned j)
{""")
    body = _replace(body, """        o.gear = p.gear;
    }
    return field;""", """        o.gear = p.gear;
}
AiField observations(const AiRivalWorld &w)
{
    AiField field{};
    for (unsigned j = 0; j < 6; ++j)
        psp_observe_rival(field, w, j);
    return field;""")
    return _replace(body, "\n    field = observations(w);",
                     "\n    psp_observe_rival(field, w, current);", 2)


def _tactics(body):
    # Most progress values are between 0 and a few hundred. For a finite
    # positive float below 2^24, whole multiples of 100 in that interval
    # are exact floats, and subtraction from the same lap is exact.
    body = _replace(body, "    return std::fmod(d(progress), 100.0f);", """    if (progress >= 0.0f && progress < 16777216.0f)
        return progress - float((int(progress) / 100) * 100);
    return std::fmod(d(progress), 100.0f);""")
    return _replace(body, "std::fmod(p < 0 ? p + 100 : p, 100.0f)",
                     "progress_remainder(p < 0 ? p + 100 : p)")


def _stunts(body):
    # With the terminator already selected, the source performs no RNG
    # draws and always clears the planned distance. Keep all earlier gates.
    return _replace(body, "    const auto route = resolve_ai_routes(globals.routes, 0x407010)[2];",
                    """    if (car.ai.counter2674 < knots.size() && knots[car.ai.counter2674].progress == 0)
    {
        helper.planned_route_distance = 0;
        return;
    }
    const auto route = resolve_ai_routes(globals.routes, 0x407010)[2];""")


def _splines(body):
    # Only replace an individual operation followed immediately by a cast
    # to float. Keep the two-operation Z expression and scaled index intact.
    body = _replace(body, """    return {vehicle_f32(double(a.x) - b.x), vehicle_f32(double(a.y) - b.y), vehicle_f32(double(a.z) - b.z), 0};""",
                    """    return {a.x - b.x, a.y - b.y, a.z - b.z, 0};""")
    body = _replace(body, """    const double fraction = std::fmod(double(vehicle_f32(scaled)), 1.0);
    const float x = vehicle_f32(fraction * delta.x), y = vehicle_f32(fraction * delta.y);
    VehicleVector result{vehicle_f32(double(x) + first.value.x), vehicle_f32(double(y) + first.value.y),
                         vehicle_f32(fraction * delta.z + first.value.z), first.value.w};""",
                    """    const float scalar = vehicle_f32(scaled);
    const float fraction = scalar >= 0.f && scalar < 8388608.f
        ? scalar - float(int(scalar))
        : vehicle_f32(std::fmod(double(scalar), 1.0));
    const float x = fraction * delta.x, y = fraction * delta.y;
    VehicleVector result{x + first.value.x, y + first.value.y,
                         vehicle_f32(double(fraction) * delta.z + first.value.z), first.value.w};""")
    # Cache only the pure normalization. No spline pointer survives a call.
    # Comparing all input bits allows reuse across cars, tracks and reloads
    # without stale results, even if the allocator reuses the same address.
    return _replace(body, """        float length{};
        const auto delta = vehicle_normalize(difference(next.value, first.value), &length);""",
                    """        struct SegmentUnit { VehicleVector input, unit; float magnitude; };
        static SegmentUnit units[64]{}; // single PSP simulation thread
        auto &slot = units[(index + spline.descriptor.id * 17u) & 63u];
        const auto input = difference(next.value, first.value);
        if (slot.magnitude == 0 || std::memcmp(&slot.input, &input, sizeof input) != 0)
        {
            slot.input = input;
            slot.unit = vehicle_normalize(input, &slot.magnitude);
        }
        const float length = slot.magnitude;
        const auto delta = slot.unit;""")


def transform(name, body):
    patch = dict(zip(FILES, (_route, _rivals, _tactics, _stunts, _splines))).get(name)
    return patch(body) if patch else body
