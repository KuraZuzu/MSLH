#include "mslh.h"

static_assert(mslh::WheelModel{0.065825f, 0.01225f, 42.0f / 13.0f,
                              1.07f, 0.00198f, 0.0019767044f}.valid());

// Compile the complete public single-wheel API from installed headers only.
void wheel_api_consumer(mslh::Motor motor, mslh::Encoder encoder,
                        mslh::Battery& battery, mslh::WheelControlParams params) {
    mslh::WheelController wheel(motor, encoder, battery, params, 0.001f);
    if (!wheel.start().ok()) return;
    wheel.setVelocity(500.0f, 500.0f);
    wheel.controlWheelISR();
    const mslh::WheelControlSample sample = wheel.getControlSample();
    (void)sample;
    wheel.setVelocity(500.0f, 0.0f);
    wheel.controlWheelISR();
    wheel.stop();
}
