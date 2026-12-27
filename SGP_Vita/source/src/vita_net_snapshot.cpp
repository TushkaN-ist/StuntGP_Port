#include "vita_net_snapshot.hpp"
#include "sgn/race_session.hpp"
#include <algorithm>
#include <cmath>

namespace sgpplay::snapshot {
using namespace sgn::retail;
namespace {
constexpr unsigned horizon=12; // 200 ms at 60 Hz
Axis add(Axis a,Axis b) {return {a.x+b.x,a.y+b.y,a.z+b.z};}
Axis sub(Axis a,Axis b) {return {a.x-b.x,a.y-b.y,a.z-b.z};}
Axis mul(Axis a,float k) {return {a.x*k,a.y*k,a.z*k};}
float dot(Axis a,Axis b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
Axis cross(Axis a,Axis b) {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
Axis unit(Axis v) {return mul(v,1.f/std::sqrt(dot(v,v)));}
Axis column(const VehicleMatrix &m,unsigned i) {return {m[i],m[i+1],m[i+2]};}
void store(VehicleMatrix &m,unsigned i,Axis a) {m[i]=a.x;m[i+1]=a.y;m[i+2]=a.z;}
Axis mix(Axis a,Axis b,float k) {return add(a,mul(sub(b,a),k));}

// Small rotations are represented by the skew part of the one-tick
// rotation. The Cayley transform preserves lengths even over a lost packet.
Axis rotate(Axis v,Axis spin,float ticks) {
    const Axis r=mul(spin,.5f*ticks);
    return add(v,mul(cross(r,add(v,cross(r,v))),2.f/(1.f+dot(r,r))));
}
unsigned lead(const Car &car,unsigned age) {
    if(car.stopped || car.input_hold)return 0; // the reset rig has just moved
    return std::min(age,horizon);
}
Axis error(const VehicleState &p,const Car &car,unsigned age) {
    const float dt=float(lead(car,age));
    return {car.x+car.vx*dt-p.position.x,car.y+car.vy*dt-p.position.y,car.z+car.vz*dt-p.position.z};
}
void correct_rotation(VehicleState &p,const Car &car,unsigned age,float k) {
    const float dt=float(lead(car,age));
    const auto new_up=rotate(car.up,car.spin,dt);
    const auto new_forward=rotate(car.forward,car.spin,dt);
    auto &m=p.orientation;
    const auto old_up=column(m,4), old_forward=column(m,8);
    // Interpolate on the usual small corrections. On inversion or a reset
    // the opposite directions could cancel, so adopt the new pose directly.
    if(dot(old_up,new_up)<0 || dot(old_forward,new_forward)<0)k=1;
    auto up=mix(old_up,new_up,k), forward=mix(old_forward,new_forward,k);
    auto right=cross(up,forward);
    if(dot(right,right)<.01f) {
        forward=new_forward;
        right=cross(new_up,forward);
    }
    forward=unit(forward);
    right=unit(right);
    store(m,0,right);
    store(m,4,cross(forward,right));
    store(m,8,forward);
    auto &inc=p.incremental;
    const float step=age>=horizon || car.input_hold || car.stopped ? 0.f : 1.f;
    store(inc,0,rotate({1,0,0},car.spin,step));
    store(inc,4,rotate({0,1,0},car.spin,step));
    store(inc,8,rotate({0,0,1},car.spin,step));
}
// Pair collisions read the cached body before the corresponding car's
// contact step. Shift the swept probes with the corrected pose so the next
// track query does not interpret a network correction as a physical impact.
void correct_contacts(contact::solver::State &contact,const VehicleState &p) {
    auto &body=contact.body;
    auto set=[](auto &v,const auto &xyz){v.x=xyz.x;v.y=xyz.y;v.z=xyz.z;};
    set(body.position,p.position);
    set(body.previous_position,p.previous_position);
    set(body.velocity,p.velocity);
    body.orientation=p.orientation;
    body.incremental=p.incremental;
    for(unsigned i=0;i<contact.rig.count;++i)
        contact::update_probe_position(body,contact.rig.probes[i]);
}
}

Car capture(const RaceSessionState &s,unsigned slot,unsigned tick) {
    const auto &p=s.vehicles.physics[slot];
    const auto &r=s.vehicles.race[slot];
    const auto &m=p.incremental;
    Car car{};
    car.tick=tick;
    car.x=p.position.x;car.y=p.position.y;car.z=p.position.z;
    car.vx=p.velocity.x;car.vy=p.velocity.y;car.vz=p.velocity.z;
    car.up=column(p.orientation,4);
    car.forward=column(p.orientation,8);
    car.spin={(m[6]-m[9])*.5f,(m[8]-m[2])*.5f,(m[1]-m[4])*.5f};
    for(unsigned i=0;i<4;++i)car.wheels[i]=p.wheels[i].speed;
    car.speed=p.speed;car.steering=p.steering;car.rpm=p.rpm;
    car.energy=p.energy;car.turbo_rpm=p.turbo_rpm;
    car.score=p.score;car.progress=r.progress;
    car.pitch=p.body_pitch;car.roll=p.body_roll;car.heave=p.body_heave;
    car.race_timer=r.race_timer;car.lap_timer=r.lap_timer;car.best_lap_ticks=r.best_lap_ticks;
    car.collision_hold=r.collision_hold;car.lap=r.lap_index;car.gear=p.gear;
    // The engine and the brake light have their own decay and can remain
    // active after a button has been released. No VehicleInput fields here.
    car.turbo=p.turbo_active;car.brake=p.brake_signal;car.input_hold=r.input_hold;
    car.finish=p.energy_exempt ? r.finish_state+1u : 0u;
    car.stopped=r.stopped;
    return car;
}

bool valid(const Car &c) {
    // Positive bounds also reject NaN/Inf. Network values can never become
    // spline pointers, model IDs or arbitrary indices into physics tables.
    auto bound=[](float v,float limit){return std::abs(v)<=limit;};
    auto axis=[&](Axis a){
        const auto n=dot(a,a);
        return n>=.8f && n<=1.2f;
    };
    if(!c.tick || c.lap< -1 || c.lap>24 || c.gear>7 || c.turbo>1 || c.stopped>1 ||
       c.finish>6 || c.input_hold>30 || c.reserved || c.collision_hold>216000 ||
       c.race_timer< -1 || c.race_timer>864000 || c.lap_timer< -1 ||
       c.lap_timer>864000 || c.best_lap_ticks>864000)return false;
    for(float w:c.wheels)if(!bound(w,2000.f))return false;
    return bound(c.x,2000000.f) && bound(c.y,100000.f) && bound(c.z,2000000.f) &&
           bound(c.vx,1000.f) && bound(c.vy,1000.f) && bound(c.vz,1000.f) &&
           axis(c.up) && axis(c.forward) && bound(dot(c.up,c.forward),.75f) &&
           dot(c.spin,c.spin)<=1.1f && bound(c.speed,2000.f) && bound(c.steering,180.f) &&
           bound(c.rpm,100000.f) && bound(c.energy,100000.f) && bound(c.turbo_rpm,100000.f) &&
           bound(c.score,1.e9f) && bound(c.progress,10000.f) &&
           bound(c.pitch,10.f) && bound(c.roll,10.f) && bound(c.heave,1000.f);
}

float prediction_error(const RaceSessionState &s,unsigned slot,const Car &c,unsigned age) {
    const auto delta=error(s.vehicles.physics[slot],c,age);
    return std::sqrt(dot(delta,delta));
}

void apply(RaceSessionState &s,unsigned slot,const Car &c,unsigned age,unsigned smooth) {
    auto &p=s.vehicles.physics[slot];
    auto &r=s.vehicles.race[slot];
    const auto &params=s.vehicles.parameters[slot];
    const auto delta=error(p,c,age);
    // Three contact diameters is a teleport rather than a normal correction.
    // Expired cars hold the last projected pose and cannot collide until a
    // fresh sample arrives. The local car never enters this function.
    const bool stale=age>=horizon;
    const bool snap=stale || c.input_hold || c.stopped || dot(delta,delta)>900.f*900.f;
    const float blend=snap ? 1.f : 2.f/float(std::clamp(smooth,2u,12u)+1);
    const auto shift=mul(delta,blend);
    p.position.x+=shift.x;p.position.y+=shift.y;p.position.z+=shift.z;
    if(snap)p.previous_position=p.position;
    else {
        p.previous_position.x+=shift.x;
        p.previous_position.y+=shift.y;
        p.previous_position.z+=shift.z;
    }
    const bool hold=stale || c.stopped;
    p.velocity=hold ? sgn::Vec3{} : sgn::Vec3{c.vx,c.vy,c.vz};
    p.previous_velocity=p.velocity;
    correct_rotation(p,c,age,blend);
    correct_contacts(s.vehicles.contact[slot],p);
    for(unsigned i=0;i<4;++i)p.wheels[i].speed=hold ? 0.f : c.wheels[i];
    p.speed=hold ? 0.f : c.speed;
    p.steering=c.steering;
    p.gear=std::min(int(c.gear),params.gear_count);
    p.rpm=std::clamp(c.rpm,0.f,params.rpm_limit);
    p.throttle=0;
    p.energy=std::clamp(c.energy,0.f,p.energy_capacity);
    p.turbo_active=hold ? 0 : c.turbo;
    p.turbo_rpm=hold ? 0.f : std::clamp(c.turbo_rpm,0.f,params.turbo_max);
    p.brake_signal=c.brake;
    p.score=c.score;
    p.body_pitch=c.pitch;p.body_roll=c.roll;p.body_heave=c.heave;
    r.progress=c.progress;
    r.lap_index=c.lap;r.race_index=c.lap+1;
    r.race_timer=c.race_timer;r.lap_timer=c.lap_timer;r.best_lap_ticks=c.best_lap_ticks;
    r.collision_hold=stale ? 60u : c.collision_hold;
    r.input_hold=c.input_hold;
    r.stopped=c.stopped;
    // energy_exempt is an ownership latch in the retail finish procedure.
    // Only the owner commits a crossing. Remote times arrive over the wire.
    r.finish_state=c.finish ? c.finish-1u : 0u;
}
}
