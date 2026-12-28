#include <private/plugins/dynamic_eq_dsp.h>
#include "include/dynamic_eq/dynamic_eq_processor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

namespace
{
    using lsp::dynamic_eq::DynamicEQProcessor;
    using lsp::dynamic_eq::EqParams;
    using lsp::dynamic_eq::band_params;

    constexpr float PI = 3.14159265358979323846f;
    constexpr float SAMPLE_RATE = 48000.0f;
    constexpr std::size_t BANDS = lsp::dynamic_eq::dsp::DynamicFilterBank::MAX_BANDS;

    bool expect(bool condition, const char *message)
    {
        if (!condition)
            std::fprintf(stderr, "FAIL: %s\n", message);
        return condition;
    }

    bool finite(const std::vector<float> &samples)
    {
        return std::all_of(samples.begin(), samples.end(),
                           [](float value) { return std::isfinite(value); });
    }

    float rms(const std::vector<float> &samples, std::size_t begin)
    {
        if (begin >= samples.size())
            return 0.0f;
        double sum = 0.0;
        for (std::size_t i = begin; i < samples.size(); ++i)
            sum += static_cast<double>(samples[i]) * samples[i];
        return static_cast<float>(std::sqrt(sum / (samples.size() - begin)));
    }

    std::vector<float> tone(float frequency, float amplitude, std::size_t count,
                            float phase = 0.0f)
    {
        std::vector<float> result(count);
        for (std::size_t i = 0; i < count; ++i)
            result[i] = amplitude *
                        std::sin(2.0f * PI * frequency * static_cast<float>(i) /
                                 SAMPLE_RATE + phase);
        return result;
    }

    band_params makeBand(float frequency, float gain, float threshold,
                         float ratio, bool enabled)
    {
        band_params result;
        result.frequency_hz = frequency;
        result.gain_db = gain;
        result.q = 2.0f;
        result.threshold_db = threshold;
        result.attack_ms = 5.0f;
        result.release_ms = 100.0f;
        result.ratio = ratio;
        result.enabled = enabled;
        return result;
    }

    EqParams makeParams(float gain, float threshold, float ratio, bool enabled)
    {
        EqParams result;
    result.bands.resize(BANDS);
    result.bands[0] = makeBand(1000.0f, gain, threshold, ratio, enabled);
    result.bands[0].dynamic_enabled = true;
        for (std::size_t i = 1; i < BANDS; ++i)
            result.bands[i] = makeBand(1000.0f * static_cast<float>(i + 1),
                                       0.0f, 0.0f, 1.0f, false);
        return result;
    }
}

