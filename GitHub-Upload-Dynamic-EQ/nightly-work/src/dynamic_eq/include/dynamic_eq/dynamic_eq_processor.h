#ifndef DYNAMIC_EQ_PROCESSOR_H
#define DYNAMIC_EQ_PROCESSOR_H

#include <private/plugins/dynamic_eq_params.h>
#include <private/plugins/dynamic_eq_dsp.h>

#include <cstddef>

namespace lsp
{
    namespace dynamic_eq
    {
        class DynamicEQProcessor
        {
        public:
            explicit DynamicEQProcessor(float sample_rate = 48000.0f) noexcept;

            bool initialized() const noexcept { return filter_bank_.initialized(); }
            void process(const float *input, float *output, std::size_t samples) noexcept;
            void processStereo(const float *left_input, const float *right_input,
                               float *left_output, float *right_output,
                               std::size_t samples) noexcept;
            void processInterleaved(const float *input, float *output,
                                    std::size_t frames) noexcept;
            bool setSampleRate(float sample_rate) noexcept;
            bool setParams(const EqParams &params) noexcept;

        private:
            dsp::DynamicFilterBank filter_bank_;
        };
    }
}

#endif
