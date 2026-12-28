#include "dynamic_eq_processor.h"

namespace lsp
{
    namespace dynamic_eq
    {
        DynamicEQProcessor::DynamicEQProcessor(float sample_rate) noexcept
            : filter_bank_(sample_rate)
        {
        }

        void DynamicEQProcessor::process(const float *input, float *output,
                                         std::size_t samples) noexcept
        {
            filter_bank_.process(input, output, samples);
        }

        void DynamicEQProcessor::processStereo(const float *left_input,
                                               const float *right_input,
                                               float *left_output,
                                               float *right_output,
                                               std::size_t samples) noexcept
        {
            filter_bank_.processStereo(left_input, right_input,
                                       left_output, right_output, samples);
        }

        void DynamicEQProcessor::processInterleaved(const float *input, float *output,
                                                    std::size_t frames) noexcept
        {
            filter_bank_.processInterleaved(input, output, frames);
        }

        bool DynamicEQProcessor::setSampleRate(float sample_rate) noexcept
        {
            return filter_bank_.setSampleRate(sample_rate);
        }

        bool DynamicEQProcessor::setParams(const EqParams &params) noexcept
        {
            return filter_bank_.setAllBandsParams(params);
        }
    }
}
