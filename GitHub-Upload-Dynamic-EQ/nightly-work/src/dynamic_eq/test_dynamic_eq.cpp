#include <private/plugins/dynamic_eq_dsp.h>
#include "include/dynamic_eq/dynamic_eq_processor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>
#include <vector>

namespace
{
    using lsp::dynamic_eq::EqParams;
    using lsp::dynamic_eq::band_params;
    using lsp::dynamic_eq::dsp::DynamicFilterBank;

    constexpr float PI = 3.14159265358979323846f;
    constexpr float SAMPLE_RATE = 48000.0f;

    bool expect(bool condition, const char *message)
    {
        if (!condition)
            std::fprintf(stderr, "FAIL: %s\n", message);
        return condition;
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

    float toneAmplitude(const std::vector<float> &samples, float frequency,
                        float sample_rate, std::size_t begin)
    {
        double sine_sum = 0.0;
        double cosine_sum = 0.0;
        const std::size_t count = samples.size() - begin;
        for (std::size_t i = begin; i < samples.size(); ++i)
        {
            const double phase = 2.0 * PI * frequency * i / sample_rate;
            sine_sum += samples[i] * std::sin(phase);
            cosine_sum += samples[i] * std::cos(phase);
        }
        return count == 0 ? 0.0f
                          : static_cast<float>(2.0 * std::hypot(sine_sum, cosine_sum) /
                                               count);
    }

    std::vector<float> sine(float frequency, float sample_rate,
                            std::size_t samples, float amplitude = 0.2f,
                            float phase_offset = 0.0f)
    {
        std::vector<float> result(samples);
        for (std::size_t i = 0; i < samples; ++i)
            result[i] = amplitude * std::sin(2.0f * PI * frequency *
                                             static_cast<float>(i) / sample_rate +
                                             phase_offset);
        return result;
    }

    band_params band(float frequency, float gain, float threshold,
                     float ratio, bool enabled)
    {
        band_params result;
        result.frequency_hz = frequency;
        result.gain_db = gain;
        result.q = 2.0f;
        result.threshold_db = threshold;
        result.attack_ms = 5.0f;
        result.release_ms = 80.0f;
        result.ratio = ratio;
        result.enabled = enabled;
        return result;
    }

    bool allFinite(const std::vector<float> &samples)
    {
        return std::all_of(samples.begin(), samples.end(),
                           [](float x) { return std::isfinite(x); });
    }
}

int main()
{
    bool ok = true;
    constexpr std::size_t BAND_COUNT = DynamicFilterBank::MAX_BANDS;

    DynamicFilterBank neutral(SAMPLE_RATE);
    ok &= expect(neutral.initialized(), "LSP DSP units initialize successfully");
    const auto input = sine(1000.0f, SAMPLE_RATE, 48000);
    std::vector<float> output(input.size());
    neutral.process(input.data(), output.data(), input.size());
    ok &= expect(std::fabs(rms(output, 12000) - rms(input, 12000)) < 1.0e-5f,
                 "unity-gain LSP filters preserve the signal");
    std::vector<float> impulse(8192, 0.0f), impulse_output(impulse.size());
    impulse[0] = 0.5f;
    neutral.process(impulse.data(), impulse_output.data(), 256);
    neutral.process(impulse.data() + 256, impulse_output.data() + 256,
                    impulse.size() - 256);
    ok &= expect(allFinite(impulse_output),
                 "impulse response remains finite across consecutive callbacks");
    std::vector<float> noise(16384), noise_output(noise.size());
    std::uint32_t noise_state = 0x12345678U;
    for (float &sample : noise)
    {
        noise_state ^= noise_state << 13;
        noise_state ^= noise_state >> 17;
        noise_state ^= noise_state << 5;
        sample = (static_cast<float>(noise_state & 0xffffU) / 32768.0f - 1.0f) * 0.1f;
    }
    neutral.process(noise.data(), noise_output.data(), noise.size());
    ok &= expect(allFinite(noise_output), "deterministic white-noise input remains finite");

    DynamicFilterBank eq(SAMPLE_RATE);
    ok &= expect(eq.setBandParams(0, band(1000.0f, 6.0f, 12.0f, 1.0f, true)),
                 "single-band parameters are accepted");
    eq.process(input.data(), output.data(), input.size());
    const float center_gain = rms(output, 24000) / rms(input, 24000);
    const auto high_input = sine(8000.0f, SAMPLE_RATE, 48000);
    std::vector<float> high_output(high_input.size());
    eq.process(high_input.data(), high_output.data(), high_input.size());
    const float off_center_gain = rms(high_output, 24000) / rms(high_input, 24000);
    ok &= expect(center_gain > 1.45f && center_gain < 2.2f,
                 "LSP parametric bell boosts near its center");
    ok &= expect(off_center_gain < center_gain - 0.25f,
                 "parametric bell remains frequency selective");

    DynamicFilterBank automated(SAMPLE_RATE);
    ok &= expect(automated.setBandParams(0, band(1000.0f, 6.0f, 12.0f, 1.0f, true)),
                 "crossfade test accepts the starting filter");
    auto automation_input = sine(1000.0f, SAMPLE_RATE, 8192);
    std::vector<float> automation_output(automation_input.size());
    automated.process(automation_input.data(), automation_output.data(),
                     automation_input.size());
    band_params automation_target = band(1000.0f, -6.0f, -30.0f, 4.0f, true);
    automation_target.q = 4.0f;
    automation_target.attack_ms = 20.0f;
    automation_target.release_ms = 250.0f;
    ok &= expect(automated.setBandParams(0, automation_target),
                 "filter and compressor target update is accepted");
    float largest_step = 0.0f;
    float previous = automation_output.back();
    for (int block = 0; block < 8; ++block)
    {
        automation_input = sine(1000.0f, SAMPLE_RATE, 256, 0.2f,
                                2.0f * PI * 1000.0f *
                                    static_cast<float>(8192 + block * 256) / SAMPLE_RATE);
        automation_output.resize(automation_input.size());
        automated.process(automation_input.data(), automation_output.data(),
                         automation_input.size());
        for (float sample : automation_output)
        {
            largest_step = std::max(largest_step, std::fabs(sample - previous));
            previous = sample;
        }
    }
    ok &= expect(largest_step < 0.12f,
                 "dual-filter crossfade bounds the transient during a coefficient change");

    EqParams eight_bands;
    eight_bands.bands = {
        band(125.0f, 0.0f, 12.0f, 1.0f, false),
        band(250.0f, 0.0f, 12.0f, 1.0f, false),
        band(500.0f, 0.0f, 12.0f, 1.0f, false),
        band(1000.0f, 6.0f, 12.0f, 1.0f, true),
        band(2000.0f, 0.0f, 12.0f, 1.0f, false),
        band(4000.0f, 0.0f, 12.0f, 1.0f, false),
        band(8000.0f, 0.0f, 12.0f, 1.0f, false),
        band(12000.0f, 0.0f, 12.0f, 1.0f, false)
    };
    DynamicFilterBank eight(SAMPLE_RATE);
    ok &= expect(eight_bands.bands.size() == BAND_COUNT &&
                     eight.setAllBandsParams(eight_bands),
                 "all eight distinct band configurations are accepted together");
    std::vector<float> multitone(96000);
    for (std::size_t i = 0; i < multitone.size(); ++i)
    {
        const float phase = 2.0f * PI * static_cast<float>(i) / SAMPLE_RATE;
        multitone[i] = 0.1f * std::sin(1000.0f * phase) +
                       0.1f * std::sin(8000.0f * phase);
    }
    std::vector<float> multitone_out(multitone.size());
    eight.process(multitone.data(), multitone_out.data(), multitone.size());
    ok &= expect(allFinite(multitone_out), "eight bands process a multi-tone signal");
    ok &= expect(toneAmplitude(multitone_out, 1000.0f, SAMPLE_RATE, 48000) >
                     toneAmplitude(multitone, 1000.0f, SAMPLE_RATE, 48000) * 1.4f,
                 "enabled band changes its own frequency region");
    ok &= expect(std::fabs(toneAmplitude(multitone_out, 8000.0f, SAMPLE_RATE, 48000) -
                           toneAmplitude(multitone, 8000.0f, SAMPLE_RATE, 48000)) < 0.01f,
                 "bypassed band does not inherit another band's gain");

    EqParams independent_params;
    std::vector<float> independent_frequencies;
    for (std::size_t i = 0; i < BAND_COUNT; ++i)
    {
        const float frequency = 100.0f * std::pow(2.0f, static_cast<float>(i));
        independent_frequencies.push_back(frequency);
        independent_params.bands.push_back(band(frequency, 6.0f, 12.0f, 1.0f, true));
    }
    DynamicFilterBank independent(SAMPLE_RATE);
    ok &= expect(independent.setAllBandsParams(independent_params),
                 "eight different enabled band settings are accepted");
    std::vector<float> independent_input(96000, 0.0f);
    for (std::size_t i = 0; i < independent_input.size(); ++i)
        for (float frequency : independent_frequencies)
            independent_input[i] += 0.015f * std::sin(
                2.0f * PI * frequency * static_cast<float>(i) / SAMPLE_RATE);
    std::vector<float> independent_output(independent_input.size());
    independent.process(independent_input.data(), independent_output.data(),
                        independent_input.size());
    bool all_bands_boosted = true;
    for (float frequency : independent_frequencies)
        all_bands_boosted &=
            toneAmplitude(independent_output, frequency, SAMPLE_RATE, 48000) >
            toneAmplitude(independent_input, frequency, SAMPLE_RATE, 48000) * 1.3f;
    ok &= expect(all_bands_boosted,
                 "each of the eight distinct bands changes its own frequency region");

    EqParams filter_types;
    const lsp::dspu::filter_type_t supported_types[] =
    {
        lsp::dspu::FLT_BT_RLC_BELL,
        lsp::dspu::FLT_BT_RLC_HIPASS,
        lsp::dspu::FLT_BT_RLC_HISHELF,
        lsp::dspu::FLT_BT_RLC_LOPASS,
        lsp::dspu::FLT_BT_RLC_LOSHELF,
        lsp::dspu::FLT_BT_RLC_NOTCH,
        lsp::dspu::FLT_BT_RLC_RESONANCE,
        lsp::dspu::FLT_BT_RLC_ALLPASS
    };
    for (std::size_t i = 0; i < BAND_COUNT; ++i)
    {
        band_params params = band(80.0f * std::pow(2.0f, static_cast<float>(i)),
                                  3.0f, 12.0f, 1.0f, true);
        params.filter_type = supported_types[i];
        params.filter_slope = 2;
        params.width_octaves = 2.0f;
        filter_types.bands.push_back(params);
    }
    DynamicFilterBank multi_type(SAMPLE_RATE);
    ok &= expect(multi_type.setAllBandsParams(filter_types),
                 "the LSP filter-type parameters are accepted for all eight bands");
    std::vector<float> multi_type_output(multitone.size());
    multi_type.process(multitone.data(), multi_type_output.data(), multitone.size());
    ok &= expect(allFinite(multi_type_output),
                 "different LSP filter types process a multi-tone signal finitely");

    DynamicFilterBank dynamic(SAMPLE_RATE);
    band_params dynamic_params = band(1000.0f, -12.0f, -24.0f, 4.0f, true);
    dynamic_params.dynamic_enabled = true;
    ok &= expect(dynamic.setBandParams(0, dynamic_params),
                 "dynamic compressor parameters are accepted");
    const auto loud_input = sine(1000.0f, SAMPLE_RATE, 96000, 0.5f);
    std::vector<float> loud_output(loud_input.size());
    dynamic.process(loud_input.data(), loud_output.data(), loud_input.size());
    ok &= expect(rms(loud_output, 48000) < rms(loud_input, 48000) * 0.5f,
                 "above-threshold signal receives LSP compressor reduction");

    DynamicFilterBank dynamic_shelf(SAMPLE_RATE);
    band_params shelf_params = band(1000.0f, -12.0f, -24.0f, 4.0f, true);
    shelf_params.dynamic_enabled = true;
    shelf_params.filter_type = lsp::dspu::FLT_BT_RLC_HISHELF;
    ok &= expect(dynamic_shelf.setBandParams(0, shelf_params),
                 "a non-bell filter accepts compressor parameters");
    std::vector<float> shelf_output(loud_input.size());
    dynamic_shelf.process(loud_input.data(), shelf_output.data(), loud_input.size());
    ok &= expect(rms(shelf_output, 48000) < rms(loud_input, 48000) * 0.7f,
                 "the dynamic gain path also controls a non-bell filter");

    DynamicFilterBank external_detector(SAMPLE_RATE);
    band_params external_params = band(1000.0f, -12.0f, -24.0f, 4.0f, true);
    external_params.detector_source = 1;
    external_params.dynamic_enabled = true;
    ok &= expect(external_detector.setBandParams(0, external_params),
                 "external-sidechain parameters are accepted");
    const auto quiet_program = sine(1000.0f, SAMPLE_RATE, 96000, 0.05f);
    const auto loud_sidechain = sine(1000.0f, SAMPLE_RATE, 96000, 0.5f);
    std::vector<float> sidechain_output(quiet_program.size());
    std::vector<float> feedforward_output(quiet_program.size());
    external_detector.processSidechain(quiet_program.data(), loud_sidechain.data(),
                                       sidechain_output.data(), quiet_program.size());
    DynamicFilterBank feedforward_detector(SAMPLE_RATE);
    band_params feedforward_params = external_params;
    feedforward_params.detector_source = 0;
    ok &= expect(feedforward_detector.setBandParams(0, feedforward_params),
                 "feed-forward detector parameters are accepted");
    feedforward_detector.processSidechain(quiet_program.data(), loud_sidechain.data(),
                                          feedforward_output.data(), quiet_program.size());
    ok &= expect(rms(sidechain_output, 48000) < rms(quiet_program, 48000) * 0.7f,
                 "external sidechain controls gain reduction while program audio is quiet");
    ok &= expect(rms(sidechain_output, 48000) < rms(feedforward_output, 48000) * 0.6f,
                 "each band can select external detection instead of feed-forward input");

    const auto level_program = sine(1000.0f, SAMPLE_RATE, 96000, 0.08f);
    const auto low_sidechain = sine(1000.0f, SAMPLE_RATE, 96000, 0.01f);
    const auto high_sidechain = sine(1000.0f, SAMPLE_RATE, 96000, 0.8f);
    std::vector<float> static_eq_output(level_program.size());
    std::vector<float> below_threshold_output(level_program.size());
    std::vector<float> above_threshold_output(level_program.size());
    DynamicFilterBank static_eq(SAMPLE_RATE), below_threshold(SAMPLE_RATE),
                       above_threshold(SAMPLE_RATE);
    band_params static_gain = band(1000.0f, 0.0f, -15.0f, 1.0f, true);
    band_params dynamic_gain = static_gain;
    dynamic_gain.gain_db = -3.0f;
    dynamic_gain.dynamic_enabled = true;
    dynamic_gain.ratio = 3.0f;
    dynamic_gain.detector_source = 1;
    ok &= expect(static_eq.setBandParams(0, static_gain) &&
                     below_threshold.setBandParams(0, dynamic_gain) &&
                     above_threshold.setBandParams(0, dynamic_gain),
                 "static and dynamic EQ gain-control parameters are accepted");
    static_eq.process(level_program.data(), static_eq_output.data(), level_program.size());
    below_threshold.processSidechain(level_program.data(), low_sidechain.data(),
                                     below_threshold_output.data(), level_program.size());
    above_threshold.processSidechain(level_program.data(), high_sidechain.data(),
                                     above_threshold_output.data(), level_program.size());
    const float static_level = rms(static_eq_output, 48000);
    const float below_level = rms(below_threshold_output, 48000);
    const float above_level = rms(above_threshold_output, 48000);
    ok &= expect(below_level > static_level * 0.9f &&
                     below_level < static_level * 1.1f,
                 "below-threshold sidechain leaves the configured bell gain essentially static");
    ok &= expect(above_level < below_level * 0.85f,
                 "above-threshold sidechain at 3:1 moves the bell toward its -3 dB target");
    ok &= expect(above_threshold.bandCurrentGainDb(0) <= 0.0f &&
                     above_threshold.bandCurrentGainDb(0) >= -3.0f,
                 "dynamic gain reduction is bounded by the configured -3 dB amount");
    float center_frequency = 1000.0f;
    float dynamic_response = 1.0f;
    ok &= expect(above_threshold.bandFrequencyResponse(
                     0, &center_frequency, &dynamic_response, 1) &&
                     dynamic_response < 1.0f && dynamic_response >=
                         std::pow(10.0f, -3.0f / 20.0f) - 0.01f,
                 "the band response graph value follows bounded live gain reduction");
    const auto out_of_band_program = sine(8000.0f, SAMPLE_RATE, 96000, 0.08f);
    std::vector<float> out_of_band_output(out_of_band_program.size());
    above_threshold.processSidechain(out_of_band_program.data(), high_sidechain.data(),
                                     out_of_band_output.data(), out_of_band_program.size());
    ok &= expect(std::fabs(rms(out_of_band_output, 48000) /
                           rms(out_of_band_program, 48000) - 1.0f) < 0.05f,
                 "detector gain reduction does not attenuate unrelated program frequencies");

    const auto quiet_input = sine(1000.0f, SAMPLE_RATE, 48000, 0.01f);
    std::vector<float> quiet_output(quiet_input.size());
    dynamic.process(quiet_input.data(), quiet_output.data(), quiet_input.size());
    ok &= expect(rms(quiet_output, 36000) > 0.006f,
                 "gain recovers as the signal falls below threshold");

    band_params invalid = band(1000.0f, 0.0f, 0.0f, 2.0f, true);
    invalid.frequency_hz = std::numeric_limits<float>::quiet_NaN();
    ok &= expect(!dynamic.setBandParams(0, invalid), "NaN parameters are rejected");
    ok &= expect(!dynamic.setBandParams(BAND_COUNT,
                                        band(1000.0f, 0.0f, 0.0f, 1.0f, false)),
                 "out-of-range band index is rejected");
    band_params invalid_source = band(1000.0f, 0.0f, -20.0f, 2.0f, true);
    invalid_source.detector_source = 2;
    ok &= expect(!dynamic.setBandParams(0, invalid_source),
                 "unsupported detector source is rejected");
    EqParams incomplete = eight_bands;
    incomplete.bands.pop_back();
    ok &= expect(!dynamic.setAllBandsParams(incomplete),
                 "incomplete eight-band parameter update is rejected");

    lsp::dynamic_eq::DynamicEQProcessor processor(SAMPLE_RATE);
    ok &= expect(processor.initialized() && processor.setParams(eight_bands),
                 "public processor accepts a complete eight-band parameter set");
    processor.process(input.data(), output.data(), input.size());
    ok &= expect(allFinite(output), "public processor produces finite audio");
    ok &= expect(processor.setSampleRate(96000.0f),
                 "public processor accepts a supported stopped-state rate change");
    ok &= expect(!processor.setSampleRate(0.0f), "invalid sample rate is rejected");

    for (float rate : {44100.0f, 48000.0f, 96000.0f})
    {
        DynamicFilterBank at_rate(rate);
        ok &= expect(at_rate.initialized() &&
                         at_rate.setBandParams(0, band(1000.0f, 3.0f, 12.0f, 1.0f, true)),
                     "filter and compressor configure at common sample rates");
        const auto rate_input = sine(1000.0f, rate, static_cast<std::size_t>(rate));
        std::vector<float> rate_output(rate_input.size());
        at_rate.process(rate_input.data(), rate_output.data(), rate_input.size());
        ok &= expect(allFinite(rate_output), "sample-rate processing remains finite");
    }

    // Invalid samples are sanitized before entering persistent LSP filter state.
    DynamicFilterBank invalid_audio(SAMPLE_RATE);
    const std::vector<float> bad_input{
        0.0f, std::numeric_limits<float>::quiet_NaN(),
        0.0f, std::numeric_limits<float>::infinity()
    };
    std::vector<float> bad_output(bad_input.size());
    invalid_audio.process(bad_input.data(), bad_output.data(), bad_input.size());
    ok &= expect(allFinite(bad_output), "NaN/Inf audio does not poison DSP state");

    // One control writer may publish parameters while the audio thread processes.
    DynamicFilterBank concurrent(SAMPLE_RATE);
    ok &= expect(concurrent.setBandParams(0, band(1000.0f, 0.0f, -18.0f, 2.0f, true)),
                 "concurrent update test starts with valid parameters");
    std::thread control_thread([&concurrent]() {
        for (int i = 0; i < 10000; ++i)
            concurrent.setBandParams(0, band(1000.0f, (i & 1) ? 1.0f : -1.0f,
                                             -18.0f, 2.0f, true));
    });
    auto stress_input = sine(1000.0f, SAMPLE_RATE, 4096);
    std::vector<float> stress_output(stress_input.size());
    for (int i = 0; i < 64; ++i)
        concurrent.process(stress_input.data(), stress_output.data(), stress_input.size());
    control_thread.join();
    ok &= expect(allFinite(stress_output),
                 "concurrent parameter publication keeps output finite");

    if (!ok)
        return 1;
    std::puts("All LSP-backed mono and eight-band tests passed.");
    return 0;
}
