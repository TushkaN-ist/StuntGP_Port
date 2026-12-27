#include "sgn/source_vehicle_bootstrap.hpp"
#include "sgn/source_race_lifecycle.hpp"
#include "sgn/race_session.hpp"
namespace sgn::retail {
namespace {
// Copy source values, never C++ object representation/padding. Array copies
// contain source values only; native optional identities retain identity.
template<class T>void copy_source_value(T& to,const T& from){to=from;}
}
void clone_source_template_vehicle_413744(RaceSessionState& state,unsigned target){
    if(target==0||target>=6)throw SourceRaceLifecycleBoundary(0x413744,0,"source bootstrap clone target is not physical slot1..5");
    auto& v=state.vehicles;
    // Exact increasing owner map of49A1F8+[0,7724). No allocation, callback,
    // resource resolution, vehicle/world snapshot or host-only tail copy.
        // 0000..001F: configuration_identity.header
        copy_source_value(v.configuration_identity[target].header,v.configuration_identity[0].header);
        // 0020..021F: parameters.friction_curve
        copy_source_value(v.parameters[target].friction_curve,v.parameters[0].friction_curve);
        // 0220..0223: parameters.mass
        copy_source_value(v.parameters[target].mass,v.parameters[0].mass);
        // 0224..0227: parameters.com_a
        copy_source_value(v.parameters[target].com_a,v.parameters[0].com_a);
        // 0228..022B: parameters.com_b
        copy_source_value(v.parameters[target].com_b,v.parameters[0].com_b);
        // 022C..022F: parameters.com_height
        copy_source_value(v.parameters[target].com_height,v.parameters[0].com_height);
        // 0230..0233: parameters.wheelbase
        copy_source_value(v.parameters[target].wheelbase,v.parameters[0].wheelbase);
        // 0234..0237: parameters.track_front
        copy_source_value(v.parameters[target].track_front,v.parameters[0].track_front);
        // 0238..023B: parameters.track_rear
        copy_source_value(v.parameters[target].track_rear,v.parameters[0].track_rear);
        // 023C..023F: parameters.length
        copy_source_value(v.parameters[target].length,v.parameters[0].length);
        // 0240..0243: parameters.width
        copy_source_value(v.parameters[target].width,v.parameters[0].width);
        // 0244..0247: parameters.height
        copy_source_value(v.parameters[target].height,v.parameters[0].height);
        // 0248..024B: parameters.ride_height
        copy_source_value(v.parameters[target].ride_height,v.parameters[0].ride_height);
        // 024C..024F: parameters.steering_max
        copy_source_value(v.parameters[target].steering_max,v.parameters[0].steering_max);
        // 0250..0253: parameters.steering_acceleration
        copy_source_value(v.parameters[target].steering_acceleration,v.parameters[0].steering_acceleration);
        // 0254..0257: parameters.steering_sensitivity
        copy_source_value(v.parameters[target].steering_sensitivity,v.parameters[0].steering_sensitivity);
        // 0258..0457: parameters.steering_curve
        copy_source_value(v.parameters[target].steering_curve,v.parameters[0].steering_curve);
        // 0458..045B: source_uninterpreted.offset_0458
        copy_source_value(v.source_uninterpreted[target].offset_0458,v.source_uninterpreted[0].offset_0458);
        // 045C..045F: parameters.rpm_max
        copy_source_value(v.parameters[target].rpm_max,v.parameters[0].rpm_max);
        // 0460..0463: parameters.rpm_idle
        copy_source_value(v.parameters[target].rpm_idle,v.parameters[0].rpm_idle);
        // 0464..0467: parameters.rpm_limit
        copy_source_value(v.parameters[target].rpm_limit,v.parameters[0].rpm_limit);
        // 0468..046B: parameters.engine_decay
        copy_source_value(v.parameters[target].engine_decay,v.parameters[0].engine_decay);
        // 046C..046F: parameters.max_torque
        copy_source_value(v.parameters[target].max_torque,v.parameters[0].max_torque);
        // 0470..0C6F: parameters.torque_curves
        copy_source_value(v.parameters[target].torque_curves,v.parameters[0].torque_curves);
        // 0C70..0C73: parameters.drive_mode
        copy_source_value(v.parameters[target].drive_mode,v.parameters[0].drive_mode);
        // 0C74..0C77: parameters.gear_count
        copy_source_value(v.parameters[target].gear_count,v.parameters[0].gear_count);
        // 0C78..0C7B: parameters.manual_gears
        copy_source_value(v.parameters[target].manual_gears,v.parameters[0].manual_gears);
        // 0C7C..0C7F: parameters.final_drive
        copy_source_value(v.parameters[target].final_drive,v.parameters[0].final_drive);
        // 0C80..0C9F: parameters.ratios
        copy_source_value(v.parameters[target].ratios,v.parameters[0].ratios);
        // 0CA0..0CA3: parameters.shift_time
        copy_source_value(v.parameters[target].shift_time,v.parameters[0].shift_time);
        // 0CA4..0CA7: parameters.efficiency
        copy_source_value(v.parameters[target].efficiency,v.parameters[0].efficiency);
        // 0CA8..0CAB: parameters.power_split
        copy_source_value(v.parameters[target].power_split,v.parameters[0].power_split);
        // 0CAC..0CAF: parameters.drag_coefficient
        copy_source_value(v.parameters[target].drag_coefficient,v.parameters[0].drag_coefficient);
        // 0CB0..0CB3: parameters.lift_coefficient
        copy_source_value(v.parameters[target].lift_coefficient,v.parameters[0].lift_coefficient);
        // 0CB4..0CB7: parameters.frontal_area
        copy_source_value(v.parameters[target].frontal_area,v.parameters[0].frontal_area);
        // 0CB8..0CBB: parameters.tyres[0].radius
        copy_source_value(v.parameters[target].tyres[0].radius,v.parameters[0].tyres[0].radius);
        // 0CBC..0CBF: parameters.tyres[0].pressure
        copy_source_value(v.parameters[target].tyres[0].pressure,v.parameters[0].tyres[0].pressure);
        // 0CC0..0CC3: parameters.tyres[0].static_friction
        copy_source_value(v.parameters[target].tyres[0].static_friction,v.parameters[0].tyres[0].static_friction);
        // 0CC4..0CC7: parameters.tyres[0].kinetic_friction
        copy_source_value(v.parameters[target].tyres[0].kinetic_friction,v.parameters[0].tyres[0].kinetic_friction);
        // 0CC8..0CCB: parameters.tyres[1].radius
        copy_source_value(v.parameters[target].tyres[1].radius,v.parameters[0].tyres[1].radius);
        // 0CCC..0CCF: parameters.tyres[1].pressure
        copy_source_value(v.parameters[target].tyres[1].pressure,v.parameters[0].tyres[1].pressure);
        // 0CD0..0CD3: parameters.tyres[1].static_friction
        copy_source_value(v.parameters[target].tyres[1].static_friction,v.parameters[0].tyres[1].static_friction);
        // 0CD4..0CD7: parameters.tyres[1].kinetic_friction
        copy_source_value(v.parameters[target].tyres[1].kinetic_friction,v.parameters[0].tyres[1].kinetic_friction);
        // 0CD8..0CDB: parameters.tyres[2].radius
        copy_source_value(v.parameters[target].tyres[2].radius,v.parameters[0].tyres[2].radius);
        // 0CDC..0CDF: parameters.tyres[2].pressure
        copy_source_value(v.parameters[target].tyres[2].pressure,v.parameters[0].tyres[2].pressure);
        // 0CE0..0CE3: parameters.tyres[2].static_friction
        copy_source_value(v.parameters[target].tyres[2].static_friction,v.parameters[0].tyres[2].static_friction);
        // 0CE4..0CE7: parameters.tyres[2].kinetic_friction
        copy_source_value(v.parameters[target].tyres[2].kinetic_friction,v.parameters[0].tyres[2].kinetic_friction);
        // 0CE8..0CEB: parameters.tyres[3].radius
        copy_source_value(v.parameters[target].tyres[3].radius,v.parameters[0].tyres[3].radius);
        // 0CEC..0CEF: parameters.tyres[3].pressure
        copy_source_value(v.parameters[target].tyres[3].pressure,v.parameters[0].tyres[3].pressure);
        // 0CF0..0CF3: parameters.tyres[3].static_friction
        copy_source_value(v.parameters[target].tyres[3].static_friction,v.parameters[0].tyres[3].static_friction);
        // 0CF4..0CF7: parameters.tyres[3].kinetic_friction
        copy_source_value(v.parameters[target].tyres[3].kinetic_friction,v.parameters[0].tyres[3].kinetic_friction);
        // 0CF8..0CFB: parameters.tyres[0].travel_in
        copy_source_value(v.parameters[target].tyres[0].travel_in,v.parameters[0].tyres[0].travel_in);
        // 0CFC..0CFF: parameters.tyres[0].damping_in
        copy_source_value(v.parameters[target].tyres[0].damping_in,v.parameters[0].tyres[0].damping_in);
        // 0D00..0D03: parameters.tyres[0].stiffness_in
        copy_source_value(v.parameters[target].tyres[0].stiffness_in,v.parameters[0].tyres[0].stiffness_in);
        // 0D04..0D07: parameters.tyres[0].travel_out
        copy_source_value(v.parameters[target].tyres[0].travel_out,v.parameters[0].tyres[0].travel_out);
        // 0D08..0D0B: parameters.tyres[0].damping_out
        copy_source_value(v.parameters[target].tyres[0].damping_out,v.parameters[0].tyres[0].damping_out);
        // 0D0C..0D0F: parameters.tyres[0].stiffness_out
        copy_source_value(v.parameters[target].tyres[0].stiffness_out,v.parameters[0].tyres[0].stiffness_out);
        // 0D10..0D13: parameters.tyres[1].travel_in
        copy_source_value(v.parameters[target].tyres[1].travel_in,v.parameters[0].tyres[1].travel_in);
        // 0D14..0D17: parameters.tyres[1].damping_in
        copy_source_value(v.parameters[target].tyres[1].damping_in,v.parameters[0].tyres[1].damping_in);
        // 0D18..0D1B: parameters.tyres[1].stiffness_in
        copy_source_value(v.parameters[target].tyres[1].stiffness_in,v.parameters[0].tyres[1].stiffness_in);
        // 0D1C..0D1F: parameters.tyres[1].travel_out
        copy_source_value(v.parameters[target].tyres[1].travel_out,v.parameters[0].tyres[1].travel_out);
        // 0D20..0D23: parameters.tyres[1].damping_out
        copy_source_value(v.parameters[target].tyres[1].damping_out,v.parameters[0].tyres[1].damping_out);
        // 0D24..0D27: parameters.tyres[1].stiffness_out
        copy_source_value(v.parameters[target].tyres[1].stiffness_out,v.parameters[0].tyres[1].stiffness_out);
        // 0D28..0D2B: parameters.tyres[2].travel_in
        copy_source_value(v.parameters[target].tyres[2].travel_in,v.parameters[0].tyres[2].travel_in);
        // 0D2C..0D2F: parameters.tyres[2].damping_in
        copy_source_value(v.parameters[target].tyres[2].damping_in,v.parameters[0].tyres[2].damping_in);
        // 0D30..0D33: parameters.tyres[2].stiffness_in
        copy_source_value(v.parameters[target].tyres[2].stiffness_in,v.parameters[0].tyres[2].stiffness_in);
        // 0D34..0D37: parameters.tyres[2].travel_out
        copy_source_value(v.parameters[target].tyres[2].travel_out,v.parameters[0].tyres[2].travel_out);
        // 0D38..0D3B: parameters.tyres[2].damping_out
        copy_source_value(v.parameters[target].tyres[2].damping_out,v.parameters[0].tyres[2].damping_out);
        // 0D3C..0D3F: parameters.tyres[2].stiffness_out
        copy_source_value(v.parameters[target].tyres[2].stiffness_out,v.parameters[0].tyres[2].stiffness_out);
        // 0D40..0D43: parameters.tyres[3].travel_in
        copy_source_value(v.parameters[target].tyres[3].travel_in,v.parameters[0].tyres[3].travel_in);
        // 0D44..0D47: parameters.tyres[3].damping_in
        copy_source_value(v.parameters[target].tyres[3].damping_in,v.parameters[0].tyres[3].damping_in);
        // 0D48..0D4B: parameters.tyres[3].stiffness_in
        copy_source_value(v.parameters[target].tyres[3].stiffness_in,v.parameters[0].tyres[3].stiffness_in);
        // 0D4C..0D4F: parameters.tyres[3].travel_out
        copy_source_value(v.parameters[target].tyres[3].travel_out,v.parameters[0].tyres[3].travel_out);
        // 0D50..0D53: parameters.tyres[3].damping_out
        copy_source_value(v.parameters[target].tyres[3].damping_out,v.parameters[0].tyres[3].damping_out);
        // 0D54..0D57: parameters.tyres[3].stiffness_out
        copy_source_value(v.parameters[target].tyres[3].stiffness_out,v.parameters[0].tyres[3].stiffness_out);
        // 0D58..0D5B: parameters.brake_acceleration
        copy_source_value(v.parameters[target].brake_acceleration,v.parameters[0].brake_acceleration);
        // 0D5C..0D5F: parameters.brake_bias
        copy_source_value(v.parameters[target].brake_bias,v.parameters[0].brake_bias);
        // 0D60..0D63: parameters.turbo_acceleration
        copy_source_value(v.parameters[target].turbo_acceleration,v.parameters[0].turbo_acceleration);
        // 0D64..0D67: parameters.turbo_max
        copy_source_value(v.parameters[target].turbo_max,v.parameters[0].turbo_max);
        // 0D68..0D6B: parameters.turbo_decay
        copy_source_value(v.parameters[target].turbo_decay,v.parameters[0].turbo_decay);
        // 0D6C..0D6F: parameters.turbo_scale
        copy_source_value(v.parameters[target].turbo_scale,v.parameters[0].turbo_scale);
        // 0D70..0F6F: parameters.turbo_curve
        copy_source_value(v.parameters[target].turbo_curve,v.parameters[0].turbo_curve);
        // 0F70..0F73: parameters.turbo_consumption
        copy_source_value(v.parameters[target].turbo_consumption,v.parameters[0].turbo_consumption);
        // 0F74..0F77: parameters.turbo_energy_threshold
        copy_source_value(v.parameters[target].turbo_energy_threshold,v.parameters[0].turbo_energy_threshold);
        // 0F78..0F7B: parameters.fuel_capacity
        copy_source_value(v.parameters[target].fuel_capacity,v.parameters[0].fuel_capacity);
        // 0F7C..0F7F: parameters.fuel_unit_mass
        copy_source_value(v.parameters[target].fuel_unit_mass,v.parameters[0].fuel_unit_mass);
        // 0F80..0F83: parameters.fuel_consumption
        copy_source_value(v.parameters[target].fuel_consumption,v.parameters[0].fuel_consumption);
        // 0F84..1183: parameters.consumption_curve
        copy_source_value(v.parameters[target].consumption_curve,v.parameters[0].consumption_curve);
        // 1184..1187: parameters.refuel_rate
        copy_source_value(v.parameters[target].refuel_rate,v.parameters[0].refuel_rate);
        // 1188..1387: parameters.digital_steering
        copy_source_value(v.parameters[target].digital_steering,v.parameters[0].digital_steering);
        // 1388..1587: parameters.digital_brake
        copy_source_value(v.parameters[target].digital_brake,v.parameters[0].digital_brake);
        // 1588..1787: parameters.analog_steering
        copy_source_value(v.parameters[target].analog_steering,v.parameters[0].analog_steering);
        // 1788..1987: parameters.analog_brake
        copy_source_value(v.parameters[target].analog_brake,v.parameters[0].analog_brake);
        // 1988..1B87: parameters.velocity_steering
        copy_source_value(v.parameters[target].velocity_steering,v.parameters[0].velocity_steering);
        // 1B88..1B8B: source_uninterpreted.offset_1b88
        copy_source_value(v.source_uninterpreted[target].offset_1b88,v.source_uninterpreted[0].offset_1b88);
        // 1B8C..1B8F: drivers.skill
        copy_source_value(v.drivers[target].skill,v.drivers[0].skill);
        // 1B90..1B93: drivers.mode
        copy_source_value(v.drivers[target].mode,v.drivers[0].mode);
        // 1B94..1B97: parameters.launch_time
        copy_source_value(v.parameters[target].launch_time,v.parameters[0].launch_time);
        // 1B98..1B9B: parameters.launch_tolerance
        copy_source_value(v.parameters[target].launch_tolerance,v.parameters[0].launch_tolerance);
        // 1B9C..1B9F: parameters.launch_speed
        copy_source_value(v.parameters[target].launch_speed,v.parameters[0].launch_speed);
        // 1BA0..1BA3: parameters.max_pitch_speed
        copy_source_value(v.parameters[target].max_pitch_speed,v.parameters[0].max_pitch_speed);
        // 1BA4..1BA7: parameters.max_yaw_speed
        copy_source_value(v.parameters[target].max_yaw_speed,v.parameters[0].max_yaw_speed);
        // 1BA8..1BAB: race.active
        copy_source_value(v.race[target].active,v.race[0].active);
        // 1BAC..1BBB: physics.position
        copy_source_value(v.physics[target].position,v.physics[0].position);
        // 1BBC..1BCB: physics.previous_position
        copy_source_value(v.physics[target].previous_position,v.physics[0].previous_position);
        // 1BCC..1C0B: physics.orientation
        copy_source_value(v.physics[target].orientation,v.physics[0].orientation);
        // 1C0C..1C4B: physics.incremental
        copy_source_value(v.physics[target].incremental,v.physics[0].incremental);
        // 1C4C..1C8B: physics.secondary_rotation
        copy_source_value(v.physics[target].secondary_rotation,v.physics[0].secondary_rotation);
        // 1C8C..1C97: physics.velocity
        copy_source_value(v.physics[target].velocity,v.physics[0].velocity);
        // 1C98..1C9B: physics.velocity_w
        copy_source_value(v.physics[target].velocity_w,v.physics[0].velocity_w);
        // 1C9C..1CA7: physics.previous_velocity
        copy_source_value(v.physics[target].previous_velocity,v.physics[0].previous_velocity);
        // 1CA8..1CAB: physics.previous_velocity_w
        copy_source_value(v.physics[target].previous_velocity_w,v.physics[0].previous_velocity_w);
        // 1CAC..1CB7: physics.acceleration
        copy_source_value(v.physics[target].acceleration,v.physics[0].acceleration);
        // 1CB8..1CBB: source_uninterpreted.offset_1cb8
        copy_source_value(v.source_uninterpreted[target].offset_1cb8,v.source_uninterpreted[0].offset_1cb8);
        // 1CBC..1CCB: physics.basis_x
        copy_source_value(v.physics[target].basis_x,v.physics[0].basis_x);
        // 1CCC..1CD7: physics.up
        copy_source_value(v.physics[target].up,v.physics[0].up);
        // 1CD8..1CDB: physics.basis_y_w
        copy_source_value(v.physics[target].basis_y_w,v.physics[0].basis_y_w);
        // 1CDC..1CEB: physics.basis_z
        copy_source_value(v.physics[target].basis_z,v.physics[0].basis_z);
        // 1CEC..1CEF: physics.total_speed
        copy_source_value(v.physics[target].total_speed,v.physics[0].total_speed);
        // 1CF0..1CF3: physics.speed
        copy_source_value(v.physics[target].speed,v.physics[0].speed);
        // 1CF4..1CF7: physics.steering
        copy_source_value(v.physics[target].steering,v.physics[0].steering);
        // 1CF8..1CFB: physics.throttle
        copy_source_value(v.physics[target].throttle,v.physics[0].throttle);
        // 1CFC..1CFF: physics.rpm
        copy_source_value(v.physics[target].rpm,v.physics[0].rpm);
        // 1D00..1D03: physics.engine_output
        copy_source_value(v.physics[target].engine_output,v.physics[0].engine_output);
        // 1D04..1D07: physics.engine_output_scale
        copy_source_value(v.physics[target].engine_output_scale,v.physics[0].engine_output_scale);
        // 1D08..1F07: physics.engine_output_curve
        copy_source_value(v.physics[target].engine_output_curve,v.physics[0].engine_output_curve);
        // 1F08..1F0B: physics.torque
        copy_source_value(v.physics[target].torque,v.physics[0].torque);
        // 1F0C..1F0F: physics.torque_curve
        copy_source_value(v.physics[target].torque_curve,v.physics[0].torque_curve);
        // 1F10..1F13: physics.gear
        copy_source_value(v.physics[target].gear,v.physics[0].gear);
        // 1F14..1F17: physics.clutch
        copy_source_value(v.physics[target].clutch,v.physics[0].clutch);
        // 1F18..1F1B: source_uninterpreted.offset_1f18
        copy_source_value(v.source_uninterpreted[target].offset_1f18,v.source_uninterpreted[0].offset_1f18);
        // 1F1C..1F1F: physics.downshift_ticks
        copy_source_value(v.physics[target].downshift_ticks,v.physics[0].downshift_ticks);
        // 1F20..1F23: physics.drag_force
        copy_source_value(v.physics[target].drag_force,v.physics[0].drag_force);
        // 1F24..1F27: physics.lift_force
        copy_source_value(v.physics[target].lift_force,v.physics[0].lift_force);
        // 1F28..1F2B: physics.drive_force
        copy_source_value(v.physics[target].drive_force,v.physics[0].drive_force);
        // 1F2C..1F3B: history.samples[0].position
        copy_source_value(v.history[target].samples[0].position,v.history[0].samples[0].position);
        // 1F3C..1F3F: history.samples[0].radius
        copy_source_value(v.history[target].samples[0].radius,v.history[0].samples[0].radius);
        // 1F40..1F4F: history.samples[1].position
        copy_source_value(v.history[target].samples[1].position,v.history[0].samples[1].position);
        // 1F50..1F53: history.samples[1].radius
        copy_source_value(v.history[target].samples[1].radius,v.history[0].samples[1].radius);
        // 1F54..1F63: history.samples[2].position
        copy_source_value(v.history[target].samples[2].position,v.history[0].samples[2].position);
        // 1F64..1F67: history.samples[2].radius
        copy_source_value(v.history[target].samples[2].radius,v.history[0].samples[2].radius);
        // 1F68..1F77: history.samples[3].position
        copy_source_value(v.history[target].samples[3].position,v.history[0].samples[3].position);
        // 1F78..1F7B: history.samples[3].radius
        copy_source_value(v.history[target].samples[3].radius,v.history[0].samples[3].radius);
        // 1F7C..1F8B: history.samples[4].position
        copy_source_value(v.history[target].samples[4].position,v.history[0].samples[4].position);
        // 1F8C..1F8F: history.samples[4].radius
        copy_source_value(v.history[target].samples[4].radius,v.history[0].samples[4].radius);
        // 1F90..1F9F: history.samples[5].position
        copy_source_value(v.history[target].samples[5].position,v.history[0].samples[5].position);
        // 1FA0..1FA3: history.samples[5].radius
        copy_source_value(v.history[target].samples[5].radius,v.history[0].samples[5].radius);
        // 1FA4..1FB3: history.samples[6].position
        copy_source_value(v.history[target].samples[6].position,v.history[0].samples[6].position);
        // 1FB4..1FB7: history.samples[6].radius
        copy_source_value(v.history[target].samples[6].radius,v.history[0].samples[6].radius);
        // 1FB8..1FC7: history.samples[7].position
        copy_source_value(v.history[target].samples[7].position,v.history[0].samples[7].position);
        // 1FC8..1FCB: history.samples[7].radius
        copy_source_value(v.history[target].samples[7].radius,v.history[0].samples[7].radius);
        // 1FCC..1FCF: history.ticks
        copy_source_value(v.history[target].ticks,v.history[0].ticks);
        // 1FD0..1FD3: physics.air_factor
        copy_source_value(v.physics[target].air_factor,v.physics[0].air_factor);
        // 1FD4..1FD7: physics.previous_contact_class
        copy_source_value(v.physics[target].previous_contact_class,v.physics[0].previous_contact_class);
        // 1FD8..1FDB: physics.contact_class
        copy_source_value(v.physics[target].contact_class,v.physics[0].contact_class);
        // 1FDC..1FDF: physics.contact_hold
        copy_source_value(v.physics[target].contact_hold,v.physics[0].contact_hold);
        // 1FE0..1FE3: physics.wheels[0].acceleration
        copy_source_value(v.physics[target].wheels[0].acceleration,v.physics[0].wheels[0].acceleration);
        // 1FE4..1FE7: physics.wheels[0].speed
        copy_source_value(v.physics[target].wheels[0].speed,v.physics[0].wheels[0].speed);
        // 1FE8..1FEB: physics.wheels[0].slip
        copy_source_value(v.physics[target].wheels[0].slip,v.physics[0].wheels[0].slip);
        // 1FEC..1FEF: physics.wheels[0].load
        copy_source_value(v.physics[target].wheels[0].load,v.physics[0].wheels[0].load);
        // 1FF0..1FF3: physics.wheels[0].reference_load
        copy_source_value(v.physics[target].wheels[0].reference_load,v.physics[0].wheels[0].reference_load);
        // 1FF4..1FF7: physics.wheels[0].lateral_speed
        copy_source_value(v.physics[target].wheels[0].lateral_speed,v.physics[0].wheels[0].lateral_speed);
        // 1FF8..1FFB: particles.field_1ff8[0]
        copy_source_value(v.particles[target].field_1ff8[0],v.particles[0].field_1ff8[0]);
        // 1FFC..1FFF: physics.wheels[0].rolling_force
        copy_source_value(v.physics[target].wheels[0].rolling_force,v.physics[0].wheels[0].rolling_force);
        // 2000..200F: source_uninterpreted.offset_2000
        copy_source_value(v.source_uninterpreted[target].offset_2000,v.source_uninterpreted[0].offset_2000);
        // 2010..2013: physics.wheels[0].grip_usage
        copy_source_value(v.physics[target].wheels[0].grip_usage,v.physics[0].wheels[0].grip_usage);
        // 2014..2017: physics.wheels[0].static_friction
        copy_source_value(v.physics[target].wheels[0].static_friction,v.physics[0].wheels[0].static_friction);
        // 2018..201B: physics.wheels[0].kinetic_friction
        copy_source_value(v.physics[target].wheels[0].kinetic_friction,v.physics[0].wheels[0].kinetic_friction);
        // 201C..202B: presentation.wheel_centers[0]
        copy_source_value(v.presentation[target].wheel_centers[0],v.presentation[0].wheel_centers[0]);
        // 202C..203B: physics.wheels[0].contact_normal
        copy_source_value(v.physics[target].wheels[0].contact_normal,v.physics[0].wheels[0].contact_normal);
        // 203C..204F: source_uninterpreted.offset_203c
        copy_source_value(v.source_uninterpreted[target].offset_203c,v.source_uninterpreted[0].offset_203c);
        // 2050..2053: physics.wheels[0].contact_countdown
        copy_source_value(v.physics[target].wheels[0].contact_countdown,v.physics[0].wheels[0].contact_countdown);
        // 2054..2057: contact.wheels[0].previous_type
        copy_source_value(v.contact[target].wheels[0].previous_type,v.contact[0].wheels[0].previous_type);
        // 2058..205B: contact.wheels[0].type
        copy_source_value(v.contact[target].wheels[0].type,v.contact[0].wheels[0].type);
        // 205C..205F: contact.wheels[0].changed
        copy_source_value(v.contact[target].wheels[0].changed,v.contact[0].wheels[0].changed);
        // 2060..2063: contact.wheels[0].current_load
        copy_source_value(v.contact[target].wheels[0].current_load,v.contact[0].wheels[0].current_load);
        // 2064..2067: physics.wheels[0].surface_grip
        copy_source_value(v.physics[target].wheels[0].surface_grip,v.physics[0].wheels[0].surface_grip);
        // 2068..206B: physics.wheels[0].surface_roughness
        copy_source_value(v.physics[target].wheels[0].surface_roughness,v.physics[0].wheels[0].surface_roughness);
        // 206C..206F: physics.wheels[0].surface_rolling
        copy_source_value(v.physics[target].wheels[0].surface_rolling,v.physics[0].wheels[0].surface_rolling);
        // 2070..2073: wheels[0].previous_angle
        copy_source_value(v.wheels[target][0].previous_angle,v.wheels[0][0].previous_angle);
        // 2074..2077: wheels[0].current_angle
        copy_source_value(v.wheels[target][0].current_angle,v.wheels[0][0].current_angle);
        // 2078..207B: physics.wheels[1].acceleration
        copy_source_value(v.physics[target].wheels[1].acceleration,v.physics[0].wheels[1].acceleration);
        // 207C..207F: physics.wheels[1].speed
        copy_source_value(v.physics[target].wheels[1].speed,v.physics[0].wheels[1].speed);
        // 2080..2083: physics.wheels[1].slip
        copy_source_value(v.physics[target].wheels[1].slip,v.physics[0].wheels[1].slip);
        // 2084..2087: physics.wheels[1].load
        copy_source_value(v.physics[target].wheels[1].load,v.physics[0].wheels[1].load);
        // 2088..208B: physics.wheels[1].reference_load
        copy_source_value(v.physics[target].wheels[1].reference_load,v.physics[0].wheels[1].reference_load);
        // 208C..208F: physics.wheels[1].lateral_speed
        copy_source_value(v.physics[target].wheels[1].lateral_speed,v.physics[0].wheels[1].lateral_speed);
        // 2090..2093: particles.field_1ff8[1]
        copy_source_value(v.particles[target].field_1ff8[1],v.particles[0].field_1ff8[1]);
        // 2094..2097: physics.wheels[1].rolling_force
        copy_source_value(v.physics[target].wheels[1].rolling_force,v.physics[0].wheels[1].rolling_force);
        // 2098..20A7: source_uninterpreted.offset_2098
        copy_source_value(v.source_uninterpreted[target].offset_2098,v.source_uninterpreted[0].offset_2098);
        // 20A8..20AB: physics.wheels[1].grip_usage
        copy_source_value(v.physics[target].wheels[1].grip_usage,v.physics[0].wheels[1].grip_usage);
        // 20AC..20AF: physics.wheels[1].static_friction
        copy_source_value(v.physics[target].wheels[1].static_friction,v.physics[0].wheels[1].static_friction);
        // 20B0..20B3: physics.wheels[1].kinetic_friction
        copy_source_value(v.physics[target].wheels[1].kinetic_friction,v.physics[0].wheels[1].kinetic_friction);
        // 20B4..20C3: presentation.wheel_centers[1]
        copy_source_value(v.presentation[target].wheel_centers[1],v.presentation[0].wheel_centers[1]);
        // 20C4..20D3: physics.wheels[1].contact_normal
        copy_source_value(v.physics[target].wheels[1].contact_normal,v.physics[0].wheels[1].contact_normal);
        // 20D4..20E7: source_uninterpreted.offset_20d4
        copy_source_value(v.source_uninterpreted[target].offset_20d4,v.source_uninterpreted[0].offset_20d4);
        // 20E8..20EB: physics.wheels[1].contact_countdown
        copy_source_value(v.physics[target].wheels[1].contact_countdown,v.physics[0].wheels[1].contact_countdown);
        // 20EC..20EF: contact.wheels[1].previous_type
        copy_source_value(v.contact[target].wheels[1].previous_type,v.contact[0].wheels[1].previous_type);
        // 20F0..20F3: contact.wheels[1].type
        copy_source_value(v.contact[target].wheels[1].type,v.contact[0].wheels[1].type);
        // 20F4..20F7: contact.wheels[1].changed
        copy_source_value(v.contact[target].wheels[1].changed,v.contact[0].wheels[1].changed);
        // 20F8..20FB: contact.wheels[1].current_load
        copy_source_value(v.contact[target].wheels[1].current_load,v.contact[0].wheels[1].current_load);
        // 20FC..20FF: physics.wheels[1].surface_grip
        copy_source_value(v.physics[target].wheels[1].surface_grip,v.physics[0].wheels[1].surface_grip);
        // 2100..2103: physics.wheels[1].surface_roughness
        copy_source_value(v.physics[target].wheels[1].surface_roughness,v.physics[0].wheels[1].surface_roughness);
        // 2104..2107: physics.wheels[1].surface_rolling
        copy_source_value(v.physics[target].wheels[1].surface_rolling,v.physics[0].wheels[1].surface_rolling);
        // 2108..210B: wheels[1].previous_angle
        copy_source_value(v.wheels[target][1].previous_angle,v.wheels[0][1].previous_angle);
        // 210C..210F: wheels[1].current_angle
        copy_source_value(v.wheels[target][1].current_angle,v.wheels[0][1].current_angle);
        // 2110..2113: physics.wheels[2].acceleration
        copy_source_value(v.physics[target].wheels[2].acceleration,v.physics[0].wheels[2].acceleration);
        // 2114..2117: physics.wheels[2].speed
        copy_source_value(v.physics[target].wheels[2].speed,v.physics[0].wheels[2].speed);
        // 2118..211B: physics.wheels[2].slip
        copy_source_value(v.physics[target].wheels[2].slip,v.physics[0].wheels[2].slip);
        // 211C..211F: physics.wheels[2].load
        copy_source_value(v.physics[target].wheels[2].load,v.physics[0].wheels[2].load);
        // 2120..2123: physics.wheels[2].reference_load
        copy_source_value(v.physics[target].wheels[2].reference_load,v.physics[0].wheels[2].reference_load);
        // 2124..2127: physics.wheels[2].lateral_speed
        copy_source_value(v.physics[target].wheels[2].lateral_speed,v.physics[0].wheels[2].lateral_speed);
        // 2128..212B: particles.field_1ff8[2]
        copy_source_value(v.particles[target].field_1ff8[2],v.particles[0].field_1ff8[2]);
        // 212C..212F: physics.wheels[2].rolling_force
        copy_source_value(v.physics[target].wheels[2].rolling_force,v.physics[0].wheels[2].rolling_force);
        // 2130..213F: source_uninterpreted.offset_2130
        copy_source_value(v.source_uninterpreted[target].offset_2130,v.source_uninterpreted[0].offset_2130);
        // 2140..2143: physics.wheels[2].grip_usage
        copy_source_value(v.physics[target].wheels[2].grip_usage,v.physics[0].wheels[2].grip_usage);
        // 2144..2147: physics.wheels[2].static_friction
        copy_source_value(v.physics[target].wheels[2].static_friction,v.physics[0].wheels[2].static_friction);
        // 2148..214B: physics.wheels[2].kinetic_friction
        copy_source_value(v.physics[target].wheels[2].kinetic_friction,v.physics[0].wheels[2].kinetic_friction);
        // 214C..215B: presentation.wheel_centers[2]
        copy_source_value(v.presentation[target].wheel_centers[2],v.presentation[0].wheel_centers[2]);
        // 215C..216B: physics.wheels[2].contact_normal
        copy_source_value(v.physics[target].wheels[2].contact_normal,v.physics[0].wheels[2].contact_normal);
        // 216C..217F: source_uninterpreted.offset_216c
        copy_source_value(v.source_uninterpreted[target].offset_216c,v.source_uninterpreted[0].offset_216c);
        // 2180..2183: physics.wheels[2].contact_countdown
        copy_source_value(v.physics[target].wheels[2].contact_countdown,v.physics[0].wheels[2].contact_countdown);
        // 2184..2187: contact.wheels[2].previous_type
        copy_source_value(v.contact[target].wheels[2].previous_type,v.contact[0].wheels[2].previous_type);
        // 2188..218B: contact.wheels[2].type
        copy_source_value(v.contact[target].wheels[2].type,v.contact[0].wheels[2].type);
        // 218C..218F: contact.wheels[2].changed
        copy_source_value(v.contact[target].wheels[2].changed,v.contact[0].wheels[2].changed);
        // 2190..2193: contact.wheels[2].current_load
        copy_source_value(v.contact[target].wheels[2].current_load,v.contact[0].wheels[2].current_load);
        // 2194..2197: physics.wheels[2].surface_grip
        copy_source_value(v.physics[target].wheels[2].surface_grip,v.physics[0].wheels[2].surface_grip);
        // 2198..219B: physics.wheels[2].surface_roughness
        copy_source_value(v.physics[target].wheels[2].surface_roughness,v.physics[0].wheels[2].surface_roughness);
        // 219C..219F: physics.wheels[2].surface_rolling
        copy_source_value(v.physics[target].wheels[2].surface_rolling,v.physics[0].wheels[2].surface_rolling);
        // 21A0..21A3: wheels[2].previous_angle
        copy_source_value(v.wheels[target][2].previous_angle,v.wheels[0][2].previous_angle);
        // 21A4..21A7: wheels[2].current_angle
        copy_source_value(v.wheels[target][2].current_angle,v.wheels[0][2].current_angle);
        // 21A8..21AB: physics.wheels[3].acceleration
        copy_source_value(v.physics[target].wheels[3].acceleration,v.physics[0].wheels[3].acceleration);
        // 21AC..21AF: physics.wheels[3].speed
        copy_source_value(v.physics[target].wheels[3].speed,v.physics[0].wheels[3].speed);
        // 21B0..21B3: physics.wheels[3].slip
        copy_source_value(v.physics[target].wheels[3].slip,v.physics[0].wheels[3].slip);
        // 21B4..21B7: physics.wheels[3].load
        copy_source_value(v.physics[target].wheels[3].load,v.physics[0].wheels[3].load);
        // 21B8..21BB: physics.wheels[3].reference_load
        copy_source_value(v.physics[target].wheels[3].reference_load,v.physics[0].wheels[3].reference_load);
        // 21BC..21BF: physics.wheels[3].lateral_speed
        copy_source_value(v.physics[target].wheels[3].lateral_speed,v.physics[0].wheels[3].lateral_speed);
        // 21C0..21C3: particles.field_1ff8[3]
        copy_source_value(v.particles[target].field_1ff8[3],v.particles[0].field_1ff8[3]);
        // 21C4..21C7: physics.wheels[3].rolling_force
        copy_source_value(v.physics[target].wheels[3].rolling_force,v.physics[0].wheels[3].rolling_force);
        // 21C8..21D7: source_uninterpreted.offset_21c8
        copy_source_value(v.source_uninterpreted[target].offset_21c8,v.source_uninterpreted[0].offset_21c8);
        // 21D8..21DB: physics.wheels[3].grip_usage
        copy_source_value(v.physics[target].wheels[3].grip_usage,v.physics[0].wheels[3].grip_usage);
        // 21DC..21DF: physics.wheels[3].static_friction
        copy_source_value(v.physics[target].wheels[3].static_friction,v.physics[0].wheels[3].static_friction);
        // 21E0..21E3: physics.wheels[3].kinetic_friction
        copy_source_value(v.physics[target].wheels[3].kinetic_friction,v.physics[0].wheels[3].kinetic_friction);
        // 21E4..21F3: presentation.wheel_centers[3]
        copy_source_value(v.presentation[target].wheel_centers[3],v.presentation[0].wheel_centers[3]);
        // 21F4..2203: physics.wheels[3].contact_normal
        copy_source_value(v.physics[target].wheels[3].contact_normal,v.physics[0].wheels[3].contact_normal);
        // 2204..2217: source_uninterpreted.offset_2204
        copy_source_value(v.source_uninterpreted[target].offset_2204,v.source_uninterpreted[0].offset_2204);
        // 2218..221B: physics.wheels[3].contact_countdown
        copy_source_value(v.physics[target].wheels[3].contact_countdown,v.physics[0].wheels[3].contact_countdown);
        // 221C..221F: contact.wheels[3].previous_type
        copy_source_value(v.contact[target].wheels[3].previous_type,v.contact[0].wheels[3].previous_type);
        // 2220..2223: contact.wheels[3].type
        copy_source_value(v.contact[target].wheels[3].type,v.contact[0].wheels[3].type);
        // 2224..2227: contact.wheels[3].changed
        copy_source_value(v.contact[target].wheels[3].changed,v.contact[0].wheels[3].changed);
        // 2228..222B: contact.wheels[3].current_load
        copy_source_value(v.contact[target].wheels[3].current_load,v.contact[0].wheels[3].current_load);
        // 222C..222F: physics.wheels[3].surface_grip
        copy_source_value(v.physics[target].wheels[3].surface_grip,v.physics[0].wheels[3].surface_grip);
        // 2230..2233: physics.wheels[3].surface_roughness
        copy_source_value(v.physics[target].wheels[3].surface_roughness,v.physics[0].wheels[3].surface_roughness);
        // 2234..2237: physics.wheels[3].surface_rolling
        copy_source_value(v.physics[target].wheels[3].surface_rolling,v.physics[0].wheels[3].surface_rolling);
        // 2238..223B: wheels[3].previous_angle
        copy_source_value(v.wheels[target][3].previous_angle,v.wheels[0][3].previous_angle);
        // 223C..223F: wheels[3].current_angle
        copy_source_value(v.wheels[target][3].current_angle,v.wheels[0][3].current_angle);
        // 2240..224F: physics.suspension
        copy_source_value(v.physics[target].suspension,v.physics[0].suspension);
        // 2250..2253: physics.turbo_active
        copy_source_value(v.physics[target].turbo_active,v.physics[0].turbo_active);
        // 2254..2257: physics.turbo_rpm
        copy_source_value(v.physics[target].turbo_rpm,v.physics[0].turbo_rpm);
        // 2258..225B: physics.turbo_force
        copy_source_value(v.physics[target].turbo_force,v.physics[0].turbo_force);
        // 225C..225F: model_effects.phase
        copy_source_value(v.model_effects[target].phase,v.model_effects[0].phase);
        // 2260..2263: physics.launch_effect_level
        copy_source_value(v.physics[target].launch_effect_level,v.physics[0].launch_effect_level);
        // 2264..2267: physics.launch_effect_strength
        copy_source_value(v.physics[target].launch_effect_strength,v.physics[0].launch_effect_strength);
        // 2268..226B: physics.launch_effect_timer
        copy_source_value(v.physics[target].launch_effect_timer,v.physics[0].launch_effect_timer);
        // 226C..226F: model_effects.enabled
        copy_source_value(v.model_effects[target].enabled,v.model_effects[0].enabled);
        // 2270..2273: physics.fuel
        copy_source_value(v.physics[target].fuel,v.physics[0].fuel);
        // 2274..2277: load.current_refuel_rate
        copy_source_value(v.load[target].current_refuel_rate,v.load[0].current_refuel_rate);
        // 2278..227B: race.control_enabled
        copy_source_value(v.race[target].control_enabled,v.race[0].control_enabled);
        // 227C..227F: race.control_kind
        copy_source_value(v.race[target].control_kind,v.race[0].control_kind);
        // 2280..2283: startup.field_2280
        copy_source_value(v.startup[target].field_2280,v.startup[0].field_2280);
        // 2284..2290: source_input.vehicle_profiles[slot]
        for(unsigned byte=0;byte!=12;++byte)copy_source_value(state.source_input.vehicle_profiles[target][byte],state.source_input.vehicle_profiles[0][byte]);
        // DWORD 2290: profile[12], then sparse 2291/2292/2293 below.
        copy_source_value(state.source_input.vehicle_profiles[target][12],state.source_input.vehicle_profiles[0][12]);
        // 2291..2297: source_uninterpreted.offset_2291
        copy_source_value(v.source_uninterpreted[target].offset_2291[0],v.source_uninterpreted[0].offset_2291[0]);
        copy_source_value(v.source_uninterpreted[target].offset_2291[1],v.source_uninterpreted[0].offset_2291[1]);
        copy_source_value(v.source_uninterpreted[target].offset_2291[2],v.source_uninterpreted[0].offset_2291[2]);
        // DWORD 2294 remains in the same sparse owner.
        for(unsigned byte=3;byte!=7;++byte)copy_source_value(v.source_uninterpreted[target].offset_2291[byte],v.source_uninterpreted[0].offset_2291[byte]);
        // 2298..229B: physics.steering_ramp
        copy_source_value(v.physics[target].steering_ramp,v.physics[0].steering_ramp);
        // 229C..229F: physics.brake_ramp
        copy_source_value(v.physics[target].brake_ramp,v.physics[0].brake_ramp);
        // 22A0..22A0: restart.previous_input.throttle
        // DWORD 22A0: four previous-input bytes in restart.
        copy_source_value(v.restart[target].previous_input.throttle,v.restart[0].previous_input.throttle);
        // 22A1..22A1: restart.previous_input.brake
        copy_source_value(v.restart[target].previous_input.brake,v.restart[0].previous_input.brake);
        // 22A2..22A2: restart.previous_input.left
        copy_source_value(v.restart[target].previous_input.left,v.restart[0].previous_input.left);
        // 22A3..22A3: restart.previous_input.right
        copy_source_value(v.restart[target].previous_input.right,v.restart[0].previous_input.right);
        // 22A4..22A4: physics.previous_shift
        // DWORD 22A4: physics shift/stunt, then restart lock/boost.
        copy_source_value(v.physics[target].previous_shift,v.physics[0].previous_shift);
        // 22A5..22A5: physics.previous_stunt
        copy_source_value(v.physics[target].previous_stunt,v.physics[0].previous_stunt);
        // 22A6..22A6: restart.previous_input.rear_lock
        copy_source_value(v.restart[target].previous_input.rear_lock,v.restart[0].previous_input.rear_lock);
        // 22A7..22A7: restart.previous_input.steering_boost
        copy_source_value(v.restart[target].previous_input.steering_boost,v.restart[0].previous_input.steering_boost);
        // 22A8..22A8: restart.previous_input.turbo
        // DWORD 22A8: restart turbo/aux, then current throttle/brake.
        copy_source_value(v.restart[target].previous_input.turbo,v.restart[0].previous_input.turbo);
        // 22A9..22A9: restart.previous_input.auxiliary
        copy_source_value(v.restart[target].previous_input.auxiliary,v.restart[0].previous_input.auxiliary);
        // 22AA..22B3: physics.input
        copy_source_value(v.physics[target].input,v.physics[0].input);
        // 22B4..22C3: physics.control_flags
        copy_source_value(v.physics[target].control_flags,v.physics[0].control_flags);
        // 22C4..22C7: physics.steering_boost
        copy_source_value(v.physics[target].steering_boost,v.physics[0].steering_boost);
        // 22C8..22CB: race.saved_camera_mode
        copy_source_value(v.race[target].saved_camera_mode,v.race[0].saved_camera_mode);
        // 22CC..22DB: camera_settings.orbit_offset
        copy_source_value(v.camera_settings[target].orbit_offset,v.camera_settings[0].orbit_offset);
        // 22DC..22EB: camera_settings.target_offset
        copy_source_value(v.camera_settings[target].target_offset,v.camera_settings[0].target_offset);
        // 22EC..22FB: camera_settings.angles
        copy_source_value(v.camera_settings[target].angles,v.camera_settings[0].angles);
        // 22FC..22FF: camera_settings.distance
        copy_source_value(v.camera_settings[target].distance,v.camera_settings[0].distance);
        // 2300..2303: camera_settings.approach_scale
        copy_source_value(v.camera_settings[target].approach_scale,v.camera_settings[0].approach_scale);
        // 2304..2307: camera_settings.adaptive_distance
        copy_source_value(v.camera_settings[target].adaptive_distance,v.camera_settings[0].adaptive_distance);
        // 2308..2317: physics.auxiliary_displacement
        copy_source_value(v.physics[target].auxiliary_displacement,v.physics[0].auxiliary_displacement);
        // 2318..2327: physics.previous_auxiliary_displacement
        copy_source_value(v.physics[target].previous_auxiliary_displacement,v.physics[0].previous_auxiliary_displacement);
        // 2328..2337: physics.auxiliary_velocity
        copy_source_value(v.physics[target].auxiliary_velocity,v.physics[0].auxiliary_velocity);
        // 2338..233B: audio.horn_handle
        copy_source_value(v.audio[target].horn_handle,v.audio[0].horn_handle);
        // 233C..234B: audio.fields_233c
        copy_source_value(v.audio[target].fields_233c,v.audio[0].fields_233c);
        // 234C..234F: audio.effect_hold
        copy_source_value(v.audio[target].effect_hold,v.audio[0].effect_hold);
        // 2350..2353: audio.field_2350
        copy_source_value(v.audio[target].field_2350,v.audio[0].field_2350);
        // 2354..2357: audio.effect_pending
        copy_source_value(v.audio[target].effect_pending,v.audio[0].effect_pending);
        // 2358..235B: audio.field_2358
        copy_source_value(v.audio[target].field_2358,v.audio[0].field_2358);
        // 235C..235F: audio.effect_strength
        copy_source_value(v.audio[target].effect_strength,v.audio[0].effect_strength);
        // 2360..2363: contact.shock
        copy_source_value(v.contact[target].shock,v.contact[0].shock);
        // 2364..2367: contact.pair_shock
        copy_source_value(v.contact[target].pair_shock,v.contact[0].pair_shock);
        // 2368..236B: contact.effect_2368
        copy_source_value(v.contact[target].effect_2368,v.contact[0].effect_2368);
        // 236C..236F: contact.shock_hold
        copy_source_value(v.contact[target].shock_hold,v.contact[0].shock_hold);
        // 2370..2373: audio.impact_handle
        copy_source_value(v.audio[target].impact_handle,v.audio[0].impact_handle);
        // 2374..2377: audio.previous_wheel_touched
        copy_source_value(v.audio[target].previous_wheel_touched,v.audio[0].previous_wheel_touched);
        // 2378..237B: contact.wheel_touched
        copy_source_value(v.contact[target].wheel_touched,v.contact[0].wheel_touched);
        // 237C..237F: audio.grip_handle
        copy_source_value(v.audio[target].grip_handle,v.audio[0].grip_handle);
        // 2380..2383: audio.scrape_handle
        copy_source_value(v.audio[target].scrape_handle,v.audio[0].scrape_handle);
        // 2384..2387: audio.rolling_handle
        copy_source_value(v.audio[target].rolling_handle,v.audio[0].rolling_handle);
        // 2388..238B: audio.boost_handle
        copy_source_value(v.audio[target].boost_handle,v.audio[0].boost_handle);
        // 238C..238F: audio.idle_handle
        copy_source_value(v.audio[target].idle_handle,v.audio[0].idle_handle);
        // 2390..2393: audio.rev_handle
        copy_source_value(v.audio[target].rev_handle,v.audio[0].rev_handle);
        // 2394..2397: physics.launch_event
        copy_source_value(v.physics[target].launch_event,v.physics[0].launch_event);
        // 2398..239B: physics.launch_event_strength
        copy_source_value(v.physics[target].launch_event_strength,v.physics[0].launch_event_strength);
        // 239C..239F: audio.motion_handle
        copy_source_value(v.audio[target].motion_handle,v.audio[0].motion_handle);
        // 23A0..23A3: physics.gear_changed
        copy_source_value(v.physics[target].gear_changed,v.physics[0].gear_changed);
        // 23A4..23A7: race.race_index
        copy_source_value(v.race[target].race_index,v.race[0].race_index);
        // 23A8..23AB: race.previous_progress
        copy_source_value(v.race[target].previous_progress,v.race[0].previous_progress);
        // 23AC..23AF: race.current_progress
        copy_source_value(v.race[target].current_progress,v.race[0].current_progress);
        // 23B0..23B3: race.progress
        copy_source_value(v.race[target].progress,v.race[0].progress);
        // 23B4..23B7: progression.previous_projection
        copy_source_value(v.progression[target].previous_projection,v.progression[0].previous_projection);
        // 23B8..23BB: race.previous_fraction
        copy_source_value(v.race[target].previous_fraction,v.race[0].previous_fraction);
        // 23BC..23BF: race.lap_index
        copy_source_value(v.race[target].lap_index,v.race[0].lap_index);
        // 23C0..23C3: progression.record_improved
        copy_source_value(v.progression[target].record_improved,v.progression[0].record_improved);
        // 23C4..23C7: race.lap_timer
        copy_source_value(v.race[target].lap_timer,v.race[0].lap_timer);
        // 23C8..23CB: race.split_timer
        copy_source_value(v.race[target].split_timer,v.race[0].split_timer);
        // 23CC..23CF: race.race_timer
        copy_source_value(v.race[target].race_timer,v.race[0].race_timer);
        // 23D0..23D3: race.stunt_score
        copy_source_value(v.race[target].stunt_score,v.race[0].stunt_score);
        // 23D4..23D7: race.best_lap_ticks
        copy_source_value(v.race[target].best_lap_ticks,v.race[0].best_lap_ticks);
        // 23D8..23DB: race.total_ticks
        copy_source_value(v.race[target].total_ticks,v.race[0].total_ticks);
        // 23DC..243B: race.lap_times
        copy_source_value(v.race[target].lap_times,v.race[0].lap_times);
        // 243C..243F: progression.lap_time_24
        copy_source_value(v.progression[target].lap_time_24,v.progression[0].lap_time_24);
        // 2440..24A3: progression.lap_scores
        copy_source_value(v.progression[target].lap_scores,v.progression[0].lap_scores);
        // 24A4..24A7: race.spline_index
        copy_source_value(v.race[target].spline_index,v.race[0].spline_index);
        // 24A8..24AB: race.progress_crossing
        copy_source_value(v.race[target].progress_crossing,v.race[0].progress_crossing);
        // 24AC..24AF: race.place
        copy_source_value(v.race[target].place,v.race[0].place);
        // 24B0..24BF: race.respawn_position
        copy_source_value(v.race[target].respawn_position,v.race[0].respawn_position);
        // 24C0..24CF: race.respawn_heading
        copy_source_value(v.race[target].respawn_heading,v.race[0].respawn_heading);
        // 24D0..24DF: race.route_right
        copy_source_value(v.race[target].route_right,v.race[0].route_right);
        // 24E0..24E3: physics.energy_exempt
        copy_source_value(v.physics[target].energy_exempt,v.physics[0].energy_exempt);
        // 24E4..24E7: race.finish_state
        copy_source_value(v.race[target].finish_state,v.race[0].finish_state);
        // 24E8..24EB: race.stopped
        copy_source_value(v.race[target].stopped,v.race[0].stopped);
        // 24EC..24EF: progression.checkpoint_index
        copy_source_value(v.progression[target].checkpoint_index,v.progression[0].checkpoint_index);
        // 24F0..2517: progression.checkpoint_times
        copy_source_value(v.progression[target].checkpoint_times,v.progression[0].checkpoint_times);
        // 2518..253F: progression.personal_checkpoint_times
        copy_source_value(v.progression[target].personal_checkpoint_times,v.progression[0].personal_checkpoint_times);
        // 2540..2567: progression.record_checkpoint_times
        copy_source_value(v.progression[target].record_checkpoint_times,v.progression[0].record_checkpoint_times);
        // 2568..256B: contact.impact_count.value
        copy_source_value(v.contact[target].impact_count.value,v.contact[0].impact_count.value);
        // 256C..256F: contact.impact_count.capacity
        copy_source_value(v.contact[target].impact_count.capacity,v.contact[0].impact_count.capacity);
        // 2570..2573: physics.energy
        copy_source_value(v.physics[target].energy,v.physics[0].energy);
        // 2574..2577: physics.energy_capacity
        copy_source_value(v.physics[target].energy_capacity,v.physics[0].energy_capacity);
        // 2578..257B: tick.low_energy_phase
        copy_source_value(v.tick[target].low_energy_phase,v.tick[0].low_energy_phase);
        // 257C..257F: contact.accumulated_energy_loss
        copy_source_value(v.contact[target].accumulated_energy_loss,v.contact[0].accumulated_energy_loss);
        // 2580..2583: contact.energy_hold
        copy_source_value(v.contact[target].energy_hold,v.contact[0].energy_hold);
        // 2584..25C3: physics.stunt_statistics
        copy_source_value(v.physics[target].stunt_statistics,v.physics[0].stunt_statistics);
        // 25C4..25DB: contact.pair_counters.current
        copy_source_value(v.contact[target].pair_counters.current,v.contact[0].pair_counters.current);
        // 25DC..25F3: contact.pair_counters.previous
        copy_source_value(v.contact[target].pair_counters.previous,v.contact[0].pair_counters.previous);
        // 25F4..260B: contact.pair_counters.count
        copy_source_value(v.contact[target].pair_counters.count,v.contact[0].pair_counters.count);
        // 260C..260F: physics.score
        copy_source_value(v.physics[target].score,v.physics[0].score);
        // 2610..2613: physics.air_score_rate
        copy_source_value(v.physics[target].air_score_rate,v.physics[0].air_score_rate);
        // 2614..2617: physics.launch_score
        copy_source_value(v.physics[target].launch_score,v.physics[0].launch_score);
        // 2618..261B: physics.effective_mass
        copy_source_value(v.physics[target].effective_mass,v.physics[0].effective_mass);
        // 261C..261F: physics.effective_com_height
        copy_source_value(v.physics[target].effective_com_height,v.physics[0].effective_com_height);
        // 2620..2623: restart.mode_2620
        copy_source_value(v.restart[target].mode_2620,v.restart[0].mode_2620);
        // 2624..2627: contact.com_reset_ticks
        copy_source_value(v.contact[target].com_reset_ticks,v.contact[0].com_reset_ticks);
        // 2628..262B: contact.com_2628
        copy_source_value(v.contact[target].com_2628,v.contact[0].com_2628);
        // 262C..262F: contact.com_262c
        copy_source_value(v.contact[target].com_262c,v.contact[0].com_262c);
        // 2630..2633: restart.mode_2630
        copy_source_value(v.restart[target].mode_2630,v.restart[0].mode_2630);
        // 2634..2637: physics.performance_multiplier
        copy_source_value(v.physics[target].performance_multiplier,v.physics[0].performance_multiplier);
        // 2638..263B: tick.performance_gap
        copy_source_value(v.tick[target].performance_gap,v.tick[0].performance_gap);
        // 263C..263F: source_uninterpreted.offset_263c
        copy_source_value(v.source_uninterpreted[target].offset_263c,v.source_uninterpreted[0].offset_263c);
        // 2640..2643: physics.upgrade_active
        copy_source_value(v.physics[target].upgrade_active,v.physics[0].upgrade_active);
        // 2644..2647: race.route_indices[0]
        copy_source_value(v.race[target].route_indices[0],v.race[0].route_indices[0]);
        // 2648..264B: race.route_fractions[0]
        copy_source_value(v.race[target].route_fractions[0],v.race[0].route_fractions[0]);
        // 264C..264F: race.route_indices[1]
        copy_source_value(v.race[target].route_indices[1],v.race[0].route_indices[1]);
        // 2650..2653: race.route_fractions[1]
        copy_source_value(v.race[target].route_fractions[1],v.race[0].route_fractions[1]);
        // 2654..2657: race.route_indices[2]
        copy_source_value(v.race[target].route_indices[2],v.race[0].route_indices[2]);
        // 2658..265B: race.route_fractions[2]
        copy_source_value(v.race[target].route_fractions[2],v.race[0].route_fractions[2]);
        // 265C..265F: route_assist.blend
        copy_source_value(v.route_assist[target].blend,v.route_assist[0].blend);
        // 2660..2663: physics.upgrade_condition
        copy_source_value(v.physics[target].upgrade_condition,v.physics[0].upgrade_condition);
        // 2664..2667: ai.reverse_ticks
        copy_source_value(v.ai[target].reverse_ticks,v.ai[0].reverse_ticks);
        // 2668..266B: ai.bend
        copy_source_value(v.ai[target].bend,v.ai[0].bend);
        // 266C..266F: ai.lateral_fraction
        copy_source_value(v.ai[target].lateral_fraction,v.ai[0].lateral_fraction);
        // 2670..2673: contact.pair_effect_ticks
        copy_source_value(v.contact[target].pair_effect_ticks,v.contact[0].pair_effect_ticks);
        // 2674..2677: ai.counter2674
        copy_source_value(v.ai[target].counter2674,v.ai[0].counter2674);
        // 2678..267B: physics.stunt_meter
        copy_source_value(v.physics[target].stunt_meter,v.physics[0].stunt_meter);
        // 267C..267F: ai_stunts.input_kind
        copy_source_value(v.ai_stunts[target].input_kind,v.ai_stunts[0].input_kind);
        // 2680..2683: ai_stunts.grade
        copy_source_value(v.ai_stunts[target].grade,v.ai_stunts[0].grade);
        // 2684..2687: ai_stunts.planned_route_distance
        copy_source_value(v.ai_stunts[target].planned_route_distance,v.ai_stunts[0].planned_route_distance);
        // 2688..268B: ai.passing_target
        copy_source_value(v.ai[target].passing_target,v.ai[0].passing_target);
        // 268C..268F: ai.passing_ticks
        copy_source_value(v.ai[target].passing_ticks,v.ai[0].passing_ticks);
        // 2690..2693: ai.passing_offset
        copy_source_value(v.ai[target].passing_offset,v.ai[0].passing_offset);
        // 2694..2697: ai.counter2694
        copy_source_value(v.ai[target].counter2694,v.ai[0].counter2694);
        // 2698..269B: ai.turbo_cooldown
        copy_source_value(v.ai[target].turbo_cooldown,v.ai[0].turbo_cooldown);
        // 269C..269F: ai.turbo_rest
        copy_source_value(v.ai[target].turbo_rest,v.ai[0].turbo_rest);
        // 26A0..26A3: ai.following_ticks
        copy_source_value(v.ai[target].following_ticks,v.ai[0].following_ticks);
        // 26A4..26A7: ai.steering_ramp_ticks
        copy_source_value(v.ai[target].steering_ramp_ticks,v.ai[0].steering_ramp_ticks);
        // 26A8..26AB: race.timing26a8
        copy_source_value(v.race[target].timing26a8,v.race[0].timing26a8);
        // 26AC..26AF: ai.start_throttle_ticks
        copy_source_value(v.ai[target].start_throttle_ticks,v.ai[0].start_throttle_ticks);
        // 26B0..26B3: models.model
        copy_source_value(v.models[target].model,v.models[0].model);
        // 26B4..26B7: models.shadow
        copy_source_value(v.models[target].shadow,v.models[0].shadow);
        // 26B8..26C7: models.position
        copy_source_value(v.models[target].position,v.models[0].position);
        // 26C8..26D7: models.scale
        copy_source_value(v.models[target].scale,v.models[0].scale);
        // 26D8..26E7: models.target
        copy_source_value(v.models[target].target,v.models[0].target);
        // 26E8..26F7: models.up
        copy_source_value(v.models[target].up,v.models[0].up);
        // 26F8..2707: models.template_tail
        copy_source_value(v.models[target].template_tail,v.models[0].template_tail);
        // 2708..270B: models.field_2708
        copy_source_value(v.models[target].field_2708,v.models[0].field_2708);
        // 270C..274B: models.body_rotation
        copy_source_value(v.models[target].body_rotation,v.models[0].body_rotation);
        // 274C..278B: wheels[0].rotation
        copy_source_value(v.wheels[target][0].rotation,v.wheels[0][0].rotation);
        // 278C..27CB: wheels[1].rotation
        copy_source_value(v.wheels[target][1].rotation,v.wheels[0][1].rotation);
        // 27CC..280B: wheels[2].rotation
        copy_source_value(v.wheels[target][2].rotation,v.wheels[0][2].rotation);
        // 280C..284B: wheels[3].rotation
        copy_source_value(v.wheels[target][3].rotation,v.wheels[0][3].rotation);
        // 284C..285B: physics.front_axle_position
        copy_source_value(v.physics[target].front_axle_position,v.physics[0].front_axle_position);
        // 285C..286B: physics.rear_axle_position
        copy_source_value(v.physics[target].rear_axle_position,v.physics[0].rear_axle_position);
        // 286C..287B: physics.front_axle_velocity
        copy_source_value(v.physics[target].front_axle_velocity,v.physics[0].front_axle_velocity);
        // 287C..288B: physics.rear_axle_velocity
        copy_source_value(v.physics[target].rear_axle_velocity,v.physics[0].rear_axle_velocity);
        // 288C..288F: physics.body_heave
        copy_source_value(v.physics[target].body_heave,v.physics[0].body_heave);
        // 2890..2893: physics.body_pitch
        copy_source_value(v.physics[target].body_pitch,v.physics[0].body_pitch);
        // 2894..2897: physics.body_roll
        copy_source_value(v.physics[target].body_roll,v.physics[0].body_roll);
        // 2898..289B: physics.average_load
        copy_source_value(v.physics[target].average_load,v.physics[0].average_load);
        // 289C..289F: physics.average_grip
        copy_source_value(v.physics[target].average_grip,v.physics[0].average_grip);
        // 28A0..28A3: trail_inputs.field_28a0
        copy_source_value(v.trail_inputs[target].field_28a0,v.trail_inputs[0].field_28a0);
        // 28A4..28A7: model_effects.cached_brake
        copy_source_value(v.model_effects[target].cached_brake,v.model_effects[0].cached_brake);
        // 28A8..28AB: physics.brake_signal
        copy_source_value(v.physics[target].brake_signal,v.physics[0].brake_signal);
        // 28AC..28AF: source_uninterpreted.offset_28ac
        copy_source_value(v.source_uninterpreted[target].offset_28ac,v.source_uninterpreted[0].offset_28ac);
        // 28B0..28B3: initialization_extras.field_28b0
        copy_source_value(v.initialization_extras[target].field_28b0,v.initialization_extras[0].field_28b0);
        // 28B4..28BB: model_effects.glow_phases
        copy_source_value(v.model_effects[target].glow_phases,v.model_effects[0].glow_phases);
        // 28BC..28BF: trail_inputs.pair_b_available[0]
        copy_source_value(v.trail_inputs[target].pair_b_available[0],v.trail_inputs[0].pair_b_available[0]);
        // 28C0..28CF: trail_inputs.pair_b[0]
        copy_source_value(v.trail_inputs[target].pair_b[0],v.trail_inputs[0].pair_b[0]);
        // 28D0..2ACF: trails.pair_b[0]
        copy_source_value(v.trails[target].pair_b[0],v.trails[0].pair_b[0]);
        // 2AD0..2AD3: trails.cursor_b[0]
        copy_source_value(v.trails[target].cursor_b[0],v.trails[0].cursor_b[0]);
        // 2AD4..2AD7: physics.camera_effects.values[6]
        copy_source_value(v.physics[target].camera_effects.values[6],v.physics[0].camera_effects.values[6]);
        // 2AD8..2ADB: trail_inputs.pair_b_available[1]
        copy_source_value(v.trail_inputs[target].pair_b_available[1],v.trail_inputs[0].pair_b_available[1]);
        // 2ADC..2AEB: trail_inputs.pair_b[1]
        copy_source_value(v.trail_inputs[target].pair_b[1],v.trail_inputs[0].pair_b[1]);
        // 2AEC..2CEB: trails.pair_b[1]
        copy_source_value(v.trails[target].pair_b[1],v.trails[0].pair_b[1]);
        // 2CEC..2CEF: trails.cursor_b[1]
        copy_source_value(v.trails[target].cursor_b[1],v.trails[0].cursor_b[1]);
        // 2CF0..2CF3: physics.camera_effects.values[7]
        copy_source_value(v.physics[target].camera_effects.values[7],v.physics[0].camera_effects.values[7]);
        // 2CF4..2CF7: physics.wheels[0].braking_signal
        copy_source_value(v.physics[target].wheels[0].braking_signal,v.physics[0].wheels[0].braking_signal);
        // 2CF8..2CFB: physics.wheels[1].braking_signal
        copy_source_value(v.physics[target].wheels[1].braking_signal,v.physics[0].wheels[1].braking_signal);
        // 2CFC..2CFF: physics.wheels[2].braking_signal
        copy_source_value(v.physics[target].wheels[2].braking_signal,v.physics[0].wheels[2].braking_signal);
        // 2D00..2D03: physics.wheels[3].braking_signal
        copy_source_value(v.physics[target].wheels[3].braking_signal,v.physics[0].wheels[3].braking_signal);
        // 2D04..2D13: trail_inputs.pair_a[0]
        copy_source_value(v.trail_inputs[target].pair_a[0],v.trail_inputs[0].pair_a[0]);
        // 2D14..2F13: trails.pair_a[0]
        copy_source_value(v.trails[target].pair_a[0],v.trails[0].pair_a[0]);
        // 2F14..2F17: trails.cursor_a[0]
        copy_source_value(v.trails[target].cursor_a[0],v.trails[0].cursor_a[0]);
        // 2F18..2F1B: physics.camera_effects.values[4]
        copy_source_value(v.physics[target].camera_effects.values[4],v.physics[0].camera_effects.values[4]);
        // 2F1C..2F2B: trail_inputs.pair_a[1]
        copy_source_value(v.trail_inputs[target].pair_a[1],v.trail_inputs[0].pair_a[1]);
        // 2F2C..312B: trails.pair_a[1]
        copy_source_value(v.trails[target].pair_a[1],v.trails[0].pair_a[1]);
        // 312C..312F: trails.cursor_a[1]
        copy_source_value(v.trails[target].cursor_a[1],v.trails[0].cursor_a[1]);
        // 3130..3133: physics.camera_effects.values[5]
        copy_source_value(v.physics[target].camera_effects.values[5],v.physics[0].camera_effects.values[5]);
        // 3134..3137: presentation.field_3134
        copy_source_value(v.presentation[target].field_3134,v.presentation[0].field_3134);
        // 3138..3147: anchors.position
        copy_source_value(v.anchors[target].position,v.anchors[0].position);
        // 3148..3157: anchors.forward
        copy_source_value(v.anchors[target].forward,v.anchors[0].forward);
        // 3158..315B: anchors.extent
        copy_source_value(v.anchors[target].extent,v.anchors[0].extent);
        // 315C..327B: segments.items
        copy_source_value(v.segments[target].items,v.segments[0].items);
        // 327C..328B: rail.effect_position
        copy_source_value(v.rail[target].effect_position,v.rail[0].effect_position);
        // 328C..328F: anchors.effect_available[0]
        copy_source_value(v.anchors[target].effect_available[0],v.anchors[0].effect_available[0]);
        // 3290..329F: anchors.effect_position[0]
        copy_source_value(v.anchors[target].effect_position[0],v.anchors[0].effect_position[0]);
        // 32A0..32AF: anchors.effect_base_scale[0]
        copy_source_value(v.anchors[target].effect_base_scale[0],v.anchors[0].effect_base_scale[0]);
        // 32B0..32BF: model_effects.current_scale[0]
        copy_source_value(v.model_effects[target].current_scale[0],v.model_effects[0].current_scale[0]);
        // 32C0..33BF: model_effects.trails[0]
        copy_source_value(v.model_effects[target].trails[0],v.model_effects[0].trails[0]);
        // 33C0..33C3: model_effects.cursor[0]
        copy_source_value(v.model_effects[target].cursor[0],v.model_effects[0].cursor[0]);
        // 33C4..33C7: physics.camera_effects.values[0]
        copy_source_value(v.physics[target].camera_effects.values[0],v.physics[0].camera_effects.values[0]);
        // 33C8..33CB: presentation.field_33c8
        copy_source_value(v.presentation[target].field_33c8,v.presentation[0].field_33c8);
        // 33CC..33CF: anchors.effect_available[1]
        copy_source_value(v.anchors[target].effect_available[1],v.anchors[0].effect_available[1]);
        // 33D0..33DF: anchors.effect_position[1]
        copy_source_value(v.anchors[target].effect_position[1],v.anchors[0].effect_position[1]);
        // 33E0..33EF: anchors.effect_base_scale[1]
        copy_source_value(v.anchors[target].effect_base_scale[1],v.anchors[0].effect_base_scale[1]);
        // 33F0..33FF: model_effects.current_scale[1]
        copy_source_value(v.model_effects[target].current_scale[1],v.model_effects[0].current_scale[1]);
        // 3400..34FF: model_effects.trails[1]
        copy_source_value(v.model_effects[target].trails[1],v.model_effects[0].trails[1]);
        // 3500..3503: model_effects.cursor[1]
        copy_source_value(v.model_effects[target].cursor[1],v.model_effects[0].cursor[1]);
        // 3504..3507: physics.camera_effects.values[1]
        copy_source_value(v.physics[target].camera_effects.values[1],v.physics[0].camera_effects.values[1]);
        // 3508..350B: presentation.field_3508
        copy_source_value(v.presentation[target].field_3508,v.presentation[0].field_3508);
        // 350C..351B: source_uninterpreted.offset_350c
        copy_source_value(v.source_uninterpreted[target].offset_350c,v.source_uninterpreted[0].offset_350c);
        // 351C..391B: trails.speed
        copy_source_value(v.trails[target].speed,v.trails[0].speed);
        // 391C..391F: physics.camera_effects.values[2]
        copy_source_value(v.physics[target].camera_effects.values[2],v.physics[0].camera_effects.values[2]);
        // 3920..3923: physics.camera_effects.values[3]
        copy_source_value(v.physics[target].camera_effects.values[3],v.physics[0].camera_effects.values[3]);
        // 3924..3927: presentation.field_3924
        copy_source_value(v.presentation[target].field_3924,v.presentation[0].field_3924);
        // 3928..392B: presentation.field_3928
        copy_source_value(v.presentation[target].field_3928,v.presentation[0].field_3928);
        // 392C..392F: shadows.factor_392c
        copy_source_value(v.shadows[target].factor_392c,v.shadows[0].factor_392c);
        // 3930..3933: shadows.factor_3930
        copy_source_value(v.shadows[target].factor_3930,v.shadows[0].factor_3930);
        // 3934..3943: shadows.position
        copy_source_value(v.shadows[target].position,v.shadows[0].position);
        // 3944..3953: shadows.normal
        copy_source_value(v.shadows[target].normal,v.shadows[0].normal);
        // 3954..3963: shadows.forward
        copy_source_value(v.shadows[target].forward,v.shadows[0].forward);
        // 3964..6DA3. Each wheel has three strip words, an optional
        // corner reference and 64 segments. Copy values in retail order.
        // Leave the native padding and the rest of the vehicle alone.
        static_assert(sizeof(VehicleSkidSegment) == 0x34);
        for (unsigned wheel = 0; wheel < 4; ++wheel)
        {
            auto &strip = v.strips[target].items[wheel];
            const auto &source = v.strips[0].items[wheel];
            strip.field_00 = source.field_00;
            strip.field_04 = source.field_04;
            strip.field_08 = source.field_08;
            auto &ring = v.skid_rings[target].items[wheel];
            const auto &initial = v.skid_rings[0].items[wheel];
            ring.last_corner = initial.last_corner;
            ring.segments = initial.segments;
        }
        // 6DA4..6DB3: physics.stunt.phase_indices
        copy_source_value(v.physics[target].stunt.phase_indices,v.physics[0].stunt.phase_indices);
        // 6DB4..71C3: physics.stunt.history_and_balance
        copy_source_value(v.physics[target].stunt.history_and_balance,v.physics[0].stunt.history_and_balance);
        // 71C4..71C7: physics.stunt.flip_phase
        copy_source_value(v.physics[target].stunt.flip_phase,v.physics[0].stunt.flip_phase);
        // 71C8..71CB: physics.stunt.flip_timer
        copy_source_value(v.physics[target].stunt.flip_timer,v.physics[0].stunt.flip_timer);
        // 71CC..71DB: physics.stunt.flip_up
        copy_source_value(v.physics[target].stunt.flip_up,v.physics[0].stunt.flip_up);
        // 71DC..71DF: physics.stunt.drift_ticks
        copy_source_value(v.physics[target].stunt.drift_ticks,v.physics[0].stunt.drift_ticks);
        // 71E0..71E3: physics.stunt.slipstream_ticks
        copy_source_value(v.physics[target].stunt.slipstream_ticks,v.physics[0].stunt.slipstream_ticks);
        // 71E4..71E7: physics.stunt.roof_ticks
        copy_source_value(v.physics[target].stunt.roof_ticks,v.physics[0].stunt.roof_ticks);
        // 71E8..71EB: physics.stunt.inversion_timer
        copy_source_value(v.physics[target].stunt.inversion_timer,v.physics[0].stunt.inversion_timer);
        // 71EC..71EF: physics.contact_counter
        copy_source_value(v.physics[target].contact_counter,v.physics[0].contact_counter);
        // 71F0..71F3: physics.stunt.active
        copy_source_value(v.physics[target].stunt.active,v.physics[0].stunt.active);
        // 71F4..71F7: physics.stunt.previous_active
        copy_source_value(v.physics[target].stunt.previous_active,v.physics[0].stunt.previous_active);
        // 71F8..71FB: physics.stunt.previous_contact_counter
        copy_source_value(v.physics[target].stunt.previous_contact_counter,v.physics[0].stunt.previous_contact_counter);
        // 71FC..71FF: physics.airborne_ticks
        copy_source_value(v.physics[target].airborne_ticks,v.physics[0].airborne_ticks);
        // 7200..7203: air.completed_airtime
        copy_source_value(v.air[target].completed_airtime,v.air[0].completed_airtime);
        // 7204..7213: physics.stunt.accumulated_angles
        copy_source_value(v.physics[target].stunt.accumulated_angles,v.physics[0].stunt.accumulated_angles);
        // 7214..7223: physics.stunt.angular_velocity
        copy_source_value(v.physics[target].stunt.angular_velocity,v.physics[0].stunt.angular_velocity);
        // 7224..7233: physics.stunt.angular_acceleration
        copy_source_value(v.physics[target].stunt.angular_acceleration,v.physics[0].stunt.angular_acceleration);
        // 7234..7237: physics.stunt.launch_tick
        copy_source_value(v.physics[target].stunt.launch_tick,v.physics[0].stunt.launch_tick);
        // 7238..723B: physics.stunt.launch_height
        copy_source_value(v.physics[target].stunt.launch_height,v.physics[0].stunt.launch_height);
        // 723C..723F: physics.stunt.maximum_height
        copy_source_value(v.physics[target].stunt.maximum_height,v.physics[0].stunt.maximum_height);
        // 7240..7243: physics.stunt.height_level
        copy_source_value(v.physics[target].stunt.height_level,v.physics[0].stunt.height_level);
        // 7244..7247: physics.stunt.launch_state
        copy_source_value(v.physics[target].stunt.launch_state,v.physics[0].stunt.launch_state);
        // 7248..724B: physics.stunt.landing_pending
        copy_source_value(v.physics[target].stunt.landing_pending,v.physics[0].stunt.landing_pending);
        // 724C..724F: physics.stunt.landing_counter
        copy_source_value(v.physics[target].stunt.landing_counter,v.physics[0].stunt.landing_counter);
        // 7250..7253: physics.stunt.landing_hold
        copy_source_value(v.physics[target].stunt.landing_hold,v.physics[0].stunt.landing_hold);
        // 7254..7257: physics.stunt.score_hold
        copy_source_value(v.physics[target].stunt.score_hold,v.physics[0].stunt.score_hold);
        // 7258..725B: physics.stunt.chain_count
        copy_source_value(v.physics[target].stunt.chain_count,v.physics[0].stunt.chain_count);
        // 725C..725F: physics.stunt.displayed_chain_count
        copy_source_value(v.physics[target].stunt.displayed_chain_count,v.physics[0].stunt.displayed_chain_count);
        // 7260..7263: physics.stunt.chain_decay_active
        copy_source_value(v.physics[target].stunt.chain_decay_active,v.physics[0].stunt.chain_decay_active);
        // 7264..7267: physics.stunt.chain_decay_timer
        copy_source_value(v.physics[target].stunt.chain_decay_timer,v.physics[0].stunt.chain_decay_timer);
        // 7268..726B: race.recording
        copy_source_value(v.race[target].recording,v.race[0].recording);
        // 726C..726F: contact.surface.object_mode
        if(v.contact[0].surface.object_mode)
            throw SourceRaceLifecycleBoundary(0x413744,0,"clone reached source726C without a retained external object identity");
        v.contact[target].surface.object_mode.reset();
        // 7270..727F: contact.body.position
        copy_source_value(v.contact[target].body.position,v.contact[0].body.position);
        // 7280..728F: contact.body.previous_position
        copy_source_value(v.contact[target].body.previous_position,v.contact[0].body.previous_position);
        // 7290..729F: source_uninterpreted.offset_7290
        copy_source_value(v.source_uninterpreted[target].offset_7290,v.source_uninterpreted[0].offset_7290);
        // 72A0..72AF: contact.body.velocity
        copy_source_value(v.contact[target].body.velocity,v.contact[0].body.velocity);
        // 72B0..72B3: contact.body.mass
        copy_source_value(v.contact[target].body.mass,v.contact[0].body.mass);
        // 72B4..72B7: contact.rig.bounding_radius
        copy_source_value(v.contact[target].rig.bounding_radius,v.contact[0].rig.bounding_radius);
        // 72B8..72F7: contact.body.orientation
        copy_source_value(v.contact[target].body.orientation,v.contact[0].body.orientation);
        // 72F8..7337: contact.body.incremental
        copy_source_value(v.contact[target].body.incremental,v.contact[0].body.incremental);
        // 7338..7377: contact.matrix_7338
        copy_source_value(v.contact[target].matrix_7338,v.contact[0].matrix_7338);
        // 7378..737B: source_uninterpreted.offset_7378
        copy_source_value(v.source_uninterpreted[target].offset_7378,v.source_uninterpreted[0].offset_7378);
        // 737C..73AB: contact.orientation_snapshot[0..11]
        // Only 12 source lanes; host matrix lanes 12..15 are retained.
        for(unsigned lane=0;lane!=12;++lane)copy_source_value(v.contact[target].orientation_snapshot[lane],v.contact[0].orientation_snapshot[lane]);
        // 73AC..73AF: contact.rig.count
        copy_source_value(v.contact[target].rig.count,v.contact[0].rig.count);
        // 73B0..73B3: contact.rig.origin_y_offset
        copy_source_value(v.contact[target].rig.origin_y_offset,v.contact[0].rig.origin_y_offset);
        // 73B4..73C3: contact.rig.probes[0].local
        copy_source_value(v.contact[target].rig.probes[0].local,v.contact[0].rig.probes[0].local);
        // 73C4..73D3: contact.rig.probes[0].current
        copy_source_value(v.contact[target].rig.probes[0].current,v.contact[0].rig.probes[0].current);
        // 73D4..73E3: contact.rig.probes[0].previous
        copy_source_value(v.contact[target].rig.probes[0].previous,v.contact[0].rig.probes[0].previous);
        // 73E4..73F3: contact.rig.probes[0].velocity
        copy_source_value(v.contact[target].rig.probes[0].velocity,v.contact[0].rig.probes[0].velocity);
        // 73F4..73F7: contact.rig.probes[0].contact_iterations
        copy_source_value(v.contact[target].rig.probes[0].contact_iterations,v.contact[0].rig.probes[0].contact_iterations);
        // 73F8..73FB: contact.rig.probes[0].mass_fraction
        copy_source_value(v.contact[target].rig.probes[0].mass_fraction,v.contact[0].rig.probes[0].mass_fraction);
        // 73FC..73FF: contact.rig.probes[0].radius
        copy_source_value(v.contact[target].rig.probes[0].radius,v.contact[0].rig.probes[0].radius);
        // 7400..740F: contact.rig.probes[1].local
        copy_source_value(v.contact[target].rig.probes[1].local,v.contact[0].rig.probes[1].local);
        // 7410..741F: contact.rig.probes[1].current
        copy_source_value(v.contact[target].rig.probes[1].current,v.contact[0].rig.probes[1].current);
        // 7420..742F: contact.rig.probes[1].previous
        copy_source_value(v.contact[target].rig.probes[1].previous,v.contact[0].rig.probes[1].previous);
        // 7430..743F: contact.rig.probes[1].velocity
        copy_source_value(v.contact[target].rig.probes[1].velocity,v.contact[0].rig.probes[1].velocity);
        // 7440..7443: contact.rig.probes[1].contact_iterations
        copy_source_value(v.contact[target].rig.probes[1].contact_iterations,v.contact[0].rig.probes[1].contact_iterations);
        // 7444..7447: contact.rig.probes[1].mass_fraction
        copy_source_value(v.contact[target].rig.probes[1].mass_fraction,v.contact[0].rig.probes[1].mass_fraction);
        // 7448..744B: contact.rig.probes[1].radius
        copy_source_value(v.contact[target].rig.probes[1].radius,v.contact[0].rig.probes[1].radius);
        // 744C..745B: contact.rig.probes[2].local
        copy_source_value(v.contact[target].rig.probes[2].local,v.contact[0].rig.probes[2].local);
        // 745C..746B: contact.rig.probes[2].current
        copy_source_value(v.contact[target].rig.probes[2].current,v.contact[0].rig.probes[2].current);
        // 746C..747B: contact.rig.probes[2].previous
        copy_source_value(v.contact[target].rig.probes[2].previous,v.contact[0].rig.probes[2].previous);
        // 747C..748B: contact.rig.probes[2].velocity
        copy_source_value(v.contact[target].rig.probes[2].velocity,v.contact[0].rig.probes[2].velocity);
        // 748C..748F: contact.rig.probes[2].contact_iterations
        copy_source_value(v.contact[target].rig.probes[2].contact_iterations,v.contact[0].rig.probes[2].contact_iterations);
        // 7490..7493: contact.rig.probes[2].mass_fraction
        copy_source_value(v.contact[target].rig.probes[2].mass_fraction,v.contact[0].rig.probes[2].mass_fraction);
        // 7494..7497: contact.rig.probes[2].radius
        copy_source_value(v.contact[target].rig.probes[2].radius,v.contact[0].rig.probes[2].radius);
        // 7498..74A7: contact.rig.probes[3].local
        copy_source_value(v.contact[target].rig.probes[3].local,v.contact[0].rig.probes[3].local);
        // 74A8..74B7: contact.rig.probes[3].current
        copy_source_value(v.contact[target].rig.probes[3].current,v.contact[0].rig.probes[3].current);
        // 74B8..74C7: contact.rig.probes[3].previous
        copy_source_value(v.contact[target].rig.probes[3].previous,v.contact[0].rig.probes[3].previous);
        // 74C8..74D7: contact.rig.probes[3].velocity
        copy_source_value(v.contact[target].rig.probes[3].velocity,v.contact[0].rig.probes[3].velocity);
        // 74D8..74DB: contact.rig.probes[3].contact_iterations
        copy_source_value(v.contact[target].rig.probes[3].contact_iterations,v.contact[0].rig.probes[3].contact_iterations);
        // 74DC..74DF: contact.rig.probes[3].mass_fraction
        copy_source_value(v.contact[target].rig.probes[3].mass_fraction,v.contact[0].rig.probes[3].mass_fraction);
        // 74E0..74E3: contact.rig.probes[3].radius
        copy_source_value(v.contact[target].rig.probes[3].radius,v.contact[0].rig.probes[3].radius);
        // 74E4..74F3: contact.rig.probes[4].local
        copy_source_value(v.contact[target].rig.probes[4].local,v.contact[0].rig.probes[4].local);
        // 74F4..7503: contact.rig.probes[4].current
        copy_source_value(v.contact[target].rig.probes[4].current,v.contact[0].rig.probes[4].current);
        // 7504..7513: contact.rig.probes[4].previous
        copy_source_value(v.contact[target].rig.probes[4].previous,v.contact[0].rig.probes[4].previous);
        // 7514..7523: contact.rig.probes[4].velocity
        copy_source_value(v.contact[target].rig.probes[4].velocity,v.contact[0].rig.probes[4].velocity);
        // 7524..7527: contact.rig.probes[4].contact_iterations
        copy_source_value(v.contact[target].rig.probes[4].contact_iterations,v.contact[0].rig.probes[4].contact_iterations);
        // 7528..752B: contact.rig.probes[4].mass_fraction
        copy_source_value(v.contact[target].rig.probes[4].mass_fraction,v.contact[0].rig.probes[4].mass_fraction);
        // 752C..752F: contact.rig.probes[4].radius
        copy_source_value(v.contact[target].rig.probes[4].radius,v.contact[0].rig.probes[4].radius);
        // 7530..753F: contact.rig.probes[5].local
        copy_source_value(v.contact[target].rig.probes[5].local,v.contact[0].rig.probes[5].local);
        // 7540..754F: contact.rig.probes[5].current
        copy_source_value(v.contact[target].rig.probes[5].current,v.contact[0].rig.probes[5].current);
        // 7550..755F: contact.rig.probes[5].previous
        copy_source_value(v.contact[target].rig.probes[5].previous,v.contact[0].rig.probes[5].previous);
        // 7560..756F: contact.rig.probes[5].velocity
        copy_source_value(v.contact[target].rig.probes[5].velocity,v.contact[0].rig.probes[5].velocity);
        // 7570..7573: contact.rig.probes[5].contact_iterations
        copy_source_value(v.contact[target].rig.probes[5].contact_iterations,v.contact[0].rig.probes[5].contact_iterations);
        // 7574..7577: contact.rig.probes[5].mass_fraction
        copy_source_value(v.contact[target].rig.probes[5].mass_fraction,v.contact[0].rig.probes[5].mass_fraction);
        // 7578..757B: contact.rig.probes[5].radius
        copy_source_value(v.contact[target].rig.probes[5].radius,v.contact[0].rig.probes[5].radius);
        // 757C..7613: source_uninterpreted.offset_757c
        copy_source_value(v.source_uninterpreted[target].offset_757c,v.source_uninterpreted[0].offset_757c);
        // 7614..7617: presentation.idle_hold
        copy_source_value(v.presentation[target].idle_hold,v.presentation[0].idle_hold);
        // 7618..761B: presentation.idle_interval
        copy_source_value(v.presentation[target].idle_interval,v.presentation[0].idle_interval);
        // 761C..761F: particles.field_761c
        copy_source_value(v.particles[target].field_761c,v.particles[0].field_761c);
        // 7620..7623: particles.field_7620
        copy_source_value(v.particles[target].field_7620,v.particles[0].field_7620);
        // 7624..7627: source_uninterpreted.offset_7624
        copy_source_value(v.source_uninterpreted[target].offset_7624,v.source_uninterpreted[0].offset_7624);
        // 7628..762B: particles.field_7628
        copy_source_value(v.particles[target].field_7628,v.particles[0].field_7628);
        // 762C..762F: physics.mass_override
        copy_source_value(v.physics[target].mass_override,v.physics[0].mass_override);
        // 7630..7633: contact.surface.saved_controller_mode
        copy_source_value(v.contact[target].surface.saved_controller_mode,v.contact[0].surface.saved_controller_mode);
        // 7634..7637: race.opposing_direction_ticks
        copy_source_value(v.race[target].opposing_direction_ticks,v.race[0].opposing_direction_ticks);
        // 7638..763B: race.unsafe_contact_ticks
        copy_source_value(v.race[target].unsafe_contact_ticks,v.race[0].unsafe_contact_ticks);
        // 763C..763F: race.respawn_requested
        copy_source_value(v.race[target].respawn_requested,v.race[0].respawn_requested);
        // 7640..7643: race.collision_hold
        copy_source_value(v.race[target].collision_hold,v.race[0].collision_hold);
        // 7644..7647: race.input_hold
        copy_source_value(v.race[target].input_hold,v.race[0].input_hold);
        // 7648..764B: physics.special_mode
        copy_source_value(v.physics[target].special_mode,v.physics[0].special_mode);
        // 764C..764F: contact.surface.special_ticks
        copy_source_value(v.contact[target].surface.special_ticks,v.contact[0].surface.special_ticks);
        // 7650..7653: rail.progress
        copy_source_value(v.rail[target].progress,v.rail[0].progress);
        // 7654..7657: contact.surface.saved_2278
        copy_source_value(v.contact[target].surface.saved_2278,v.contact[0].surface.saved_2278);
        // 7658..7663: contact.surface.special_accumulator
        copy_source_value(v.contact[target].surface.special_accumulator,v.contact[0].surface.special_accumulator);
        // 7664..766F: rail.projected_position
        copy_source_value(v.rail[target].projected_position,v.rail[0].projected_position);
        // 7670..7673: source_uninterpreted.offset_7670
        copy_source_value(v.source_uninterpreted[target].offset_7670,v.source_uninterpreted[0].offset_7670);
        // 7674..7677: contact.surface.saved_24a4
        copy_source_value(v.contact[target].surface.saved_24a4,v.contact[0].surface.saved_24a4);
        // 7678..767B: race.event7678
        copy_source_value(v.race[target].event7678,v.race[0].event7678);
        // 767C..767F: race.automatic_drive
        copy_source_value(v.race[target].automatic_drive,v.race[0].automatic_drive);
        // 7680..7683: race.pending_reset
        copy_source_value(v.race[target].pending_reset,v.race[0].pending_reset);
        // 7684..7687: model_effects.route_envelope
        copy_source_value(v.model_effects[target].route_envelope,v.model_effects[0].route_envelope);
        // 7688..768B: race.start_countdown
        copy_source_value(v.race[target].start_countdown,v.race[0].start_countdown);
        // 768C..76EF: startup.fields_768c
        copy_source_value(v.startup[target].fields_768c,v.startup[0].fields_768c);
        // 76F0..76F3: race.notice_active
        copy_source_value(v.race[target].notice_active,v.race[0].notice_active);
        // 76F4..76F7: race.notice_ticks
        copy_source_value(v.race[target].notice_ticks,v.race[0].notice_ticks);
        // 76F8..76FB: contact.direction_magnitude
        copy_source_value(v.contact[target].direction_magnitude,v.contact[0].direction_magnitude);
        // 76FC..76FF: tick.start_boost_ticks
        copy_source_value(v.tick[target].start_boost_ticks,v.tick[0].start_boost_ticks);
        // 7700..7703: physics.stunt.inversion_latch
        copy_source_value(v.physics[target].stunt.inversion_latch,v.physics[0].stunt.inversion_latch);
        // 7704..7707: tick.low_energy_notice
        copy_source_value(v.tick[target].low_energy_notice,v.tick[0].low_energy_notice);
        // 7708..770B: load.sounds.horn
        copy_source_value(v.load[target].sounds.horn,v.load[0].sounds.horn);
        // 770C..770F: load.sounds.engine_rev
        copy_source_value(v.load[target].sounds.engine_rev,v.load[0].sounds.engine_rev);
        // 7710..7713: load.sounds.engine_idle
        copy_source_value(v.load[target].sounds.engine_idle,v.load[0].sounds.engine_idle);
        // 7714..7717: load.sounds.engine_boost
        copy_source_value(v.load[target].sounds.engine_boost,v.load[0].sounds.engine_boost);
        // 7718..771B: audio.field_7718
        copy_source_value(v.audio[target].field_7718,v.audio[0].field_7718);
        // 771C..771F: audio.field_771c
        copy_source_value(v.audio[target].field_771c,v.audio[0].field_771c);
        // 7720..7723: audio.field_7720
        copy_source_value(v.audio[target].field_7720,v.audio[0].field_7720);
}
}
