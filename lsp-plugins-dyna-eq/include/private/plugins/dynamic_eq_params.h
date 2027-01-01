#ifndef PRIVATE_PLUGINS_DYNAMIC_EQ_PARAMS_H_
#define PRIVATE_PLUGINS_DYNAMIC_EQ_PARAMS_H_

#include <vector>
#include <cstdint>
#include <lsp-plug.in/dsp-units/filters/common.h>

namespace lsp
{
    namespace dynamic_eq
    {
        struct band_params
        {
            // Final LSP filter type after the UI's type/mode selection is decoded.
            lsp::dspu::filter_type_t filter_type = lsp::dspu::FLT_BT_RLC_BELL;
            std::uint32_t filter_slope = 1;
            float frequency_hz = 1000.0f;
            float gain_db = 0.0f;
            float q = 1.0f;
            float width_octaves = 4.0f;
            float threshold_db = 0.0f;
            float attack_ms = 10.0f;
            float release_ms = 100.0f;
            float ratio = 1.0f;
            std::uint32_t detector_mode = 0; // Peak, RMS, matching LSP Compressor
            std::uint32_t detector_source = 0; // 0: internal feed-forward, 1: external
            std::uint32_t sidechain_hpf_slope = 0; // 0: off, otherwise 12 dB/oct steps
            float sidechain_hpf_hz = 20.0f;
            std::uint32_t sidechain_lpf_slope = 0; // 0: off, otherwise 12 dB/oct steps
            float sidechain_lpf_hz = 20000.0f;
            bool dynamic_enabled = false;
            bool spectral_enabled = false;
            // Higher values make smaller spectral peaks/overlaps trigger.
            float spectral_sensitivity = 50.0f;
            bool enabled = false;
        };

        struct EqParams
        {
            std::vector<band_params> bands;
        };
    }
}

#endif
