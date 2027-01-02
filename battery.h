#ifndef BATTERY_H
#define BATTERY_H

#include "analog_in_dma_stream.h"
#include "mslh_types.h"
#include "parameter_validation.h"

namespace mslh {
class Battery {
   public:
    Battery(AnalogInDMAStream analogin_dma_stream, float32_t adc_ratio,
            float32_t adc_reference_volts)
        : _analogin_dma_stream(analogin_dma_stream), _adc_ratio(adc_ratio),
          _adc_reference_volts(adc_reference_volts) {}

    ConfigurationStatus configurationStatus() const {
        const auto ratio = checkParameter(_adc_ratio, "battery.adc_ratio", 0.0f, false, 1.0f);
        if (!ratio.ok()) return ratio;
        return checkParameter(_adc_reference_volts, "battery.adc_reference_volts");
    }

    [[nodiscard]] ConfigurationStatus init() {
        const auto status = configurationStatus();
        if (!status.ok()) return status;
        _analogin_dma_stream.init();
        return {};
    }

    inline float32_t readVoltage() {
        if (!configurationStatus().ok()) return 0.0f;
        return _adc_reference_volts * static_cast<float32_t>(_analogin_dma_stream.read()) / 0x0FFF / _adc_ratio;
    }

   private:
    AnalogInDMAStream _analogin_dma_stream;
    const float32_t _adc_ratio;  // 0 ~ 1.0（バッテリ電圧を監視するADC分圧比率）
    const float32_t _adc_reference_volts;
};

}  // namespace mslh

#endif /* BATTERY_H */
