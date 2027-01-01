#include "wheel_controller.h"

#include <cinttypes>
#include <cstdio>

namespace {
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
      _configuration_valid(params.valid() && finite(sampling_time) &&
                           sampling_time > 0.0f && _encoder.getOneRotationPulse() > 0),
      _sampling_time(sampling_time),
      _velocity_per_pulse(_configuration_valid
          ? params.model.radius_m * 2.0f * PI * 1000.0f /
            _encoder.getOneRotationPulse() / sampling_time : 0.0f),
      _control(params) {}

void WheelController::init() {
    _battery.init();
    reset();
}

void WheelController::start() {
    if (_started) return;
    _motor.update(0.0f);
    _battery.init();
    _encoder.start();
    reset();
    _motor.start();
    _started = true;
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
    InterruptGuard guard;
    _motor.update(0.0f);
    _encoder.reset();
    _velocity = 0.0f;
    _correction_velocity = 0.0f;
    _control.reset();
    _sample = {};
}

void WheelController::setVelocity(float32_t accel, float32_t velocity) {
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
    if (!_configuration_valid) {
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
    _motor.update(duty);
    _encoder.update();
    const float32_t velocity = _velocity_per_pulse * _sampling_time / 0.01f *
        static_cast<float32_t>(_encoder.getDeltaPulse());
    printf("[v]%f [pulse]%" PRId32, static_cast<double>(velocity), _encoder.getTotalPulse());
}

}  // namespace mslh
