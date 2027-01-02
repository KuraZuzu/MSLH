#ifndef MSLH_PARAMETER_VALIDATION_H
#define MSLH_PARAMETER_VALIDATION_H

#include <limits>

#if defined(__FAST_MATH__) || (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ > 0)
#error "mslh parameter validation requires NaN/Inf checks; disable fast-math and finite-math-only"
#endif

namespace mslh {

// A required value starts unset. Zero remains an explicit, meaningful setting.
inline constexpr float UNSET_PARAMETER = std::numeric_limits<float>::quiet_NaN();

enum class ConfigurationError { None, MissingParameter, InvalidParameter };

struct ConfigurationStatus {
    ConfigurationError error = ConfigurationError::None;
    const char* parameter = "";

    constexpr bool ok() const { return error == ConfigurationError::None; }
};

constexpr bool finite(float value) {
    return value == value && value <= std::numeric_limits<float>::max() &&
           value >= -std::numeric_limits<float>::max();
}

constexpr ConfigurationStatus checkParameter(float value, const char* name,
    float minimum = 0.0f, bool allow_minimum = false,
    float maximum = std::numeric_limits<float>::max()) {
    if (value != value) return {ConfigurationError::MissingParameter, name};
    // Check NaN before ordered comparisons: older embedded compilers reject
    // ordered comparisons with NaN during constant evaluation.
    if (!finite(value) || (allow_minimum ? value < minimum : value <= minimum) || value > maximum)
        return {ConfigurationError::InvalidParameter, name};
    return {};
}

}  // namespace mslh

#endif  // MSLH_PARAMETER_VALIDATION_H
