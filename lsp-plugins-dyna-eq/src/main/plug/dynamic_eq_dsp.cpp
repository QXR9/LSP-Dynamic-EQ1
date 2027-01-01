#include <private/plugins/dynamic_eq_dsp.h>

#include <lsp-plug.in/dsp/dsp.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace lsp
{
    namespace dynamic_eq
    {
        namespace dsp
        {
            namespace
            {
                constexpr float MIN_RELEASE_THRESHOLD = 1.0e-9f;

                float dbToAmplitude(float db) noexcept
                {
                    return std::pow(10.0f, db / 20.0f);
                }

                bool sameParams(const band_params &a, const band_params &b) noexcept
                {
                    return a.filter_type == b.filter_type &&
                           a.filter_slope == b.filter_slope &&
                           a.frequency_hz == b.frequency_hz &&
                           a.gain_db == b.gain_db &&
                           a.q == b.q &&
                           a.width_octaves == b.width_octaves &&
                           a.threshold_db == b.threshold_db &&
                           a.attack_ms == b.attack_ms &&
                           a.release_ms == b.release_ms &&
                           a.ratio == b.ratio &&
                           a.detector_mode == b.detector_mode &&
                           a.detector_source == b.detector_source &&
                           a.sidechain_hpf_slope == b.sidechain_hpf_slope &&
                           a.sidechain_hpf_hz == b.sidechain_hpf_hz &&
                           a.sidechain_lpf_slope == b.sidechain_lpf_slope &&
                           a.sidechain_lpf_hz == b.sidechain_lpf_hz &&
                           a.dynamic_enabled == b.dynamic_enabled &&
                           a.spectral_enabled == b.spectral_enabled &&
                           a.spectral_sensitivity == b.spectral_sensitivity &&
                           a.enabled == b.enabled;
                }

                bool filterHasWidth(lsp::dspu::filter_type_t type) noexcept
                {
                    switch (type)
                    {
                        case lsp::dspu::FLT_BT_RLC_BANDPASS:
                        case lsp::dspu::FLT_MT_RLC_BANDPASS:
                        case lsp::dspu::FLT_BT_BWC_BANDPASS:
                        case lsp::dspu::FLT_MT_BWC_BANDPASS:
                        case lsp::dspu::FLT_BT_LRX_BANDPASS:
                        case lsp::dspu::FLT_MT_LRX_BANDPASS:
                        case lsp::dspu::FLT_BT_RLC_LADDERPASS:
                        case lsp::dspu::FLT_MT_RLC_LADDERPASS:
                        case lsp::dspu::FLT_BT_RLC_LADDERREJ:
                        case lsp::dspu::FLT_MT_RLC_LADDERREJ:
                        case lsp::dspu::FLT_BT_BWC_LADDERPASS:
                        case lsp::dspu::FLT_MT_BWC_LADDERPASS:
                        case lsp::dspu::FLT_BT_BWC_LADDERREJ:
                        case lsp::dspu::FLT_MT_BWC_LADDERREJ:
                        case lsp::dspu::FLT_BT_LRX_LADDERPASS:
                        case lsp::dspu::FLT_MT_LRX_LADDERPASS:
                        case lsp::dspu::FLT_BT_LRX_LADDERREJ:
                        case lsp::dspu::FLT_MT_LRX_LADDERREJ:
                        case lsp::dspu::FLT_DR_APO_LADDERPASS:
                        case lsp::dspu::FLT_DR_APO_LADDERREJ:
                            return true;
                        default:
                            return false;
                    }
                }
            }

            DynamicFilterBank::DynamicFilterBank(float sample_rate) noexcept
                : sample_rate_(std::isfinite(sample_rate) &&
                               sample_rate >= 8000.0f &&
                               sample_rate <= 384000.0f ? sample_rate : 48000.0f),
                  crossfade_samples_(static_cast<std::size_t>(
                      sample_rate_ * CROSSFADE_MILLISECONDS / 1000.0f)),
                  initialized_(true)
            {
                lsp::dsp::init();

                for (std::size_t i = 0; i < MAX_BANDS; ++i)
                    writeParams(params_[i], band_params{});

                // The spectral splitters are always active so changing the
                // per-band Spectral switches never changes plugin latency.
                // LSP allocates their frame and FFT buffers here, not on audio.
                for (std::size_t channel = 0; channel < CHANNELS; ++channel)
                {
                    spectral_context_[channel] = { &spectral_state_[channel], false };
                    sidechain_context_[channel] = { &spectral_state_[channel], true };
                    if ((spectral_splitters_[channel].init(SPECTRAL_RANK, 1) != STATUS_OK) ||
                        (sidechain_splitters_[channel].init(SPECTRAL_RANK, 1) != STATUS_OK) ||
                        (spectral_splitters_[channel].bind(
                            0, this, &spectral_context_[channel],
                            processSpectrum, processSpectralOutput) != STATUS_OK) ||
                        (sidechain_splitters_[channel].bind(
                            0, this, &sidechain_context_[channel],
                            processSpectrum, nullptr) != STATUS_OK))
                    {
                        initialized_ = false;
                        return;
                    }
                }

                for (ChannelState &channel : channels_)
                {
                    for (std::size_t slot = 0; slot < 2; ++slot)
                    {
                        if ((channel.detector[slot].init(MAX_BANDS) != STATUS_OK) ||
                            (channel.equalizer[slot].init(MAX_BANDS) != STATUS_OK))
                        {
                            initialized_ = false;
                            return;
                        }
                        channel.detector[slot].set_sample_rate(static_cast<std::size_t>(sample_rate_));
                        channel.equalizer[slot].set_sample_rate(static_cast<std::size_t>(sample_rate_));
                    }
                    for (auto &band_eq : channel.sidechain_eq)
                        for (lsp::dspu::Equalizer &eq : band_eq)
                        {
                            eq.construct();
                            if (!eq.init(2, 12))
                            {
                                initialized_ = false;
                                return;
                            }
                            eq.set_mode(lsp::dspu::EQM_IIR);
                            eq.set_sample_rate(static_cast<std::size_t>(sample_rate_));
                        }
                }

                for (std::size_t i = 0; i < MAX_BANDS; ++i)
                {
                    for (std::size_t slot = 0; slot < 2; ++slot)
                    {
                        lsp::dspu::Compressor &compressor = compressors_[i][slot];
                        compressor.set_sample_rate(static_cast<std::size_t>(sample_rate_));
                        compressor.set_mode(lsp::dspu::CM_DOWNWARD);
                        compressor.set_threshold(dbToAmplitude(0.0f), MIN_RELEASE_THRESHOLD);
                        compressor.set_timings(10.0f, 100.0f);
                        compressor.set_ratio(1.0f);
                        compressor.set_knee(1.0f);
                        if (!envelopes_[i][slot].init(1, 200.0f))
                            initialized_ = false;
                        envelopes_[i][slot].set_sample_rate(
                            static_cast<std::size_t>(sample_rate_));
                        envelopes_[i][slot].set_reactivity(10.0f);
                        envelopes_[i][slot].set_mode(lsp::dspu::SCM_PEAK);
                    }
                }

                for (std::size_t i = 0; i < MAX_BANDS; ++i)
                {
                    if (!applyBandParams(i, band_params{}, 0) ||
                        !applyBandParams(i, band_params{}, 1))
                    {
                        initialized_ = false;
                        return;
                    }
                    cached_params_[i] = band_params{};
                    cache_valid_[i] = true;
                }
            }

            std::uint32_t DynamicFilterBank::encodeFloat(float value) noexcept
            {
                std::uint32_t bits = 0;
                static_assert(sizeof(bits) == sizeof(value), "float must be 32-bit");
                std::memcpy(&bits, &value, sizeof(bits));
                return bits;
            }

            float DynamicFilterBank::decodeFloat(std::uint32_t value) noexcept
            {
                float result = 0.0f;
                std::memcpy(&result, &value, sizeof(result));
                return result;
            }

            bool DynamicFilterBank::validParams(const band_params &params,
                                                float sample_rate) noexcept
            {
                return std::isfinite(params.frequency_hz) &&
                       std::isfinite(params.gain_db) &&
                       std::isfinite(params.q) &&
                       std::isfinite(params.width_octaves) &&
                       std::isfinite(params.threshold_db) &&
                       std::isfinite(params.attack_ms) &&
                       std::isfinite(params.release_ms) &&
                       std::isfinite(params.ratio) &&
                       params.frequency_hz >= 20.0f &&
                       params.frequency_hz <= sample_rate * 0.49f &&
                       params.filter_type <= lsp::dspu::FLT_K_WEIGHTED &&
                       params.filter_slope >= 1 && params.filter_slope <= 8 &&
                       params.gain_db >= -36.0f && params.gain_db <= 36.0f &&
                       params.q >= 0.0f && params.q <= 100.0f &&
                       params.width_octaves >= 0.0f && params.width_octaves <= 12.0f &&
                       params.threshold_db >= -90.0f && params.threshold_db <= 12.0f &&
                       params.attack_ms >= 0.1f && params.attack_ms <= 5000.0f &&
                        params.release_ms >= 1.0f && params.release_ms <= 10000.0f &&
                       params.ratio >= 1.0f && params.ratio <= 20.0f &&
                       params.detector_mode <= 1U &&
                       params.detector_source <= 1U &&
                       params.sidechain_hpf_slope <= 4U &&
                       params.sidechain_lpf_slope <= 4U &&
                       std::isfinite(params.sidechain_hpf_hz) &&
                       std::isfinite(params.sidechain_lpf_hz) &&
                       params.sidechain_hpf_hz >= 20.0f &&
                       params.sidechain_hpf_hz <= sample_rate * 0.49f &&
                        params.sidechain_lpf_hz >= 20.0f &&
                        params.sidechain_lpf_hz <= sample_rate * 0.49f &&
                        std::isfinite(params.spectral_sensitivity) &&
                        params.spectral_sensitivity >= 0.0f &&
                        params.spectral_sensitivity <= 100.0f;
            }

            void DynamicFilterBank::writeParams(AtomicBandParams &destination,
                                                const band_params &source) noexcept
            {
                // Single writer: odd means an update is in flight; even is stable.
                destination.sequence.fetch_add(1, std::memory_order_seq_cst);
                destination.filter_type.store(static_cast<std::uint32_t>(source.filter_type),
                                              std::memory_order_seq_cst);
                destination.filter_slope.store(source.filter_slope,
                                               std::memory_order_seq_cst);
                destination.frequency_hz.store(encodeFloat(source.frequency_hz),
                                               std::memory_order_seq_cst);
                destination.gain_db.store(encodeFloat(source.gain_db),
                                          std::memory_order_seq_cst);
                destination.q.store(encodeFloat(source.q), std::memory_order_seq_cst);
                destination.width_octaves.store(encodeFloat(source.width_octaves),
                                                std::memory_order_seq_cst);
                destination.threshold_db.store(encodeFloat(source.threshold_db),
                                               std::memory_order_seq_cst);
                destination.attack_ms.store(encodeFloat(source.attack_ms),
                                            std::memory_order_seq_cst);
                destination.release_ms.store(encodeFloat(source.release_ms),
                                             std::memory_order_seq_cst);
                destination.ratio.store(encodeFloat(source.ratio),
                                        std::memory_order_seq_cst);
                destination.detector_mode.store(source.detector_mode,
                                                std::memory_order_seq_cst);
                destination.detector_source.store(source.detector_source,
                                                  std::memory_order_seq_cst);
                destination.sidechain_hpf_slope.store(source.sidechain_hpf_slope,
                                                       std::memory_order_seq_cst);
                destination.sidechain_hpf_hz.store(encodeFloat(source.sidechain_hpf_hz),
                                                    std::memory_order_seq_cst);
                destination.sidechain_lpf_slope.store(source.sidechain_lpf_slope,
                                                       std::memory_order_seq_cst);
                destination.sidechain_lpf_hz.store(encodeFloat(source.sidechain_lpf_hz),
                                                    std::memory_order_seq_cst);
                destination.dynamic_enabled.store(source.dynamic_enabled ? 1U : 0U,
                                                  std::memory_order_seq_cst);
                destination.spectral_enabled.store(source.spectral_enabled ? 1U : 0U,
                                                   std::memory_order_seq_cst);
                destination.spectral_sensitivity.store(
                    encodeFloat(source.spectral_sensitivity), std::memory_order_seq_cst);
                destination.enabled.store(source.enabled ? 1U : 0U,
                                          std::memory_order_seq_cst);
                destination.sequence.fetch_add(1, std::memory_order_seq_cst);
            }

            bool DynamicFilterBank::readParams(const AtomicBandParams &source,
                                               band_params &destination) noexcept
            {
                const std::uint32_t before =
                    source.sequence.load(std::memory_order_seq_cst);
                if ((before & 1U) != 0U)
                    return false;

                destination.filter_type = static_cast<lsp::dspu::filter_type_t>(
                    source.filter_type.load(std::memory_order_seq_cst));
                destination.filter_slope =
                    source.filter_slope.load(std::memory_order_seq_cst);
                destination.frequency_hz =
                    decodeFloat(source.frequency_hz.load(std::memory_order_seq_cst));
                destination.gain_db =
                    decodeFloat(source.gain_db.load(std::memory_order_seq_cst));
                destination.q = decodeFloat(source.q.load(std::memory_order_seq_cst));
                destination.width_octaves =
                    decodeFloat(source.width_octaves.load(std::memory_order_seq_cst));
                destination.threshold_db =
                    decodeFloat(source.threshold_db.load(std::memory_order_seq_cst));
                destination.attack_ms =
                    decodeFloat(source.attack_ms.load(std::memory_order_seq_cst));
                destination.release_ms =
                    decodeFloat(source.release_ms.load(std::memory_order_seq_cst));
                destination.ratio =
                    decodeFloat(source.ratio.load(std::memory_order_seq_cst));
                destination.detector_mode =
                    source.detector_mode.load(std::memory_order_seq_cst);
                destination.detector_source =
                    source.detector_source.load(std::memory_order_seq_cst);
                destination.sidechain_hpf_slope =
                    source.sidechain_hpf_slope.load(std::memory_order_seq_cst);
                destination.sidechain_hpf_hz =
                    decodeFloat(source.sidechain_hpf_hz.load(std::memory_order_seq_cst));
                destination.sidechain_lpf_slope =
                    source.sidechain_lpf_slope.load(std::memory_order_seq_cst);
                destination.sidechain_lpf_hz =
                    decodeFloat(source.sidechain_lpf_hz.load(std::memory_order_seq_cst));
                destination.dynamic_enabled =
                    source.dynamic_enabled.load(std::memory_order_seq_cst) != 0U;
                destination.spectral_enabled =
                    source.spectral_enabled.load(std::memory_order_seq_cst) != 0U;
                destination.spectral_sensitivity =
                    decodeFloat(source.spectral_sensitivity.load(std::memory_order_seq_cst));
                destination.enabled =
                    source.enabled.load(std::memory_order_seq_cst) != 0U;

                const std::uint32_t after =
                    source.sequence.load(std::memory_order_seq_cst);
                return before == after && (after & 1U) == 0U;
            }

            void DynamicFilterBank::processSpectrum(void *object, void *subject,
                                                    float *output, const float *input,
                                                    std::size_t rank)
            {
                DynamicFilterBank *self = static_cast<DynamicFilterBank *>(object);
                SpectralCallbackContext &context =
                    *static_cast<SpectralCallbackContext *>(subject);
                self->processSpectrumFrame(context, output, input, rank);
            }

            void DynamicFilterBank::processSpectralOutput(void *object, void *subject,
                                                          const float *samples,
                                                          std::size_t first,
                                                          std::size_t count)
            {
                (void)object;
                SpectralCallbackContext &context =
                    *static_cast<SpectralCallbackContext *>(subject);
                if (context.state == nullptr || context.state->output == nullptr)
                    return;
                std::copy(samples, samples + count, context.state->output + first);
            }

            void DynamicFilterBank::processSpectrumFrame(
                SpectralCallbackContext &context, float *output,
                const float *input, std::size_t rank) noexcept
            {
                SpectralState &state = *context.state;
                const std::size_t size = std::size_t(1) << rank;
                const std::size_t bins = size / 2 + 1;

                // Packed complex FFT data has two floats per bin. Keep a copy
                // so untouched bins retain their phase exactly.
                std::copy(input, input + size * 2, output);
                if (context.is_sidechain)
                {
                    lsp::dsp::pcomplex_mod(state.sidechain_magnitude.data(), input, size);
                    state.sidechain_ready = true;
                    return;
                }

                std::array<float, SPECTRAL_SIZE> magnitude{};
                lsp::dsp::pcomplex_mod(magnitude.data(), input, size);
                const float bin_hz = sample_rate_ / static_cast<float>(size);
                const float frame_seconds =
                    static_cast<float>(size / 2) / sample_rate_;
                float sensitivity[MAX_BANDS]{};
                float attack_step[MAX_BANDS]{};
                float release_step[MAX_BANDS]{};
                for (std::size_t band = 0; band < MAX_BANDS; ++band)
                {
                    const band_params &params = cached_params_[band];
                    sensitivity[band] = params.spectral_sensitivity;
                    attack_step[band] = 1.0f - std::exp(
                        -frame_seconds / std::max(0.0001f, params.attack_ms * 0.001f));
                    release_step[band] = 1.0f - std::exp(
                        -frame_seconds / std::max(0.001f, params.release_ms * 0.001f));
                }

                for (std::size_t bin = 1; bin + 1 < bins; ++bin)
                {
                    const float frequency = static_cast<float>(bin) * bin_hz;
                    float combined_reduction_db = 0.0f;
                    for (std::size_t band = 0; band < MAX_BANDS; ++band)
                    {
                        const band_params &params = cached_params_[band];
                        float desired_reduction_db = 0.0f;
                        if (params.enabled && params.spectral_enabled)
                        {
                            // The EQ band's center/Q define the spectral
                            // search window; the equalizer filter type itself
                            // remains independent of this detector.
                            const float half_width = std::max(
                                bin_hz, params.frequency_hz /
                                    (2.0f * std::max(0.25f, params.q)));
                            const float distance = std::fabs(frequency - params.frequency_hz);
                            if (distance < half_width)
                            {
                                const float edge = std::clamp(
                                    1.0f - distance / half_width, 0.0f, 1.0f);
                                const float weight = edge * edge * (3.0f - 2.0f * edge);
                                const float target_mag = std::max(magnitude[bin], 1.0e-12f);

                                if ((params.detector_source == 1U) &&
                                    state.sidechain_ready)
                                {
                                    float sidechain_mag =
                                        std::max(state.sidechain_magnitude[bin], 1.0e-12f);
                                    // Apply the existing sidechain HPF/LPF
                                    // settings as smooth spectral slopes.
                                    if ((params.sidechain_hpf_slope > 0U) &&
                                        (frequency < params.sidechain_hpf_hz))
                                    {
                                        const float octaves = std::log2(
                                            params.sidechain_hpf_hz / frequency);
                                        sidechain_mag *= dbToAmplitude(
                                            -12.0f * params.sidechain_hpf_slope * octaves);
                                    }
                                    if ((params.sidechain_lpf_slope > 0U) &&
                                        (frequency > params.sidechain_lpf_hz))
                                    {
                                        const float octaves = std::log2(
                                            frequency / params.sidechain_lpf_hz);
                                        sidechain_mag *= dbToAmplitude(
                                            -12.0f * params.sidechain_lpf_slope * octaves);
                                    }

                                    // Both signals must contain energy here.
                                    // Sensitivity lowers the required
                                    // sidechain-over-target level difference.
                                    if ((target_mag > 1.0e-6f) &&
                                        (sidechain_mag > 1.0e-6f))
                                    {
                                        const float difference_db = 20.0f * std::log10(
                                            sidechain_mag / target_mag);
                                        const float threshold_db =
                                            12.0f - sensitivity[band] * 0.24f;
                                        desired_reduction_db = std::clamp(
                                            (difference_db - threshold_db) * 0.5f *
                                                weight,
                                            0.0f, 12.0f);
                                    }
                                }
                                else
                                {
                                    // Compare each bin with nearby spectral
                                    // energy. A narrow excess is treated as a
                                    // resonance; broad tonal balance is not.
                                    float neighbors = 0.0f;
                                    std::size_t neighbor_count = 0;
                                    for (std::size_t delta = 2; delta <= 8; ++delta)
                                    {
                                        if (bin >= delta)
                                        {
                                            neighbors += magnitude[bin - delta];
                                            ++neighbor_count;
                                        }
                                        if (bin + delta < bins)
                                        {
                                            neighbors += magnitude[bin + delta];
                                            ++neighbor_count;
                                        }
                                    }
                                    const float local_floor = std::max(
                                        neighbors / std::max<std::size_t>(1, neighbor_count),
                                        1.0e-12f);
                                    const float prominence_db = 20.0f * std::log10(
                                        target_mag / local_floor);
                                    const float threshold_db =
                                        (100.0f - sensitivity[band]) * 0.18f;
                                    desired_reduction_db = std::clamp(
                                        (prominence_db - threshold_db) * 0.5f * weight,
                                        0.0f, 12.0f);
                                }
                            }
                        }

                        float &current_db = state.gain_db[band][bin];
                        const float step = (desired_reduction_db > -current_db)
                            ? attack_step[band] : release_step[band];
                        current_db += (-desired_reduction_db - current_db) * step;
                        combined_reduction_db += current_db;
                    }

                    const float gain = dbToAmplitude(
                        std::max(-24.0f, combined_reduction_db));
                    const std::size_t mirror = size - bin;
                    output[2 * bin] *= gain;
                    output[2 * bin + 1] *= gain;
                    output[2 * mirror] *= gain;
                    output[2 * mirror + 1] *= gain;
                }
            }

            bool DynamicFilterBank::applyBandParams(std::size_t band_index,
                                                    const band_params &params,
                                                    std::size_t filter_slot) noexcept
            {
                if (!initialized_ || band_index >= MAX_BANDS || filter_slot >= 2)
                    return false;

                const float half_bandwidth =
                    params.frequency_hz / (2.0f * params.q);
                lsp::dspu::filter_params_t detector{};
                detector.nType = lsp::dspu::FLT_BT_RLC_BANDPASS;
                detector.nSlope = 1;
                detector.fFreq = std::max(20.0f,
                                          params.frequency_hz - half_bandwidth);
                detector.fFreq2 = std::min(sample_rate_ * 0.49f,
                                           params.frequency_hz + half_bandwidth);
                detector.fGain = 1.0f;
                detector.fQuality = params.q;

                lsp::dspu::filter_params_t equalizer = detector;
                equalizer.nType = params.filter_type;
                equalizer.nSlope = params.filter_slope;
                const float width_ratio = std::pow(2.0f, params.width_octaves * 0.5f);
                if (filterHasWidth(params.filter_type))
                {
                    equalizer.fFreq = std::max(20.0f, params.frequency_hz / width_ratio);
                    equalizer.fFreq2 = std::min(sample_rate_ * 0.49f,
                                                params.frequency_hz * width_ratio);
                }
                else
                {
                    equalizer.fFreq = params.frequency_hz;
                    equalizer.fFreq2 = params.frequency_hz;
                }

                for (ChannelState &channel : channels_)
                {
                    channel.detector[filter_slot].set_filter_active(band_index, true);
                    channel.equalizer[filter_slot].set_filter_active(band_index, true);
                    if (!channel.detector[filter_slot].set_params(band_index, &detector) ||
                        !channel.equalizer[filter_slot].set_params(band_index, &equalizer))
                        return false;

                    lsp::dspu::filter_params_t sidechain_filter{};
                    sidechain_filter.nType = params.sidechain_hpf_slope > 0U
                        ? lsp::dspu::FLT_BT_BWC_HIPASS : lsp::dspu::FLT_NONE;
                    sidechain_filter.nSlope = params.sidechain_hpf_slope * 2U;
                    sidechain_filter.fFreq = params.sidechain_hpf_hz;
                    sidechain_filter.fFreq2 = params.sidechain_hpf_hz;
                    sidechain_filter.fGain = 1.0f;
                    sidechain_filter.fQuality = 0.0f;
                    lsp::dspu::Equalizer &sc_eq =
                        channel.sidechain_eq[band_index][filter_slot];
                    if (!sc_eq.set_params(0, &sidechain_filter))
                        return false;

                    sidechain_filter.nType = params.sidechain_lpf_slope > 0U
                        ? lsp::dspu::FLT_BT_BWC_LOPASS : lsp::dspu::FLT_NONE;
                    sidechain_filter.nSlope = params.sidechain_lpf_slope * 2U;
                    sidechain_filter.fFreq = params.sidechain_lpf_hz;
                    sidechain_filter.fFreq2 = params.sidechain_lpf_hz;
                    if (!sc_eq.set_params(1, &sidechain_filter))
                        return false;
                }

                lsp::dspu::Compressor &compressor = compressors_[band_index][filter_slot];
                compressor.set_threshold(dbToAmplitude(params.threshold_db),
                                         MIN_RELEASE_THRESHOLD);
                compressor.set_timings(params.attack_ms, params.release_ms);
                compressor.set_ratio(params.ratio);
                compressor.set_knee(1.0f);
                compressor.set_mode(lsp::dspu::CM_DOWNWARD);
                if (params.detector_mode > 1U)
                    return false;
                envelopes_[band_index][filter_slot].set_mode(
                    params.detector_mode == 0U ? lsp::dspu::SCM_PEAK : lsp::dspu::SCM_RMS);
                return true;
            }

            bool DynamicFilterBank::setSampleRate(float sample_rate) noexcept
            {
                if (!std::isfinite(sample_rate) || sample_rate < 8000.0f ||
                    sample_rate > 384000.0f)
                    return false;

                if (!initialized_)
                    return false;

                params_sequence_.fetch_add(1, std::memory_order_seq_cst);
                for (std::size_t i = 0; i < MAX_BANDS; ++i)
                {
                    band_params current;
                    if (!readParams(params_[i], current))
                        current = cache_valid_[i] ? cached_params_[i] : band_params{};
                    if (!validParams(current, sample_rate))
                    {
                        current = band_params{};
                        current.frequency_hz = std::min(1000.0f, sample_rate * 0.4f);
                    }
                    writeParams(params_[i], current);
                    cached_params_[i] = current;
                    cache_valid_[i] = false;
                }
                params_sequence_.fetch_add(1, std::memory_order_seq_cst);

                sample_rate_ = sample_rate;
                crossfade_samples_ = static_cast<std::size_t>(
                    sample_rate_ * CROSSFADE_MILLISECONDS / 1000.0f);
                for (ChannelState &channel : channels_)
                {
                    for (std::size_t slot = 0; slot < 2; ++slot)
                    {
                        channel.detector[slot].set_sample_rate(static_cast<std::size_t>(sample_rate_));
                        channel.equalizer[slot].set_sample_rate(static_cast<std::size_t>(sample_rate_));
                        channel.detector[slot].reset();
                        channel.equalizer[slot].reset();
                    }
                    for (auto &band_eq : channel.sidechain_eq)
                        for (lsp::dspu::Equalizer &eq : band_eq)
                        {
                            eq.set_sample_rate(static_cast<std::size_t>(sample_rate_));
                            eq.reset();
                        }
                }
                for (auto &band_envelopes : envelopes_)
                    for (lsp::dspu::Sidechain &envelope : band_envelopes)
                        envelope.set_sample_rate(static_cast<std::size_t>(sample_rate_));
                for (auto &band_compressors : compressors_)
                    for (lsp::dspu::Compressor &compressor : band_compressors)
                        compressor.set_sample_rate(static_cast<std::size_t>(sample_rate_));
                for (std::size_t channel = 0; channel < CHANNELS; ++channel)
                {
                    spectral_splitters_[channel].clear();
                    sidechain_splitters_[channel].clear();
                    spectral_state_[channel].sidechain_magnitude.fill(0.0f);
                    spectral_state_[channel].sidechain_ready = false;
                    for (auto &band_gain : spectral_state_[channel].gain_db)
                        band_gain.fill(0.0f);
                }

                for (std::size_t i = 0; i < MAX_BANDS; ++i)
                {
                    const band_params current = cached_params_[i];
                    if (!applyBandParams(i, current, 0) ||
                        !applyBandParams(i, current, 1))
                        return false;
                    active_filter_[i] = 0;
                    crossfade_active_[i] = false;
                    crossfade_position_[i] = 0;
                    cache_valid_[i] = true;
                }
                return true;
            }

            bool DynamicFilterBank::setBandParams(std::size_t band_index,
                                                  const band_params &params) noexcept
            {
                if (!initialized_ || band_index >= MAX_BANDS ||
                    !validParams(params, sample_rate_))
                    return false;
                params_sequence_.fetch_add(1, std::memory_order_seq_cst);
                writeParams(params_[band_index], params);
                params_sequence_.fetch_add(1, std::memory_order_seq_cst);
                return true;
            }

            bool DynamicFilterBank::setAllBandsParams(const EqParams &params) noexcept
            {
                if (!initialized_ || params.bands.size() != MAX_BANDS)
                    return false;

                for (const band_params &band : params.bands)
                    if (!validParams(band, sample_rate_))
                        return false;

                params_sequence_.fetch_add(1, std::memory_order_seq_cst);
                for (std::size_t i = 0; i < MAX_BANDS; ++i)
                    writeParams(params_[i], params.bands[i]);
                params_sequence_.fetch_add(1, std::memory_order_seq_cst);
                return true;
            }

            bool DynamicFilterBank::getBandParams(std::size_t band_index,
                                                  band_params &params) const noexcept
            {
                if (!initialized_ || band_index >= MAX_BANDS)
                    return false;
                return readParams(params_[band_index], params) &&
                        validParams(params, sample_rate_);
            }

            bool DynamicFilterBank::bandFrequencyResponse(std::size_t band_index,
                                                           const float *frequencies,
                                                           float *magnitude,
                                                           std::size_t count) noexcept
            {
                constexpr std::size_t MAX_CHART_POINTS = 640;
                if (!initialized_ || band_index >= MAX_BANDS ||
                    frequencies == nullptr || magnitude == nullptr ||
                    count == 0 || count > MAX_CHART_POINTS)
                    return false;

                const band_params &params = cached_params_[band_index];
                if (!params.enabled)
                {
                    std::fill(magnitude, magnitude + count, 1.0f);
                    return true;
                }

                std::array<float, MAX_CHART_POINTS> real{};
                std::array<float, MAX_CHART_POINTS> imaginary{};
                const std::size_t slot = active_filter_[band_index];
                const bool has_eq_filter =
                    params.filter_type != lsp::dspu::FLT_NONE;
                if (has_eq_filter &&
                    !channels_[0].equalizer[slot].freq_chart(
                        band_index, real.data(), imaginary.data(), frequencies,
                        dbToAmplitude(current_gain_db_[band_index]), count))
                    return false;

                for (std::size_t i = 0; i < count; ++i)
                {
                    float response = has_eq_filter
                        ? std::hypot(real[i], imaginary[i]) : 1.0f;
                    if (params.spectral_enabled)
                    {
                        // Reuse the live FFT gain state for the graph: this
                        // adds no analysis pass and draws the approximate cut
                        // envelope as a frequency-dependent response dip.
                        const float bin = std::clamp(
                            frequencies[i] * static_cast<float>(SPECTRAL_SIZE) /
                                sample_rate_,
                            0.0f, static_cast<float>(SPECTRAL_SIZE / 2));
                        const std::size_t lower = static_cast<std::size_t>(bin);
                        const std::size_t upper = std::min(
                            lower + 1, SPECTRAL_SIZE / 2);
                        const float fraction = bin - static_cast<float>(lower);
                        float reduction_db = 0.0f;
                        for (std::size_t channel = 0; channel < CHANNELS; ++channel)
                        {
                            const float channel_db =
                                spectral_state_[channel].gain_db[band_index][lower] +
                                (spectral_state_[channel].gain_db[band_index][upper] -
                                 spectral_state_[channel].gain_db[band_index][lower]) *
                                    fraction;
                            // The graph is shared in stereo: show whichever
                            // channel currently has the deeper spectral cut.
                            reduction_db = std::min(reduction_db, channel_db);
                        }
                        response *= dbToAmplitude(reduction_db);
                    }
                    magnitude[i] = response;
                }
                return true;
            }

            float DynamicFilterBank::bandCurrentGainDb(std::size_t band_index) const noexcept
            {
                if (!initialized_ || band_index >= MAX_BANDS)
                    return 0.0f;
                return current_gain_db_[band_index];
            }

            void DynamicFilterBank::process(const float *input, float *output,
                                            std::size_t samples) noexcept
            {
                processChannels(input, nullptr, output, nullptr, nullptr, nullptr, samples);
            }

            void DynamicFilterBank::processStereo(const float *left_input,
                                                  const float *right_input,
                                                  float *left_output,
                                                  float *right_output,
                                                  std::size_t samples) noexcept
            {
                if (right_input == nullptr || right_output == nullptr)
                {
                    process(left_input, left_output, samples);
                    return;
                }
                processChannels(left_input, right_input, left_output, right_output,
                                nullptr, nullptr, samples);
            }

            void DynamicFilterBank::processSidechain(const float *input,
                                                     const float *sidechain,
                                                     float *output,
                                                     std::size_t samples) noexcept
            {
                processChannels(input, nullptr, output, nullptr, sidechain, nullptr, samples);
            }

            void DynamicFilterBank::processStereoSidechain(
                const float *left_input, const float *right_input,
                const float *left_sidechain, const float *right_sidechain,
                float *left_output, float *right_output, std::size_t samples) noexcept
            {
                processChannels(left_input, right_input, left_output, right_output,
                                left_sidechain, right_sidechain, samples);
            }

            void DynamicFilterBank::processInterleaved(const float *input, float *output,
                                                       std::size_t frames) noexcept
            {
                if (input == nullptr || output == nullptr)
                    return;

                std::array<float, MAX_BLOCK> left_in{};
                std::array<float, MAX_BLOCK> right_in{};
                std::array<float, MAX_BLOCK> left_out{};
                std::array<float, MAX_BLOCK> right_out{};

                for (std::size_t offset = 0; offset < frames; offset += MAX_BLOCK)
                {
                    const std::size_t count = std::min(MAX_BLOCK, frames - offset);
                    for (std::size_t i = 0; i < count; ++i)
                    {
                        left_in[i] = input[2 * (offset + i)];
                        right_in[i] = input[2 * (offset + i) + 1];
                    }
                    processStereo(left_in.data(), right_in.data(),
                                  left_out.data(), right_out.data(), count);
                    for (std::size_t i = 0; i < count; ++i)
                    {
                        output[2 * (offset + i)] = left_out[i];
                        output[2 * (offset + i) + 1] = right_out[i];
                    }
                }
            }

            void DynamicFilterBank::processChannels(const float *left_input,
                                                    const float *right_input,
                                                    float *left_output,
                                                    float *right_output,
                                                    const float *left_sidechain,
                                                    const float *right_sidechain,
                                                    std::size_t samples) noexcept
            {
                if (left_input == nullptr || left_output == nullptr ||
                    ((right_input == nullptr) != (right_output == nullptr)))
                    return;
                if (samples == 0)
                    return;

                const bool stereo = right_input != nullptr;
                if (!initialized_)
                {
                    for (std::size_t i = 0; i < samples; ++i)
                    {
                        left_output[i] = std::isfinite(left_input[i]) ? left_input[i] : 0.0f;
                        if (stereo)
                            right_output[i] = std::isfinite(right_input[i]) ? right_input[i] : 0.0f;
                    }
                    return;
                }

                std::array<band_params, MAX_BANDS> snapshot{};
                const std::uint32_t sequence_before =
                    params_sequence_.load(std::memory_order_seq_cst);
                bool snapshot_valid = (sequence_before & 1U) == 0U;
                if (snapshot_valid)
                {
                    for (std::size_t i = 0; i < MAX_BANDS; ++i)
                    {
                        if (!readParams(params_[i], snapshot[i]))
                        {
                            snapshot_valid = false;
                            break;
                        }
                    }
                }
                const std::uint32_t sequence_after =
                    params_sequence_.load(std::memory_order_seq_cst);
                snapshot_valid = snapshot_valid &&
                                 sequence_before == sequence_after &&
                                 (sequence_after & 1U) == 0U;
                if (snapshot_valid)
                {
                    for (std::size_t i = 0; i < MAX_BANDS; ++i)
                    {
                        const band_params &updated = snapshot[i];
                        if (!validParams(updated, sample_rate_))
                            continue;
                        if (!cache_valid_[i] || !sameParams(updated, cached_params_[i]))
                        {
                            if (!crossfade_active_[i] &&
                                applyBandParams(i, updated, 1 - active_filter_[i]))
                            {
                                crossfade_target_[i] = updated;
                                crossfade_active_[i] = true;
                                crossfade_position_[i] = 0;
                            }
                        }
                    }
                }

                std::array<float, MAX_BLOCK> clean_left{};
                std::array<float, MAX_BLOCK> clean_right{};
                std::array<float, MAX_BLOCK> clean_sidechain_left{};
                std::array<float, MAX_BLOCK> clean_sidechain_right{};
                std::array<float, MAX_BLOCK> detect_left{};
                std::array<float, MAX_BLOCK> detect_right{};
                std::array<float, MAX_BLOCK> detect_new{};
                std::array<float, MAX_BLOCK> detect_right_new{};
                std::array<float, MAX_BLOCK> filtered_sc_left_old{};
                std::array<float, MAX_BLOCK> filtered_sc_left_new{};
                std::array<float, MAX_BLOCK> filtered_sc_right_old{};
                std::array<float, MAX_BLOCK> filtered_sc_right_new{};
                std::array<float, MAX_BLOCK> sidechain_old{};
                std::array<float, MAX_BLOCK> sidechain_new{};
                std::array<float, MAX_BLOCK> gain_old_detector{};
                std::array<float, MAX_BLOCK> gain_new_detector{};
                std::array<float, MAX_BLOCK> old_gain{};
                std::array<float, MAX_BLOCK> new_gain{};
                std::array<float, MAX_BLOCK> unity{};
                std::array<float, MAX_BLOCK> scratch_left_a{};
                std::array<float, MAX_BLOCK> scratch_left_b{};
                std::array<float, MAX_BLOCK> scratch_right_a{};
                std::array<float, MAX_BLOCK> scratch_right_b{};
                unity.fill(1.0f);

                for (std::size_t offset = 0; offset < samples; offset += MAX_BLOCK)
                {
                    const std::size_t count = std::min(MAX_BLOCK, samples - offset);
                    for (std::size_t i = 0; i < count; ++i)
                    {
                        const float l = left_input[offset + i];
                        clean_left[i] = std::isfinite(l) ? l : 0.0f;
                        if (stereo)
                        {
                            const float r = right_input[offset + i];
                            clean_right[i] = std::isfinite(r) ? r : 0.0f;
                        }
                        if (left_sidechain != nullptr)
                        {
                            const float sc = left_sidechain[offset + i];
                            clean_sidechain_left[i] = std::isfinite(sc) ? sc : 0.0f;
                        }
                        if (right_sidechain != nullptr)
                        {
                            const float sc = right_sidechain[offset + i];
                            clean_sidechain_right[i] = std::isfinite(sc) ? sc : 0.0f;
                        }
                    }

                    // The sidechain analysis frame is advanced before the
                    // program frame, so the two same-phase FFT windows can be
                    // compared in the program callback.
                    spectral_state_[0].sidechain_ready = false;
                    if (left_sidechain != nullptr)
                        sidechain_splitters_[0].process(clean_sidechain_left.data(), count);
                    if (stereo)
                    {
                        spectral_state_[1].sidechain_ready = false;
                        const float *right_sc = (right_sidechain != nullptr)
                            ? clean_sidechain_right.data()
                            : clean_sidechain_left.data();
                        if (left_sidechain != nullptr || right_sidechain != nullptr)
                            sidechain_splitters_[1].process(right_sc, count);
                    }

                    for (std::size_t band_index = 0; band_index < MAX_BANDS; ++band_index)
                    {
                        const band_params &old_params = cached_params_[band_index];
                        const band_params &new_params = crossfade_active_[band_index]
                                                            ? crossfade_target_[band_index]
                                                            : old_params;
                        const bool old_external =
                            old_params.detector_source == 1U;
                        const bool new_external =
                            new_params.detector_source == 1U;
                        const float *left_detector_old =
                            (old_external && (left_sidechain != nullptr))
                                ? clean_sidechain_left.data() : clean_left.data();
                        const float *left_detector_new =
                            (new_external && (left_sidechain != nullptr))
                                ? clean_sidechain_left.data() : clean_left.data();
                        const float *right_external =
                            (right_sidechain != nullptr) ? clean_sidechain_right.data()
                            : ((left_sidechain != nullptr) ? clean_sidechain_left.data()
                                                          : clean_right.data());
                        const float *right_detector_old =
                            (old_external &&
                             ((right_sidechain != nullptr) || (left_sidechain != nullptr)))
                                ? right_external : clean_right.data();
                        const float *right_detector_new =
                            (new_external &&
                             ((right_sidechain != nullptr) || (left_sidechain != nullptr)))
                                ? right_external : clean_right.data();

                        ChannelState &left = channels_[0];
                        const std::size_t active = active_filter_[band_index];
                        const std::size_t next = 1 - active;
                        const float *left_detector_old_filtered = left_detector_old;
                        const float *left_detector_new_filtered = left_detector_new;
                        if (old_external && left_sidechain != nullptr)
                        {
                            left.sidechain_eq[band_index][active].process(
                                filtered_sc_left_old.data(), left_detector_old, count);
                            left_detector_old_filtered = filtered_sc_left_old.data();
                        }
                        if (new_external && left_sidechain != nullptr)
                        {
                            left.sidechain_eq[band_index][next].process(
                                filtered_sc_left_new.data(), left_detector_new, count);
                            left_detector_new_filtered = filtered_sc_left_new.data();
                        }
                        left.detector[active].process(band_index, detect_left.data(),
                                                      left_detector_old_filtered, unity.data(), count);
                        left.detector[next].process(band_index, detect_new.data(),
                                                    left_detector_new_filtered, unity.data(), count);
                        for (std::size_t i = 0; i < count; ++i)
                        {
                            sidechain_old[i] = std::fabs(detect_left[i]);
                            sidechain_new[i] = std::fabs(detect_new[i]);
                        }

                        if (stereo)
                        {
                            const float *right_detector_old_filtered = right_detector_old;
                            const float *right_detector_new_filtered = right_detector_new;
                            if (old_external &&
                                (right_sidechain != nullptr || left_sidechain != nullptr))
                            {
                                channels_[1].sidechain_eq[band_index][active].process(
                                    filtered_sc_right_old.data(), right_detector_old, count);
                                right_detector_old_filtered = filtered_sc_right_old.data();
                            }
                            if (new_external &&
                                (right_sidechain != nullptr || left_sidechain != nullptr))
                            {
                                channels_[1].sidechain_eq[band_index][next].process(
                                    filtered_sc_right_new.data(), right_detector_new, count);
                                right_detector_new_filtered = filtered_sc_right_new.data();
                            }
                            channels_[1].detector[active].process(band_index,
                                                                  detect_right.data(),
                                                                  right_detector_old_filtered,
                                                                  unity.data(), count);
                            channels_[1].detector[next].process(band_index,
                                                                detect_right_new.data(),
                                                                right_detector_new_filtered,
                                                                unity.data(), count);
                            for (std::size_t i = 0; i < count; ++i)
                            {
                                sidechain_old[i] = std::max(sidechain_old[i],
                                                           std::fabs(detect_right[i]));
                                sidechain_new[i] = std::max(sidechain_new[i],
                                                            std::fabs(detect_right_new[i]));
                            }
                        }
                        for (std::size_t i = 0; i < count; ++i)
                        {
                            const float old_value = sidechain_old[i];
                            const float new_value = sidechain_new[i];
                            sidechain_old[i] = envelopes_[band_index][active].process(&old_value);
                            sidechain_new[i] = envelopes_[band_index][next].process(&new_value);
                        }

                        compressors_[band_index][active].process(gain_old_detector.data(),
                                                                 nullptr, sidechain_old.data(), count);
                        compressors_[band_index][next].process(gain_new_detector.data(),
                                                               nullptr, sidechain_new.data(), count);
                        for (std::size_t i = 0; i < count; ++i)
                        {
                            const float old_detector_gain =
                                std::isfinite(gain_old_detector[i]) ? gain_old_detector[i] : 1.0f;
                            const float new_detector_gain =
                                std::isfinite(gain_new_detector[i]) ? gain_new_detector[i] : 1.0f;
                            // In dynamic mode the gain knob is the maximum
                            // boost/cut, not static EQ plus compressor reduction.
                            // Normalize the compressor reduction to [0, 1] so
                            // the per-band gain can never exceed that setting.
                            const float old_amount = std::clamp(
                                1.0f - old_detector_gain, 0.0f, 1.0f);
                            const float new_amount = std::clamp(
                                1.0f - new_detector_gain, 0.0f, 1.0f);
                            const float old_effective_db =
                                !old_params.enabled ? 0.0f
                                : (old_params.dynamic_enabled
                                       ? old_params.gain_db * old_amount
                                       : old_params.gain_db);
                            const float new_effective_db =
                                !new_params.enabled ? 0.0f
                                : (new_params.dynamic_enabled
                                       ? new_params.gain_db * new_amount
                                       : new_params.gain_db);
                            old_gain[i] = dbToAmplitude(old_effective_db);
                            new_gain[i] = dbToAmplitude(new_effective_db);
                            const float mix = crossfade_active_[band_index]
                                ? std::min(
                                      1.0f,
                                      static_cast<float>(crossfade_position_[band_index] + i + 1) /
                                          static_cast<float>(crossfade_samples_))
                                : 0.0f;
                            current_gain_db_[band_index] =
                                old_effective_db +
                                (new_effective_db - old_effective_db) * mix;
                        }

                        const float *left_source =
                            (band_index == 0) ? clean_left.data()
                            : ((band_index & 1U) ? scratch_left_a.data()
                                                 : scratch_left_b.data());
                        float *left_destination =
                            (band_index & 1U) ? scratch_left_b.data()
                                              : scratch_left_a.data();
                        left.equalizer[active].process(band_index, left_destination,
                                                       left_source, old_gain.data(), count);
                        if (crossfade_active_[band_index])
                        {
                            left.equalizer[next].process(band_index, detect_new.data(),
                                                         left_source, new_gain.data(), count);
                            for (std::size_t i = 0; i < count; ++i)
                            {
                                const float mix = std::min(
                                    1.0f, static_cast<float>(crossfade_position_[band_index] + i + 1) /
                                              static_cast<float>(crossfade_samples_));
                                left_destination[i] += (detect_new[i] - left_destination[i]) * mix;
                            }
                        }
                        else
                            left.equalizer[next].process(band_index, detect_new.data(),
                                                         left_source, old_gain.data(), count);

                        if (stereo)
                        {
                            const float *right_source =
                                (band_index == 0) ? clean_right.data()
                                : ((band_index & 1U) ? scratch_right_a.data()
                                                     : scratch_right_b.data());
                            float *right_destination =
                                (band_index & 1U) ? scratch_right_b.data()
                                                  : scratch_right_a.data();
                            channels_[1].equalizer[active].process(band_index, right_destination,
                                                                   right_source, old_gain.data(), count);
                            if (crossfade_active_[band_index])
                            {
                                channels_[1].equalizer[next].process(band_index, detect_new.data(),
                                                                     right_source, new_gain.data(), count);
                                for (std::size_t i = 0; i < count; ++i)
                                {
                                    const float mix = std::min(
                                        1.0f, static_cast<float>(crossfade_position_[band_index] + i + 1) /
                                                  static_cast<float>(crossfade_samples_));
                                    right_destination[i] +=
                                        (detect_new[i] - right_destination[i]) * mix;
                                }
                            }
                            else
                                channels_[1].equalizer[next].process(band_index, detect_new.data(),
                                                                     right_source, old_gain.data(), count);
                        }
                        if (crossfade_active_[band_index])
                        {
                            crossfade_position_[band_index] =
                                std::min(crossfade_samples_,
                                         crossfade_position_[band_index] + count);
                            if (crossfade_position_[band_index] == crossfade_samples_)
                            {
                                active_filter_[band_index] = next;
                                cached_params_[band_index] = crossfade_target_[band_index];
                                cache_valid_[band_index] = true;
                                crossfade_active_[band_index] = false;
                                applyBandParams(band_index, cached_params_[band_index], 1 - next);
                            }
                        }
                    }

                    const float *left_final = (MAX_BANDS & 1U)
                                                  ? scratch_left_a.data()
                                                  : scratch_left_b.data();
                    const float *right_final = (MAX_BANDS & 1U)
                                                    ? scratch_right_a.data()
                                                    : scratch_right_b.data();
                    spectral_state_[0].output = left_output + offset;
                    std::fill(left_output + offset, left_output + offset + count, 0.0f);
                    spectral_splitters_[0].process(left_final, count);
                    if (stereo)
                    {
                        spectral_state_[1].output = right_output + offset;
                        std::fill(right_output + offset,
                                  right_output + offset + count, 0.0f);
                        spectral_splitters_[1].process(right_final, count);
                    }
                    for (std::size_t i = 0; i < count; ++i)
                    {
                        const float l = left_output[offset + i];
                        left_output[offset + i] = std::isfinite(l) ? l : 0.0f;
                        if (stereo)
                        {
                            const float r = right_output[offset + i];
                            right_output[offset + i] = std::isfinite(r) ? r : 0.0f;
                        }
                    }
                }
            }
        }
    }
}
