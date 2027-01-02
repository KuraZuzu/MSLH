#ifndef MSLH_WHEEL_VELOCITY_CONTROL_H
#define MSLH_WHEEL_VELOCITY_CONTROL_H

#include "parameter_validation.h"

// Hardware-independent control. Every quantity in this file uses SI units.
namespace mslh {

constexpr float absolute(float value) { return value < 0.0f ? -value : value; }

constexpr float clamp(float value, float lower, float upper) {
    return value < lower ? lower : (value > upper ? upper : value);
}

struct WheelModel {
    float mass_per_wheel_kg = UNSET_PARAMETER;
    float radius_m = UNSET_PARAMETER;
    float gear_ratio = UNSET_PARAMETER;  // motor speed / wheel speed
    float resistance_ohm = UNSET_PARAMETER;
    float kt_nm_per_amp = UNSET_PARAMETER;
    float ke_volts_per_rad_s = UNSET_PARAMETER;

    constexpr ConfigurationStatus validate() const {
        const ConfigurationStatus checks[] = {
            checkParameter(mass_per_wheel_kg, "model.mass_per_wheel_kg"),
            checkParameter(radius_m, "model.radius_m"),
            checkParameter(gear_ratio, "model.gear_ratio"),
            checkParameter(resistance_ohm, "model.resistance_ohm"),
            checkParameter(kt_nm_per_amp, "model.kt_nm_per_amp"),
            checkParameter(ke_volts_per_rad_s, "model.ke_volts_per_rad_s", 0.0f, true)
        };
        for (const auto check : checks) if (!check.ok()) return check;
        return {};
    }

    constexpr bool valid() const { return validate().ok(); }

    constexpr float currentForAcceleration(float acceleration_mps2) const {
        return mass_per_wheel_kg * acceleration_mps2 * radius_m /
               gear_ratio / kt_nm_per_amp;
    }

    constexpr float voltageForVelocity(float velocity_mps) const {
        return ke_volts_per_rad_s * gear_ratio * velocity_mps / radius_m;
    }
};

struct WheelControlParams {
    WheelModel model;
    float kp_volts_per_mps = UNSET_PARAMETER;
    float ki_volts_per_m = UNSET_PARAMETER;
    float integral_limit_volts = UNSET_PARAMETER;
    float velocity_ff_gain = UNSET_PARAMETER;
    float acceleration_ff_gain = UNSET_PARAMETER;  // explicit zero disables acceleration FF
    float velocity_filter_tau_s = UNSET_PARAMETER;  // explicit zero disables the filter
    float max_velocity_mps = UNSET_PARAMETER;
    float max_acceleration_mps2 = UNSET_PARAMETER;
    float max_correction_mps = UNSET_PARAMETER;
    float correction_acceleration_mps2 = UNSET_PARAMETER;
    float max_duty = UNSET_PARAMETER;

    constexpr ConfigurationStatus validate() const {
        const auto model_status = model.validate();
        if (!model_status.ok()) return model_status;
        const ConfigurationStatus checks[] = {
            checkParameter(kp_volts_per_mps, "kp_volts_per_mps", 0.0f, true),
            checkParameter(ki_volts_per_m, "ki_volts_per_m", 0.0f, true),
            checkParameter(integral_limit_volts, "integral_limit_volts", 0.0f, true),
            checkParameter(velocity_ff_gain, "velocity_ff_gain", 0.0f, true),
            checkParameter(acceleration_ff_gain, "acceleration_ff_gain", 0.0f, true),
            checkParameter(velocity_filter_tau_s, "velocity_filter_tau_s", 0.0f, true),
            checkParameter(max_velocity_mps, "max_velocity_mps"),
            checkParameter(max_acceleration_mps2, "max_acceleration_mps2"),
            checkParameter(max_correction_mps, "max_correction_mps", 0.0f, true),
            checkParameter(correction_acceleration_mps2, "correction_acceleration_mps2"),
            checkParameter(max_duty, "max_duty", 0.0f, false, 1.0f)
        };
        for (const auto check : checks) if (!check.ok()) return check;
        return {};
    }

