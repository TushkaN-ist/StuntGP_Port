#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace sgn::retail { struct RaceSessionState; }

namespace sgpplay::snapshot {
// SGPN v4 snapshot layout (unchanged since v3), little endian, IEEE binary32. All positions are in
// game units, velocity is displacement per simulation tick. No pad state,
// pointers, opaque vector lanes, or raw simulation objects are transmitted.
struct Axis { float x{},y{},z{}; };
struct Car {
    std::uint32_t tick{};
    float x{},y{},z{},vx{},vy{},vz{};
    Axis up{},forward{},spin{};
    float wheels[4]{};
    float speed{},steering{},rpm{},energy{},turbo_rpm{},score{},progress{};
    float pitch{},roll{},heave{};
    std::int32_t race_timer{},lap_timer{};
    std::uint32_t best_lap_ticks{},collision_hold{};
    std::int8_t lap{};
    std::uint8_t gear{},turbo{},brake{},input_hold{},finish{},stopped{},reserved{};
};
static_assert(sizeof(Car)==144 && offsetof(Car,x)==4 && offsetof(Car,race_timer)==120 &&
              offsetof(Car,lap)==136 && std::is_trivially_copyable_v<Car>);

Car capture(const sgn::retail::RaceSessionState &s,unsigned slot,unsigned tick);
bool valid(const Car &car);
float prediction_error(const sgn::retail::RaceSessionState &s,unsigned slot,const Car &car,unsigned age);
void apply(sgn::retail::RaceSessionState &s,unsigned slot,const Car &car,unsigned age,unsigned smooth);
}
