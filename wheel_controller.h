/*!
 * @file wheel_controller.h
 * @Copyright © 2021 Kazushi Kurasawa
 * @date 2021.03.12
 *
 * Released under the MIT license.
 * see https://opensource.org/licenses/MIT
 */

#ifndef MSLH_WHEEL_CONTROLLER_H
#define MSLH_WHEEL_CONTROLLER_H

#include "battery.h"
#include "encoder.h"
#include "motor.h"
#include "wheel_velocity_control.h"

namespace mslh {

// Owns one wheel's measurement, reference, FF/PI and PWM output.
// Construct after creating the device handles; start only after MX_*_Init().
// The application supplies model/gains and calls controlWheelISR() at dt.
class WheelController {
public:
    WheelController(Motor motor, Encoder encoder, Battery& battery,
                    WheelControlParams params, float32_t sampling_time);

    [[nodiscard]] ConfigurationStatus init();
    [[nodiscard]] ConfigurationStatus start();
    ConfigurationStatus configurationStatus() const { return _configuration_status; }
    void stop();
    void reset();

    // Public commands use mm/s^2 and mm/s; internal calculation uses SI.
    // Acceleration is a magnitude limit, accepting legacy signed inputs too.
    // (0, 0) clears output and PI; (a > 0, 0) requests a ramped stop.
    void setVelocity(float32_t accel, float32_t velocity);
    void addCorrectionVelocity(float32_t correction);
    void clearCorrectionVelocity();
    void controlWheelISR();
    float32_t getVelocity() const { return _velocity; }
    WheelControlSample getControlSample() const;

    // Direct-duty diagnostic only; call at 10 ms intervals without control ISR.
    void checkForwardDirection(float32_t duty);

private:
    Motor _motor;
    Encoder _encoder;
    Battery& _battery;
    const ConfigurationStatus _configuration_status;
    const float32_t _sampling_time;
    const float32_t _velocity_per_pulse;
    volatile float32_t _velocity = 0.0f;
    float32_t _correction_velocity = 0.0f;
    WheelVelocityControl _control;
    WheelControlSample _sample;
    bool _started = false;
};

}  // namespace mslh

#endif  // MSLH_WHEEL_CONTROLLER_H
