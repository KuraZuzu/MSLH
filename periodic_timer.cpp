#include "periodic_timer.h"

namespace {
class InterruptGuard {
public:
    InterruptGuard() : _primask(__get_PRIMASK()) { __disable_irq(); }
    ~InterruptGuard() { __set_PRIMASK(_primask); }
private:
    uint32_t _primask;
};
}  // namespace

mslh::PeriodicTimer* mslh::PeriodicTimer::_active = nullptr;

HAL_StatusTypeDef mslh::PeriodicTimer::startImpl(Callback callback, void* context) {
    InterruptGuard guard;
    if (_running) return HAL_BUSY;
    // Check software state before touching registers: MX_TIMx_Init may not
    // have run yet, so Instance can still be null.
    if (_timer.Instance == nullptr || _timer.State == HAL_TIM_STATE_RESET)
        return HAL_ERROR;
    for (auto* timer = _active; timer != nullptr; timer = timer->_next) {
        if (timer->_timer.Instance == _timer.Instance) return HAL_BUSY;
    }
    if (_timer.State != HAL_TIM_STATE_READY ||
        (_timer.Instance->CR1 & TIM_CR1_CEN) != 0 ||
        (_timer.Instance->DIER & TIM_IT_UPDATE) != 0) return HAL_BUSY;

    // Publish the complete callback before enabling the interrupt. CubeMX's
    // timer initialization can leave UIF set; the first sample must wait for
    // a full period instead of running immediately with an invalid delta.
    _callback = callback;
    _context = context;
    _next = _active;
    _active = this;
    _running = true;
    __HAL_TIM_SET_COUNTER(&_timer, 0);
    __HAL_TIM_CLEAR_FLAG(&_timer, TIM_FLAG_UPDATE);
    const auto status = HAL_TIM_Base_Start_IT(&_timer);
    if (status != HAL_OK) stop();
    return status;
}

void mslh::PeriodicTimer::stop() {
    InterruptGuard guard;
    if (!_running) return;
    HAL_TIM_Base_Stop_IT(&_timer);
    __HAL_TIM_CLEAR_FLAG(&_timer, TIM_FLAG_UPDATE);
    auto** entry = &_active;
    while (*entry != this) entry = &(*entry)->_next;
    *entry = _next;
    _next = nullptr;
    _callback = nullptr;
    _context = nullptr;
    _running = false;
}

void mslh::PeriodicTimer::dispatchPeriodElapsed(TIM_HandleTypeDef* timer) {
    if (timer == nullptr) return;
    for (auto* entry = _active; entry != nullptr; entry = entry->_next) {
        if (&entry->_timer == timer) {
            entry->_callback(entry->_context);
            return;
        }
    }
}
