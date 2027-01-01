#ifndef PRIVATE_PLUGINS_DYNAMIC_EQ_DSP_H_
#define PRIVATE_PLUGINS_DYNAMIC_EQ_DSP_H_

#include <private/plugins/dynamic_eq_params.h>

#include <lsp-plug.in/common/status.h>
#include <lsp-plug.in/dsp-units/dynamics/Compressor.h>
#include <lsp-plug.in/dsp-units/filters/DynamicFilters.h>
#include <lsp-plug.in/dsp-units/filters/Equalizer.h>
#include <lsp-plug.in/dsp-units/util/Sidechain.h>
#include <lsp-plug.in/dsp-units/util/SpectralSplitter.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace lsp
{
    namespace dynamic_eq
    {
        namespace dsp
        {
            /**
             * Eight-band LSP DynamicFilters/Compressor processor.
             *
             * The two audio channels have independent filter memories. Each
             * band's detector is linked across L/R by taking the larger
             * band-limited magnitude, then applying the same compressor gain
             * to both channels. The mono entry point uses the same DSP path
             * with only the left channel active.
             *
             * Call setSampleRate() only while processing is stopped. Parameter
             * setters have one control-thread writer; process() consumes their
             * lock-free snapshots and updates LSP DSP objects on the audio
             * thread. All DSP-unit allocation happens in the constructor.
             */
            class DynamicFilterBank
            {
            public:
                static constexpr std::size_t MAX_BANDS = 8;
                static constexpr std::size_t SPECTRAL_RANK = 10;
                static constexpr std::size_t SPECTRAL_SIZE = 1U << SPECTRAL_RANK;

                explicit DynamicFilterBank(float sample_rate = 48000.0f) noexcept;
                DynamicFilterBank(const DynamicFilterBank &) = delete;
                DynamicFilterBank &operator=(const DynamicFilterBank &) = delete;

                bool initialized() const noexcept { return initialized_; }
                bool setSampleRate(float sample_rate) noexcept;
                bool setBandParams(std::size_t band_index, const band_params &params) noexcept;
                bool setAllBandsParams(const EqParams &params) noexcept;
                bool getBandParams(std::size_t band_index, band_params &params) const noexcept;
                bool bandFrequencyResponse(std::size_t band_index,
                                           const float *frequencies,
                                           float *magnitude,
                                           std::size_t count) noexcept;
                float bandCurrentGainDb(std::size_t band_index) const noexcept;

                void process(const float *input, float *output, std::size_t samples) noexcept;
                void processStereo(const float *left_input, const float *right_input,
                                   float *left_output, float *right_output,
                                   std::size_t samples) noexcept;
                void processSidechain(const float *input, const float *sidechain,
                                      float *output, std::size_t samples) noexcept;
                void processStereoSidechain(const float *left_input, const float *right_input,
                                            const float *left_sidechain,
                                            const float *right_sidechain,
                                            float *left_output, float *right_output,
                                            std::size_t samples) noexcept;
                void processInterleaved(const float *input, float *output,
                                        std::size_t frames) noexcept;

                float sampleRate() const noexcept { return sample_rate_; }
                std::size_t latency() const noexcept
                {
                    return spectral_splitters_[0].latency();
                }

            private:
                static constexpr std::size_t CHANNELS = 2;
                static constexpr std::size_t MAX_BLOCK = 256;
                static constexpr float CROSSFADE_MILLISECONDS = 20.0f;

                struct AtomicBandParams
                {
                    std::atomic<std::uint32_t> sequence{0};
                    std::atomic<std::uint32_t> filter_type{0};
                    std::atomic<std::uint32_t> filter_slope{0};
                    std::atomic<std::uint32_t> frequency_hz{0};
                    std::atomic<std::uint32_t> gain_db{0};
                    std::atomic<std::uint32_t> q{0};
                    std::atomic<std::uint32_t> width_octaves{0};
                    std::atomic<std::uint32_t> threshold_db{0};
                    std::atomic<std::uint32_t> attack_ms{0};
                    std::atomic<std::uint32_t> release_ms{0};
                    std::atomic<std::uint32_t> ratio{0};
                    std::atomic<std::uint32_t> detector_mode{0};
                    std::atomic<std::uint32_t> detector_source{0};
                    std::atomic<std::uint32_t> sidechain_hpf_slope{0};
                    std::atomic<std::uint32_t> sidechain_hpf_hz{0};
                    std::atomic<std::uint32_t> sidechain_lpf_slope{0};
                    std::atomic<std::uint32_t> sidechain_lpf_hz{0};
                    std::atomic<std::uint32_t> dynamic_enabled{0};
                    std::atomic<std::uint32_t> spectral_enabled{0};
                    std::atomic<std::uint32_t> spectral_sensitivity{0};
                    std::atomic<std::uint32_t> enabled{0};
                };

                struct SpectralState
                {
                    std::array<float, SPECTRAL_SIZE> sidechain_magnitude{};
                    std::array<std::array<float, SPECTRAL_SIZE>, MAX_BANDS> gain_db{};
                    float *output = nullptr;
                    bool sidechain_ready = false;
                };

                struct SpectralCallbackContext
                {
                    SpectralState *state = nullptr;
                    bool is_sidechain = false;
                };

                struct ChannelState
                {
                    std::array<lsp::dspu::DynamicFilters, 2> detector;
                    std::array<lsp::dspu::DynamicFilters, 2> equalizer;
                    std::array<std::array<lsp::dspu::Equalizer, 2>, MAX_BANDS> sidechain_eq;
                };

                static_assert(std::atomic<std::uint32_t>::is_always_lock_free,
                              "Audio parameter transport requires lock-free 32-bit atomics");

                std::array<AtomicBandParams, MAX_BANDS> params_{};
                std::atomic<std::uint32_t> params_sequence_{0};
                std::array<band_params, MAX_BANDS> cached_params_{};
                std::array<bool, MAX_BANDS> cache_valid_{};
                std::array<std::size_t, MAX_BANDS> active_filter_{};
                std::array<bool, MAX_BANDS> crossfade_active_{};
                std::array<std::size_t, MAX_BANDS> crossfade_position_{};
                std::array<band_params, MAX_BANDS> crossfade_target_{};
                std::array<float, MAX_BANDS> current_gain_db_{};
                std::array<ChannelState, CHANNELS> channels_;
                std::array<std::array<lsp::dspu::Compressor, 2>, MAX_BANDS> compressors_;
                std::array<std::array<lsp::dspu::Sidechain, 2>, MAX_BANDS> envelopes_;
                std::array<lsp::dspu::SpectralSplitter, CHANNELS> spectral_splitters_;
                std::array<lsp::dspu::SpectralSplitter, CHANNELS> sidechain_splitters_;
                std::array<SpectralState, CHANNELS> spectral_state_{};
                std::array<SpectralCallbackContext, CHANNELS> spectral_context_{};
                std::array<SpectralCallbackContext, CHANNELS> sidechain_context_{};
                float sample_rate_;
                std::size_t crossfade_samples_;
                bool initialized_;

                static std::uint32_t encodeFloat(float value) noexcept;
                static float decodeFloat(std::uint32_t value) noexcept;
                static bool validParams(const band_params &params, float sample_rate) noexcept;
                static bool readParams(const AtomicBandParams &source,
                                       band_params &destination) noexcept;
                static void writeParams(AtomicBandParams &destination,
                                        const band_params &source) noexcept;
                static void processSpectrum(void *object, void *subject, float *output,
                                            const float *input, std::size_t rank);
                static void processSpectralOutput(void *object, void *subject,
                                                  const float *samples,
                                                  std::size_t first,
                                                  std::size_t count);
                void processSpectrumFrame(SpectralCallbackContext &context,
                                          float *output, const float *input,
                                          std::size_t rank) noexcept;
                bool applyBandParams(std::size_t band_index,
                                     const band_params &params,
                                     std::size_t filter_slot) noexcept;
                void processChannels(const float *left_input, const float *right_input,
                                     float *left_output, float *right_output,
                                     const float *left_sidechain,
                                     const float *right_sidechain,
                                     std::size_t samples) noexcept;
            };
        }
    }
}

#endif