int main()
{
    bool ok = true;
    constexpr std::size_t FRAMES = 48000 + 13; // Exercises multiple fixed DSP chunks.

    // Planar stereo data uses separate L/R arrays, matching LSP channel buffers.
    const auto left = tone(1000.0f, 0.1f, FRAMES);
    const auto right = tone(4000.0f, 0.07f, FRAMES, 0.4f);
    std::vector<float> left_out(FRAMES), right_out(FRAMES);
    DynamicEQProcessor dual_mono(SAMPLE_RATE);
    ok &= expect(dual_mono.initialized(), "LSP-backed stereo processor initializes");
    ok &= expect(dual_mono.setParams(makeParams(6.0f, 12.0f, 1.0f, true)),
                 "stereo processor accepts shared eight-band controls");
    dual_mono.processStereo(left.data(), right.data(), left_out.data(),
                            right_out.data(), FRAMES);
    ok &= expect(finite(left_out) && finite(right_out),
                 "both independently filtered channels remain finite");

    // With ratio 1 the dynamic detector does not change gain; compare the two
    // stereo paths against separately-instantiated mono DSP state.
    DynamicEQProcessor mono_left(SAMPLE_RATE), mono_right(SAMPLE_RATE);
    const EqParams static_params = makeParams(3.0f, 12.0f, 1.0f, true);
    mono_left.setParams(static_params);
    mono_right.setParams(static_params);
    DynamicEQProcessor stereo_reference(SAMPLE_RATE);
    stereo_reference.setParams(static_params);
    std::vector<float> expected_left(FRAMES), expected_right(FRAMES);
    stereo_reference.processStereo(left.data(), right.data(),
                                   expected_left.data(), expected_right.data(), FRAMES);
    mono_left.process(left.data(), left_out.data(), FRAMES);
    mono_right.process(right.data(), right_out.data(), FRAMES);
    float max_reference_error = 0.0f;
    for (std::size_t i = 0; i < FRAMES; ++i)
        max_reference_error = std::max(max_reference_error,
                                       std::max(std::fabs(expected_left[i] - left_out[i]),
                                                std::fabs(expected_right[i] - right_out[i])));
    ok &= expect(max_reference_error < 1.0e-5f,
                 "L/R filter memories are independent and agree with mono references");
    if (max_reference_error >= 1.0e-5f)
        std::fprintf(stderr, "maximum mono/stereo reference error: %.9g\n", max_reference_error);

    // Linked detector: loud right-channel energy must also reduce the left gain.
    const auto quiet_left = tone(1000.0f, 0.012f, FRAMES);
    const auto quiet_right = tone(1000.0f, 0.0f, FRAMES);
    const auto loud_right = tone(1000.0f, 0.5f, FRAMES);
    std::vector<float> linked_l(FRAMES), linked_r(FRAMES);
    std::vector<float> unlinked_l(FRAMES), unlinked_r(FRAMES);
    DynamicEQProcessor linked(SAMPLE_RATE), quiet_sidechain(SAMPLE_RATE);
    const EqParams dynamic_params = makeParams(-12.0f, -30.0f, 4.0f, true);
    linked.setParams(dynamic_params);
    quiet_sidechain.setParams(dynamic_params);
    linked.processStereo(quiet_left.data(), loud_right.data(),
                        linked_l.data(), linked_r.data(), FRAMES);
    quiet_sidechain.processStereo(quiet_left.data(), quiet_right.data(),
                                  unlinked_l.data(), unlinked_r.data(), FRAMES);
    ok &= expect(rms(linked_l, FRAMES / 2) < rms(unlinked_l, FRAMES / 2) * 0.8f,
                 "right-side detector activity links gain reduction to the left channel");
    ok &= expect(finite(linked_l) && finite(linked_r),
                 "linked-stereo compressor output is finite");

    lsp::dynamic_eq::dsp::DynamicFilterBank external_stereo(SAMPLE_RATE);
    band_params external_band = makeBand(1000.0f, -12.0f, -30.0f, 4.0f, true);
    external_band.detector_source = 1;
    external_band.dynamic_enabled = true;
    ok &= expect(external_stereo.setBandParams(
                     0, external_band),
                 "stereo external-sidechain band parameters are accepted");
    const auto external_sc_left = tone(1000.0f, 0.5f, FRAMES);
    const auto external_sc_right = tone(1000.0f, 0.4f, FRAMES, 0.3f);
    std::vector<float> external_l(FRAMES), external_r(FRAMES);
    external_stereo.processStereoSidechain(
        quiet_left.data(), quiet_left.data(),
        external_sc_left.data(), external_sc_right.data(),
        external_l.data(), external_r.data(), FRAMES);
    ok &= expect(rms(external_l, FRAMES / 2) < rms(quiet_left, FRAMES / 2) * 0.8f &&
                     rms(external_r, FRAMES / 2) < rms(quiet_left, FRAMES / 2) * 0.8f,
                 "stereo external sidechain drives gain reduction on both program channels");

    // Interleaved convenience API must match the planar path sample-for-sample.
    std::vector<float> interleaved(FRAMES * 2), interleaved_out(FRAMES * 2);
    for (std::size_t i = 0; i < FRAMES; ++i)
    {
        interleaved[2 * i] = left[i];
        interleaved[2 * i + 1] = right[i];
    }
    DynamicEQProcessor planar(SAMPLE_RATE), packed(SAMPLE_RATE);
    planar.setParams(static_params);
    packed.setParams(static_params);
    planar.processStereo(left.data(), right.data(), expected_left.data(),
                         expected_right.data(), FRAMES);
    packed.processInterleaved(interleaved.data(), interleaved_out.data(), FRAMES);
    bool same_layout_result = true;
    for (std::size_t i = 0; i < FRAMES; ++i)
        same_layout_result &= std::fabs(expected_left[i] - interleaved_out[2 * i]) < 1.0e-5f &&
                              std::fabs(expected_right[i] - interleaved_out[2 * i + 1]) < 1.0e-5f;
    ok &= expect(same_layout_result, "interleaved and planar stereo paths agree");

    // In-place interleaved processing must retain the original frame values.
    DynamicEQProcessor inplace(SAMPLE_RATE);
    inplace.setParams(static_params);
    inplace.processInterleaved(interleaved.data(), interleaved.data(), FRAMES);
    bool inplace_finite = finite(interleaved);
    ok &= expect(inplace_finite, "in-place interleaved processing remains finite");

    // Invalid samples are sanitized before reaching persistent filter state.
    DynamicEQProcessor invalid(SAMPLE_RATE);
    std::vector<float> bad_left(64, 0.0f), bad_right(64, 0.0f);
    bad_left[3] = std::numeric_limits<float>::quiet_NaN();
    bad_right[9] = std::numeric_limits<float>::infinity();
    std::vector<float> bad_left_out(64), bad_right_out(64);
    invalid.processStereo(bad_left.data(), bad_right.data(),
                          bad_left_out.data(), bad_right_out.data(), bad_left.size());
    ok &= expect(finite(bad_left_out) && finite(bad_right_out),
                 "NaN/Inf in either channel cannot contaminate stereo state");

    if (!ok)
        return 1;
    std::puts("All LSP-backed stereo tests passed (dual filter state, linked detector, planar/interleaved).");
    return 0;
}