    constexpr bool valid() const { return validate().ok(); }
};

struct VelocityReference {
    float velocity_mps = 0.0f;
    float acceleration_mps2 = 0.0f;

    // Neither the measured speed nor the feedback output changes this ramp.
    constexpr void advance(float target_mps, float acceleration_limit_mps2, float dt) {
        const float previous = velocity_mps;
        const float step = acceleration_limit_mps2 * dt;
        const float difference = target_mps - previous;
        velocity_mps = absolute(difference) <= step ? target_mps
            : previous + (difference > 0.0f ? step : -step);
        // Include the shortened final step; acceleration becomes zero NEXT tick.
        acceleration_mps2 = (velocity_mps - previous) / dt;
    }
};

struct VoltagePIOutput {
    float proportional_volts = 0.0f;
    float integral_volts = 0.0f;
    float requested_volts = 0.0f;
    float applied_volts = 0.0f;
    bool saturated = false;
    bool integration_blocked = false;
};

struct VoltagePI {
    float integral_volts = 0.0f;

    constexpr VoltagePIOutput update(float error_mps, float feedforward_volts,
                                    float dt, float kp, float ki,
                                    float integral_limit, float voltage_limit) {
        VoltagePIOutput result;
        const float i_limit = integral_limit < voltage_limit ? integral_limit : voltage_limit;
        integral_volts = ki == 0.0f ? 0.0f : clamp(integral_volts, -i_limit, i_limit);
        result.proportional_volts = kp * error_mps;
        const float candidate = clamp(integral_volts + ki * error_mps * dt,
                                      -i_limit, i_limit);
        const float increment = candidate - integral_volts;
        const float candidate_total = feedforward_volts + result.proportional_volts + candidate;
        // Account for FF + P + I together. Allow integration that unwinds a limit.
        result.integration_blocked =
            (candidate_total > voltage_limit && increment > 0.0f) ||
            (candidate_total < -voltage_limit && increment < 0.0f);
        if (!result.integration_blocked) integral_volts = candidate;
        result.integral_volts = integral_volts;
        result.requested_volts = feedforward_volts + result.proportional_volts + integral_volts;
        result.applied_volts = clamp(result.requested_volts, -voltage_limit, voltage_limit);
        result.saturated = result.applied_volts != result.requested_volts;
        return result;
    }
};

struct WheelControlSample {
    float reference_mps = 0.0f;
    float reference_acceleration_mps2 = 0.0f;
    float measured_mps = 0.0f;
    float filtered_mps = 0.0f;
    float velocity_ff_volts = 0.0f;
    float acceleration_ff_volts = 0.0f;
    float acceleration_ff_amps = 0.0f;  // model estimate, not measured current
    float proportional_volts = 0.0f;
    float integral_volts = 0.0f;
    float requested_volts = 0.0f;
    float applied_volts = 0.0f;
    float battery_volts = 0.0f;
    float duty = 0.0f;
    bool saturated = false;
    bool integration_blocked = false;
    bool valid = false;
    bool active = false;
};

class WheelVelocityControl {
public:
    constexpr explicit WheelVelocityControl(WheelControlParams params)
        : _params(params), _params_valid(params.valid()) {}

    constexpr void reset() {
        _reference = {};
        _pi = {};
        _filtered_mps = 0.0f;
        _filter_initialized = false;
        _target_mps = 0.0f;
        _acceleration_limit_mps2 = 0.0f;
        _command_active = false;
        _command_valid = true;
    }

    // Acceleration is a magnitude limit; accept the former signed commands too.
    // (0, 0) releases motor output and clears PI, unlike a ramped stop (a > 0, 0).
    constexpr bool setTarget(float acceleration_mps2, float velocity_mps) {
        if (!_params_valid || !finite(acceleration_mps2) || !finite(velocity_mps) ||
            (acceleration_mps2 == 0.0f && velocity_mps != 0.0f)) {
            reset();
            _command_valid = false;
            return false;
        }
        if (acceleration_mps2 == 0.0f && velocity_mps == 0.0f) {
            reset();
            return true;
        }
        _target_mps = clamp(velocity_mps, -_params.max_velocity_mps, _params.max_velocity_mps);
        _acceleration_limit_mps2 = clamp(absolute(acceleration_mps2), 0.0f,
                                        _params.max_acceleration_mps2);
        _command_active = true;
        _command_valid = true;
        return true;
    }

