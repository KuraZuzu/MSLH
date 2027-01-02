#include "wheel_controller.h"

#include <cinttypes>
#include <cstdio>

namespace {
mslh::ConfigurationStatus validateConfiguration(
    const mslh::WheelControlParams& params, float sampling_time, int32_t pulses,
    const mslh::Motor& motor, const mslh::Battery& battery) {
    const auto model = params.validate();
    if (!model.ok()) return model;
    const auto period = mslh::checkParameter(sampling_time, "sampling_time_s");
    if (!period.ok()) return period;
    if (pulses <= 0) return {mslh::ConfigurationError::InvalidParameter, "encoder.pulses_per_rotation"};
    const auto motor_status = motor.configurationStatus();
    if (!motor_status.ok()) return motor_status;
    return battery.configurationStatus();
}

class InterruptGuard {
public:
    InterruptGuard() : _primask(__get_PRIMASK()) { __disable_irq(); }
    ~InterruptGuard() { __set_PRIMASK(_primask); }
private:
    uint32_t _primask;
};
}  // namespace

namespace mslh {

WheelController::WheelController(
    mslh::Motor motor, mslh::Encoder encoder, mslh::Battery& battery,
    WheelControlParams params, float32_t sampling_time)
    : _motor(motor), _encoder(encoder), _battery(battery),
      _configuration_status(validateConfiguration(params, sampling_time,
          _encoder.getOneRotationPulse(), _motor, _battery)),
      _sampling_time(sampling_time),
      _velocity_per_pulse(_configuration_status.ok()
          ? params.model.radius_m * 2.0f * PI * 1000.0f /
            _encoder.getOneRotationPulse() / sampling_time : 0.0f),
      _control(params) {}

ConfigurationStatus WheelController::init() {
    if (!_configuration_status.ok()) return _configuration_status;
    const auto status = _battery.init();
    if (!status.ok()) return status;
    reset();
    return {};
}

ConfigurationStatus WheelController::start() {
    if (!_configuration_status.ok()) return _configuration_status;
    if (_started) return {};
    _motor.update(0.0f);
    const auto battery_status = _battery.init();
    if (!battery_status.ok()) return battery_status;
    _encoder.start();
    reset();
    const auto status = _motor.start();
    if (!status.ok()) {
        _encoder.stop();
        return status;
    }
    _started = true;
    return {};
}

void WheelController::stop() {
    InterruptGuard guard;
    if (!_started) return;
    _started = false;
    _correction_velocity = 0.0f;
    _motor.update(0.0f);
    _motor.stop();
    _encoder.stop();
    _control.reset();
    _sample = {};
}

void WheelController::reset() {
    if (!_configuration_status.ok()) return;
    InterruptGuard guard;
    _motor.update(0.0f);
    _encoder.reset();
    _velocity = 0.0f;
    _correction_velocity = 0.0f;
    _control.reset();
    _sample = {};
}

void WheelController::setVelocity(float32_t accel, float32_t velocity) {
    if (!_configuration_status.ok()) return;
    InterruptGuard guard;
    const bool valid = _control.setTarget(accel * 0.001f, velocity * 0.001f);
    if (!valid || (accel == 0.0f && velocity == 0.0f)) {
        _motor.update(0.0f);
        _correction_velocity = 0.0f;
        _sample = {};
    }
}

void WheelController::addCorrectionVelocity(float32_t correction) {
    InterruptGuard guard;
    _correction_velocity += correction;
}

void WheelController::clearCorrectionVelocity() {
    InterruptGuard guard;
    _correction_velocity = 0.0f;
}

void WheelController::controlWheelISR() {
    if (!_started) return;
    if (!_configuration_status.ok()) {
        _sample = {};
        _motor.update(0.0f);
        return;
    }
    _encoder.update();
    _velocity = _velocity_per_pulse * _encoder.getDeltaPulse();
    _sample = _control.update(_velocity * 0.001f,
        _correction_velocity * 0.001f, _sampling_time, _battery.readVoltage());
    _correction_velocity = 0.0f;

    _motor.update(_sample.duty);
}

WheelControlSample WheelController::getControlSample() const {
    InterruptGuard guard;
    return _sample;
}

void WheelController::checkForwardDirection(float32_t duty) {
    if (!_started || !_configuration_status.ok()) return;
    _motor.update(duty);
    _encoder.update();
    const float32_t velocity = _velocity_per_pulse * _sampling_time / 0.01f *
        static_cast<float32_t>(_encoder.getDeltaPulse());
    printf("[v]%f [pulse]%" PRId32, static_cast<double>(velocity), _encoder.getTotalPulse());
}

}  // namespace mslh
