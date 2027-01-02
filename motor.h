/*!
 * @file motor.h v1.0
 * @Copyright © 2019 Kazushi Kurasawa
 * @date 2019.03.06
 *
 * Released under the MIT license.
 * see https://opensource.org/licenses/MIT
 */

#ifndef MSLH_MOTOR_H
#define MSLH_MOTOR_H

#include "defines.h"
#include "digital_out.h"
#include "pwm_out.h"
#include "parameter_validation.h"

namespace mslh {

class MotorParams {
   public:
    constexpr MotorParams() = default;

    constexpr float32_t getResistance() const {
        return _resistance;
    }

    constexpr float32_t getKt() const {
        return _kt;
    }

    constexpr float32_t getKe() const {
        return _ke;
    }

    constexpr MotorParams& setResistance(float32_t resistance) {
        this->_resistance = resistance;
        return *this;
    }

    constexpr MotorParams& setKt(float32_t kt) {
        this->_kt = kt;
        return *this;
    }

    constexpr MotorParams& setKe(float32_t ke) {
        this->_ke = ke;
        return *this;
    }

    constexpr ConfigurationStatus validate() const {
        const auto resistance = checkParameter(_resistance, "motor.resistance_ohm");
        if (!resistance.ok()) return resistance;
        const auto kt = checkParameter(_kt, "motor.kt_nm_per_amp");
        if (!kt.ok()) return kt;
        return checkParameter(_ke, "motor.ke_volts_per_rad_s", 0.0f, true);
    }

    constexpr bool valid() const { return validate().ok(); }

   private:
    float32_t _resistance = UNSET_PARAMETER;  // [ohm]
    float32_t _kt = UNSET_PARAMETER;  // [Nm/A]
    float32_t _ke = UNSET_PARAMETER;  // [V/(rad/s)]
};

/**
 * @brief
 *   This Class, the target of the control is Motor-Driver with PHASE-ENABLE
 * mode.  <br> Turns the motor at the specified PWM ratio.
 */

class Motor {
   public:
    /**
     * @note
     *   Motor(___ , ___ , ___, ___,  bool cw);  <br>
     *
     * @param
     *   bool cw: The _direction corresponds
     *   to the forward rotation of your machine.
     */
    Motor(TIM_HandleTypeDef &htim_x, uint32_t channel, GPIO_TypeDef *phase_x,
          uint16_t phase_pin, bool cw, MotorParams params);

    // PWM-only use does not need an electrical model.
    Motor(TIM_HandleTypeDef &htim_x, uint32_t channel, GPIO_TypeDef *phase_x,
          uint16_t phase_pin, bool cw);

    ConfigurationStatus configurationStatus() const {
        return _configuration_status;
    }

    /**
     * @fn Start motor.
     */
    [[nodiscard]] ConfigurationStatus start() const;

    /**
     * @fn Stop motor.
     */
    void stop() const;

    /**
     * @fn Specifies the PWM of the motor.
     *
     * @details
     *   {0.0 < duty_ratio} is PWM of clock wise  <br>
     *   {duty_ratio < 0.0} is PWM of counter clock wise
     *
     * @param duty_ratio {-1.0 ≦ duty_ratio ≦ 1.0}
     */
    void update(float32_t duty_ratio);

    float32_t getResistance();

    float32_t getKt();

    float32_t getKe();

   private:
    GPIO_TypeDef *_phase_x;
    const uint16_t _phase_pin;
    TIM_HandleTypeDef &_htim_x;
    const uint64_t _channel;
    const GPIO_PinState _forward_wise;
    const MotorParams _params;
    const ConfigurationStatus _configuration_status;
};

}  // namespace mslh

#endif  // MSLH_MOTOR_H
