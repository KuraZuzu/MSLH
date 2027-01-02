#include "wheel_controller.h"

// These checks also run when NDEBUG is defined.
#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (false)

HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef* timer, uint32_t) {
    ++pwm_starts;
    timer->Instance->enabled = true;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_TIM_PWM_Stop(TIM_HandleTypeDef* timer, uint32_t) {
    timer->Instance->enabled = false;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_TIM_Encoder_Start(TIM_HandleTypeDef* timer, uint32_t) {
    ++encoder_starts;
    timer->Instance->enabled = true;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_TIM_Encoder_Stop(TIM_HandleTypeDef* timer, uint32_t) {
    timer->Instance->enabled = false;
    return HAL_OK;
}
void HAL_GPIO_WritePin(GPIO_TypeDef*, uint16_t, GPIO_PinState) { ++hardware_writes; }
void HAL_GPIO_TogglePin(GPIO_TypeDef*, uint16_t) { ++hardware_writes; }

// Stub only the DMA input dependency, leaving the wheel, motor and encoder real.
uint16_t* mslh::AnalogInDMAStream::_adc_value[3] = {};
bool mslh::AnalogInDMAStream::_active_flag[3] = {};
mslh::AnalogInDMAStream::AnalogInDMAStream(ADC_HandleTypeDef& adc, uint32_t rank)
    : _adc_x(0), _hadc(adc), _rank(rank - 1) {}
void mslh::AnalogInDMAStream::init() {
    static uint16_t sample[] = {2048};
    _adc_value[0] = sample;
    ++adc_starts;
}

namespace {
constexpr bool equal(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
constexpr mslh::WheelControlParams fixture() {
    mslh::WheelControlParams p;
    p.model = {0.1f, 0.02f, 3.0f, 1.0f, 0.002f, 0.002f};
    p.kp_volts_per_mps = 1;
    p.ki_volts_per_m = 0;
    p.integral_limit_volts = 0;
    p.velocity_ff_gain = p.acceleration_ff_gain = 1;
    p.velocity_filter_tau_s = 0;
    p.max_velocity_mps = p.max_acceleration_mps2 = 1;
    p.max_correction_mps = 0;
    p.correction_acceleration_mps2 = 1;
    p.max_duty = 0.5f;
    return p;
}
constexpr auto motor_model = mslh::MotorParams{}.setResistance(1).setKt(0.002f).setKe(0);
static_assert(motor_model.valid(), "Explicit zero Ke must be accepted");
static_assert(!mslh::MotorParams{}.setResistance(1).setKt(0.002f).valid());
static_assert(equal(mslh::MotorParams{}.setResistance(1).setKt(0.002f).validate().parameter,
                    "motor.ke_volts_per_rad_s"));
}

int main() {
    ADC_HandleTypeDef adc;
    mslh::Battery battery(mslh::AnalogInDMAStream(adc, 1), 0.5f, 3.3f);
    TIM_HandleTypeDef pwm, encoder;  // Null hardware catches premature access.
    mslh::Motor driver(pwm, 0, nullptr, 1, true);
    const auto rejects = [&](mslh::WheelControlParams params, float dt, int pulses,
                             mslh::Battery& supply, mslh::Motor motor,
                             mslh::ConfigurationError error, const char* field) {
        const auto writes = hardware_writes;
        mslh::WheelController wheel(motor, mslh::Encoder(encoder, pulses, true), supply, params, dt);
        const auto status = wheel.configurationStatus();
        if (status.error != error || !equal(status.parameter, field)) return false;
        if (wheel.init().error != error || wheel.start().error != error) return false;
        (void)wheel.start();  // Even ignoring the failure must never allow output.
        wheel.reset();
        wheel.setVelocity(100, 100);
        wheel.checkForwardDirection(0.5f);
        wheel.controlWheelISR();
        wheel.stop();
        return hardware_writes == writes && pwm_starts == 0 && encoder_starts == 0 &&
               adc_starts == 0 && test_primask == 0 && !wheel.getControlSample().valid;
    };
    using Error = mslh::ConfigurationError;
    CHECK(rejects({}, 0.001f, 4096, battery, driver, Error::MissingParameter, "model.mass_per_wheel_kg"));
    auto params = fixture();
    params.ki_volts_per_m = mslh::UNSET_PARAMETER;
    CHECK(rejects(params, 0.001f, 4096, battery, driver, Error::MissingParameter, "ki_volts_per_m"));
    params = fixture();
    params.max_duty = 1.01f;
    CHECK(rejects(params, 0.001f, 4096, battery, driver, Error::InvalidParameter, "max_duty"));
    CHECK(rejects(fixture(), 0, 4096, battery, driver, Error::InvalidParameter, "sampling_time_s"));
    CHECK(rejects(fixture(), mslh::UNSET_PARAMETER, 4096, battery, driver, Error::MissingParameter, "sampling_time_s"));
    CHECK(rejects(fixture(), 0.001f, 0, battery, driver, Error::InvalidParameter, "encoder.pulses_per_rotation"));
    mslh::Battery invalid_battery(mslh::AnalogInDMAStream(adc, 1), 0, 3.3f);
    CHECK(!invalid_battery.init().ok() && invalid_battery.readVoltage() == 0);
    CHECK(rejects(fixture(), 0.001f, 4096, invalid_battery, driver, Error::InvalidParameter, "battery.adc_ratio"));
    mslh::Battery missing_reference(mslh::AnalogInDMAStream(adc, 1), 0.5f, mslh::UNSET_PARAMETER);
    CHECK(rejects(fixture(), 0.001f, 4096, missing_reference, driver, Error::MissingParameter, "battery.adc_reference_volts"));
    mslh::Motor incomplete_motor(pwm, 0, nullptr, 1, true,
        mslh::MotorParams{}.setResistance(1).setKt(0.002f));
    CHECK(!incomplete_motor.start().ok());
    CHECK(rejects(fixture(), 0.001f, 4096, battery, incomplete_motor,
                  Error::MissingParameter, "motor.ke_volts_per_rad_s"));

    TIM_TypeDef pwm_registers, encoder_registers;
    pwm.Instance = &pwm_registers;
    encoder.Instance = &encoder_registers;
    incomplete_motor.update(0.5f);
    CHECK(pwm_registers.compare == 0);
    mslh::WheelController wheel(driver, mslh::Encoder(encoder, 4096, true), battery, fixture(), 0.001f);
    CHECK(wheel.init().ok() && wheel.start().ok() && wheel.start().ok());
    CHECK(pwm_starts == 1 && encoder_starts == 1 && pwm_registers.enabled);
    wheel.setVelocity(100, 100);
    wheel.controlWheelISR();
    CHECK(wheel.getControlSample().valid && pwm_registers.compare > 0);
    wheel.stop();
    CHECK(!pwm_registers.enabled && !encoder_registers.enabled && pwm_registers.compare == 0);
    const auto writes = hardware_writes;
    wheel.checkForwardDirection(0.5f);
    wheel.controlWheelISR();
    CHECK(hardware_writes == writes);
    CHECK(wheel.start().ok());
    wheel.stop();
    return 0;
}
