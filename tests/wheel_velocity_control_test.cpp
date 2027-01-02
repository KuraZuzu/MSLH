#include "wheel_velocity_control.h"

namespace {
using namespace mslh;

constexpr bool near(float a, float b, float tolerance = 0.00001f) {
    return absolute(a - b) <= tolerance;
}

// Independently stated physical test fixture: 131.65 g robot, equal wheel load.
constexpr WheelControlParams fixture() {
    WheelControlParams params;
    params.model = {0.065825f, 0.01225f, 42.0f / 13.0f,
                    1.07f, 0.00198f, 0.0019767044f};
    params.kp_volts_per_mps = 1.0f;
    params.ki_volts_per_m = 4.0f;
    params.integral_limit_volts = 2.0f;
    params.velocity_ff_gain = 1.0f;
    params.acceleration_ff_gain = 1.0f;
    params.velocity_filter_tau_s = 0.0f;
    params.max_velocity_mps = 1.0f;
    params.max_acceleration_mps2 = 5.0f;
    params.max_correction_mps = 0.2f;
    params.correction_acceleration_mps2 = 0.5f;
    params.max_duty = 1.0f;
    return params;
}

static_assert(fixture().valid());

constexpr bool requiredParametersAreChecked() {
    constexpr float WheelModel::* model_fields[] = {
        &WheelModel::mass_per_wheel_kg, &WheelModel::radius_m, &WheelModel::gear_ratio,
        &WheelModel::resistance_ohm, &WheelModel::kt_nm_per_amp, &WheelModel::ke_volts_per_rad_s
    };
    constexpr float WheelControlParams::* control_fields[] = {
        &WheelControlParams::kp_volts_per_mps, &WheelControlParams::ki_volts_per_m,
        &WheelControlParams::integral_limit_volts, &WheelControlParams::velocity_ff_gain,
        &WheelControlParams::acceleration_ff_gain, &WheelControlParams::velocity_filter_tau_s,
        &WheelControlParams::max_velocity_mps, &WheelControlParams::max_acceleration_mps2,
        &WheelControlParams::max_correction_mps, &WheelControlParams::correction_acceleration_mps2,
        &WheelControlParams::max_duty
    };
    for (auto field : model_fields) {
        auto params = fixture();
        params.model.*field = UNSET_PARAMETER;
        if (params.validate().error != ConfigurationError::MissingParameter) return false;
        WheelVelocityControl control(params);
        if (control.setTarget(0.5f, 0.5f) || control.update(0, 0, 0.001f, 3.7f).duty != 0) return false;
        params.model.*field = std::numeric_limits<float>::infinity();
        if (params.validate().error != ConfigurationError::InvalidParameter) return false;
    }
    for (auto field : control_fields) {
        auto params = fixture();
        params.*field = UNSET_PARAMETER;
        if (params.validate().error != ConfigurationError::MissingParameter) return false;
        WheelVelocityControl control(params);
        if (control.setTarget(0.5f, 0.5f) || control.update(0, 0, 0.001f, 3.7f).valid) return false;
        params.*field = -1.0f;
        if (params.validate().error != ConfigurationError::InvalidParameter) return false;
    }
    auto params = fixture();
    params.model.ke_volts_per_rad_s = 0;
    params.kp_volts_per_mps = params.ki_volts_per_m = params.integral_limit_volts = 0;
    params.velocity_ff_gain = params.acceleration_ff_gain = params.velocity_filter_tau_s = 0;
    params.max_correction_mps = 0;
    return params.valid();
}
static_assert(!WheelControlParams{}.valid(), "Unconfigured parameters must never be usable");
static_assert(requiredParametersAreChecked(), "Every required field must reject omissions and accept explicit zero where allowed");
static_assert(near(fixture().model.currentForAcceleration(0.5f), 0.06302688f));
static_assert(near(fixture().model.currentForAcceleration(-0.5f), -0.06302688f));
static_assert(near(fixture().model.resistance_ohm *
    fixture().model.currentForAcceleration(0.5f), 0.06743877f));
static_assert(near(fixture().model.voltageForVelocity(0.5f), 0.2606643f));

constexpr bool finalAccelerationStep() {
    VelocityReference reference;
    reference.advance(0.00075f, 0.5f, 0.001f);
    if (!near(reference.acceleration_mps2, 0.5f)) return false;
    reference.advance(0.00075f, 0.5f, 0.001f);
    if (!near(reference.velocity_mps, 0.00075f) ||
        !near(reference.acceleration_mps2, 0.25f)) return false;
    reference.advance(0.00075f, 0.5f, 0.001f);
    return reference.acceleration_mps2 == 0.0f;
}
static_assert(finalAccelerationStep(), "FF must include the shortened final acceleration step");

constexpr bool referenceIgnoresMeasuredOvershoot() {
    WheelVelocityControl control(fixture());
    control.setTarget(0.5f, 0.5f);
    const auto first = control.update(0.6f, 0.0f, 0.001f, 3.7f);
    const auto second = control.update(-0.6f, 0.0f, 0.001f, 3.7f);
    control.setTarget(-0.5f, -0.5f);
    const auto third = control.update(0.6f, 0.0f, 0.001f, 3.7f);
    return near(first.reference_mps, 0.0005f) &&
           near(second.reference_mps, 0.001f) &&
           near(third.reference_mps, 0.0005f) &&
           near(third.reference_acceleration_mps2, -0.5f);
}
static_assert(referenceIgnoresMeasuredOvershoot(), "Measurement must not jump or terminate the trajectory");

constexpr bool feedbackUsesCurrentReference() {
    auto params = fixture();
    params.ki_volts_per_m = 0.0f;
    WheelVelocityControl control(params);
    control.setTarget(0.5f, 0.5f);
    const auto sample = control.update(0.0f, 0.0f, 0.001f, 3.7f);
    return near(sample.proportional_volts, 0.0005f) &&
           near(sample.acceleration_ff_volts, 0.06743877f) &&
           sample.proportional_volts > 0.0f;
}
static_assert(feedbackUsesCurrentReference(), "PI and FF must use the same reference sample and negative feedback");

constexpr bool feedforwardSwitches() {
    auto params = fixture();
    params.acceleration_ff_gain = 0.0f;
    WheelVelocityControl velocity_only(params);
    velocity_only.setTarget(0.5f, 0.5f);
    const auto a = velocity_only.update(0.0f, 0.0f, 0.001f, 3.7f);
    params.velocity_ff_gain = 0.0f;
    WheelVelocityControl pi_only(params);
    pi_only.setTarget(0.5f, 0.5f);
    const auto b = pi_only.update(0.0f, 0.0f, 0.001f, 3.7f);
    return a.acceleration_ff_volts == 0.0f && a.velocity_ff_volts > 0.0f &&
           b.acceleration_ff_volts == 0.0f && b.velocity_ff_volts == 0.0f &&
           b.proportional_volts > 0.0f;
}
static_assert(feedforwardSwitches());

constexpr bool integralUsesSeconds() {
    VoltagePI fast, slow;
    for (int i = 0; i < 1000; ++i)
        fast.update(0.25f, 0.0f, 0.001f, 0.0f, 2.0f, 10.0f, 10.0f);
    for (int i = 0; i < 100; ++i)
        slow.update(0.25f, 0.0f, 0.01f, 0.0f, 2.0f, 10.0f, 10.0f);
    return near(fast.integral_volts, 0.5f) && near(slow.integral_volts, 0.5f);
}
static_assert(integralUsesSeconds(), "Integral action must be invariant to the sampling period");

constexpr bool saturationAndUnwinding(float direction) {
    VoltagePI pi;
    for (int i = 0; i < 1000; ++i) {
        const auto result = pi.update(direction, direction * 2.0f, 0.001f,
                                      0.0f, 4.0f, 2.0f, 1.0f);
        if (!result.integration_blocked || !result.saturated ||
            result.applied_volts != direction || pi.integral_volts != 0.0f) return false;
    }
    pi.integral_volts = direction * 0.5f;
    const auto result = pi.update(-direction * 0.1f, direction * 2.0f, 0.001f,
                                  0.0f, 4.0f, 2.0f, 1.0f);
    return !result.integration_blocked && absolute(pi.integral_volts) < 0.5f;
}
static_assert(saturationAndUnwinding(1.0f), "Positive FF saturation must block windup but permit unwinding");
static_assert(saturationAndUnwinding(-1.0f), "Negative FF saturation must block windup but permit unwinding");

constexpr bool batterySagAndIntegralCap() {
    VoltagePI pi;
    for (int i = 0; i < 1000; ++i)
        pi.update(0.25f, 0.0f, 0.001f, 0.0f, 4.0f, 0.5f, 3.7f);
    if (!near(pi.integral_volts, 0.5f)) return false;
    const auto sag = pi.update(0.25f, 1.0f, 0.001f, 0.0f, 4.0f, 0.5f, 0.2f);
    return near(pi.integral_volts, 0.2f) && sag.applied_volts == 0.2f;
}
static_assert(batterySagAndIntegralCap(), "I and total output must follow the available voltage");

constexpr bool stopsAndInvalidInputs() {
    WheelVelocityControl control(fixture());
    control.setTarget(0.5f, 0.5f);
    for (int i = 0; i < 100; ++i) control.update(0.0f, 0.0f, 0.001f, 3.7f);
    control.setTarget(0.5f, 0.0f);
    auto sample = control.update(0.05f, 0.0f, 0.001f, 3.7f);
    if (!sample.active || sample.reference_acceleration_mps2 >= 0.0f) return false;
    control.setTarget(0.0f, 0.0f);
    sample = control.update(0.2f, 0.0f, 0.001f, 3.7f);
    if (sample.active || sample.duty != 0.0f || sample.integral_volts != 0.0f) return false;
    if (control.setTarget(0.0f, 0.5f)) return false;
    if (control.update(0.0f, 0.0f, 0.001f, 3.7f).valid) return false;
    if (control.setTarget(std::numeric_limits<float>::quiet_NaN(), 0.5f)) return false;
    control.setTarget(0.5f, 0.5f);
    if (control.update(0.0f, 0.0f, 0.0f, 3.7f).valid) return false;
    if (control.update(0.0f, 0.0f, 0.001f, 0.0f).duty != 0.0f) return false;
    if (control.update(std::numeric_limits<float>::infinity(), 0.0f, 0.001f, 3.7f).valid) return false;
    if (control.update(0.0f, 0.0f, 0.001f, std::numeric_limits<float>::quiet_NaN()).valid) return false;
    sample = control.update(0.0f, 0.0f, 0.001f, 3.7f);
    return sample.valid && near(sample.reference_mps, 0.0005f);
}
static_assert(stopsAndInvalidInputs(), "Release, ramped stop and invalid-input recovery are distinct");

constexpr bool invalidModelsStayOff() {
    auto params = fixture();
    params.model.radius_m = 0.0f;
    WheelVelocityControl zero_radius(params);
    if (zero_radius.setTarget(0.5f, 0.5f)) return false;
    if (zero_radius.update(0.0f, 0.0f, 0.001f, 3.7f).valid) return false;
    params = fixture();
    params.ki_volts_per_m = std::numeric_limits<float>::quiet_NaN();
    WheelVelocityControl invalid_gain(params);
    return !invalid_gain.setTarget(0.5f, 0.5f) &&
           invalid_gain.update(0.0f, 0.0f, 0.001f, 3.7f).duty == 0.0f;
}
static_assert(invalidModelsStayOff(), "Invalid geometry or gains must never enable PWM output");

constexpr bool measurementFilterAndWallReference() {
    auto params = fixture();
    params.velocity_filter_tau_s = 0.003f;
    WheelVelocityControl control(params);
    control.setTarget(0.5f, 0.5f);
    control.update(0.0f, 0.0f, 0.001f, 3.7f);
    const auto sample = control.update(1.0f, 0.2f, 0.001f, 3.7f);
    if (!near(sample.measured_mps, 1.0f) || !near(sample.filtered_mps, 0.25f) ||
        !near(sample.reference_mps, 0.001f)) return false;
    control.reset();
    const auto wall_only = control.update(0.0f, 0.1f, 0.001f, 3.7f);
    return wall_only.active && near(wall_only.reference_mps, 0.0005f) &&
           near(wall_only.reference_acceleration_mps2, 0.5f);
}
static_assert(measurementFilterAndWallReference(), "Wall commands must pass through the same acceleration-limited reference");

constexpr bool commandLimits() {
    auto params = fixture();
    params.max_duty = 0.4f;
    params.kp_volts_per_mps = 100.0f;
    WheelVelocityControl control(params);
    control.setTarget(1000.0f, 1000.0f);
    WheelControlSample sample;
    for (int i = 0; i < 1000; ++i) {
        sample = control.update(0.0f, 1000.0f, 0.001f, 3.7f);
        if (absolute(sample.duty) > 0.400001f ||
            absolute(sample.reference_acceleration_mps2) > 5.0001f) return false;
    }
    return sample.reference_mps == 1.0f;
}
static_assert(commandLimits(), "Speed, acceleration, correction and duty limits must apply to the complete command");

// Independent DC motor + translational inertia plant, including unmodelled
// inertia, resistance, back EMF and friction. This is a simulation, not hardware.
constexpr float plantStep(float velocity, float voltage, float dt, bool mismatch) {
    const auto model = fixture().model;
    const float mass = model.mass_per_wheel_kg * (mismatch ? 1.7f : 1.0f);
    const float resistance = model.resistance_ohm * (mismatch ? 1.15f : 1.0f);
    const float ke = model.ke_volts_per_rad_s * (mismatch ? 1.1f : 1.0f);
    const float motor_speed = model.gear_ratio * velocity / model.radius_m;
    const float current = (voltage - ke * motor_speed) / resistance;
    const float driving_force = model.gear_ratio * model.kt_nm_per_amp * current / model.radius_m;
    const float friction = mismatch ? 0.02f * clamp(velocity / 0.02f, -1.0f, 1.0f) + 0.01f * velocity : 0.0f;
    return velocity + dt * (driving_force - friction) / mass;
}

constexpr bool closedLoopWithMismatch() {
    auto params = fixture();
    params.velocity_filter_tau_s = 0.003f;
    WheelVelocityControl control(params);
    float velocity = 0.0f;
    for (int phase = 0; phase < 3; ++phase) {
        const float target = phase == 0 ? 0.6f : (phase == 1 ? 0.0f : -0.4f);
        control.setTarget(0.5f, target);
        for (int tick = 0; tick < 4000; ++tick) {
            const float battery = tick < 500 ? 1.0f : 3.7f;
            const auto sample = control.update(velocity, 0.0f, 0.001f, battery);
            if (!sample.valid || absolute(sample.duty) > 1.00001f ||
                absolute(sample.integral_volts) > 2.00001f) return false;
            velocity = plantStep(velocity, sample.applied_volts, 0.001f, true);
            if (!finite(velocity) || absolute(velocity) > 1.2f) return false;
        }
        if (!near(velocity, target, 0.015f)) return false;
    }
    return true;
}
static_assert(closedLoopWithMismatch(), "Acceleration, braking and reverse must converge despite model mismatch");

constexpr bool recoverFromStall() {
    WheelVelocityControl control(fixture());
    control.setTarget(0.5f, 0.8f);
    for (int tick = 0; tick < 2000; ++tick) {
        const auto sample = control.update(0.0f, 0.0f, 0.001f, 0.2f);
        if (absolute(sample.integral_volts) > 0.2f) return false;
    }
    float velocity = 0.0f;
    for (int tick = 0; tick < 4000; ++tick) {
        const auto sample = control.update(velocity, 0.0f, 0.001f, 3.7f);
        velocity = plantStep(velocity, sample.applied_volts, 0.001f, true);
        if (!finite(velocity) || velocity > 0.95f) return false;
    }
    return near(velocity, 0.8f, 0.015f);
}
static_assert(recoverFromStall(), "A saturated stalled wheel must recover without a large stored I term");

constexpr float rampTrackingError(float acceleration_ff_gain) {
    auto params = fixture();
    params.acceleration_ff_gain = acceleration_ff_gain;
    WheelVelocityControl control(params);
    control.setTarget(0.5f, 1.0f);
    float velocity = 0.0f;
    float sum_squared_error = 0.0f;
    for (int tick = 0; tick < 1500; ++tick) {
        const auto sample = control.update(velocity, 0.0f, 0.001f, 3.7f);
        velocity = plantStep(velocity, sample.applied_volts, 0.001f, false);
        const float error = sample.reference_mps - velocity;
        sum_squared_error += error * error;
    }
    return sum_squared_error;
}
static_assert(rampTrackingError(1.0f) < rampTrackingError(0.0f) * 0.25f,
              "Correctly scaled acceleration FF should improve modelled ramp tracking");

}  // namespace