    constexpr WheelControlSample update(float measured_mps, float correction_mps,
                                       float dt, float battery_volts) {
        WheelControlSample sample;
        if (!_params_valid || !_command_valid || !finite(dt) || dt <= 0.0f ||
            !finite(measured_mps) || !finite(correction_mps) ||
            !finite(battery_volts) || battery_volts <= 0.0f) {
            clearDynamics();
            return sample;
        }
        sample.valid = true;
        sample.measured_mps = measured_mps;
        sample.battery_volts = battery_volts;
        if (!_filter_initialized) {
            _filtered_mps = measured_mps;
            _filter_initialized = true;
        } else {
            const float alpha = dt / (_params.velocity_filter_tau_s + dt);
            _filtered_mps += alpha * (measured_mps - _filtered_mps);
        }
        sample.filtered_mps = _filtered_mps;

        correction_mps = clamp(correction_mps, -_params.max_correction_mps,
                                _params.max_correction_mps);
        // Preserve wall-only correction in standby; no correction means PWM=0.
        if (!_command_active && correction_mps == 0.0f && _reference.velocity_mps == 0.0f) {
            _pi = {};
            _reference.acceleration_mps2 = 0.0f;
            return sample;
        }
        sample.active = true;
        const float goal = clamp(_target_mps + correction_mps,
                                  -_params.max_velocity_mps, _params.max_velocity_mps);
        const float acceleration_limit = _command_active ? _acceleration_limit_mps2
            : (_params.correction_acceleration_mps2 < _params.max_acceleration_mps2
                ? _params.correction_acceleration_mps2 : _params.max_acceleration_mps2);
        _reference.advance(goal, acceleration_limit, dt);
        sample.reference_mps = _reference.velocity_mps;
        sample.reference_acceleration_mps2 = _reference.acceleration_mps2;
        sample.velocity_ff_volts = _params.velocity_ff_gain *
            _params.model.voltageForVelocity(sample.reference_mps);
        sample.acceleration_ff_amps = _params.acceleration_ff_gain *
            _params.model.currentForAcceleration(sample.reference_acceleration_mps2);
        sample.acceleration_ff_volts = _params.model.resistance_ohm * sample.acceleration_ff_amps;
        const float feedforward = sample.velocity_ff_volts + sample.acceleration_ff_volts;
        const float error = sample.reference_mps - sample.filtered_mps;
        if (!finite(feedforward) || !finite(error)) {
            clearDynamics();
            return {};
        }
        const auto output = _pi.update(error, feedforward, dt,
            _params.kp_volts_per_mps, _params.ki_volts_per_m,
            _params.integral_limit_volts, battery_volts * _params.max_duty);
        if (!finite(output.requested_volts)) {
            clearDynamics();
            return {};
        }
        sample.proportional_volts = output.proportional_volts;
        sample.integral_volts = output.integral_volts;
        sample.requested_volts = output.requested_volts;
        sample.applied_volts = output.applied_volts;
        sample.duty = sample.applied_volts / battery_volts;
        sample.saturated = output.saturated;
        sample.integration_blocked = output.integration_blocked;
        return sample;
    }

private:
    constexpr void clearDynamics() {
        _reference = {};
        _pi = {};
        _filter_initialized = false;
    }

    const WheelControlParams _params;
    const bool _params_valid;
    VelocityReference _reference;
    VoltagePI _pi;
    float _filtered_mps = 0.0f;
    float _target_mps = 0.0f;
    float _acceleration_limit_mps2 = 0.0f;
    bool _filter_initialized = false;
    bool _command_active = false;
    bool _command_valid = true;
};

}  // namespace mslh

#endif  // MSLH_WHEEL_VELOCITY_CONTROL_H
