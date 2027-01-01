#ifndef MSLH_PERIODIC_TIMER_H
#define MSLH_PERIODIC_TIMER_H

#include "mslh_stm32_hal.h"

namespace mslh {

// Owns a dedicated base timer's update interrupt, not the callback target.
// Constructing this object never accesses hardware. Call start() in foreground
// after MX_*_Init() and after initializing every device used by the callback.
// The target/callable must outlive this timer, or stop() must be called first.
class PeriodicTimer {
public:
    explicit PeriodicTimer(TIM_HandleTypeDef& timer) : _timer(timer) {}
    ~PeriodicTimer() { stop(); }
    PeriodicTimer(const PeriodicTimer&) = delete;
    PeriodicTimer& operator=(const PeriodicTimer&) = delete;

    // Example: timer.start<Controller, &Controller::update>(controller);
    template<class T, void (T::*Method)()>
    [[nodiscard]] HAL_StatusTypeDef start(T& target) {
        return startImpl([](void* context) {
            (static_cast<T*>(context)->*Method)();
        }, &target);
    }

    // A named, non-const lambda/functor; temporaries cannot bind to this API.
    // Example: auto tick = [&] { controller.update(); }; timer.start(tick);
    template<class Callable>
    [[nodiscard]] HAL_StatusTypeDef start(Callable& callback) {
        return startImpl([](void* context) {
            (*static_cast<Callable*>(context))();
        }, &callback);
    }

    // start()/stop() are foreground operations. Stop before destroying targets
    // or deinitializing the HAL handle. No heap allocation is used.
    void stop();

    // Call once from the application's extern "C" HAL callback.
    static void dispatchPeriodElapsed(TIM_HandleTypeDef* timer);

private:
    using Callback = void (*)(void*);
    HAL_StatusTypeDef startImpl(Callback callback, void* context);

    TIM_HandleTypeDef& _timer;
    Callback _callback = nullptr;
    void* _context = nullptr;
    PeriodicTimer* _next = nullptr;
    bool _running = false;
    static PeriodicTimer* _active;
};

}  // namespace mslh

#endif  // MSLH_PERIODIC_TIMER_H
