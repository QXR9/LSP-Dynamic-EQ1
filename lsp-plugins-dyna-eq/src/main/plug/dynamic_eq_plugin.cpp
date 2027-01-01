#include <private/plugins/dynamic_eq_plugin.h>

#include <lsp-plug.in/dsp-units/util/Oversampler.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace lsp
{
    namespace plugins
    {
        namespace
        {
            static const meta::plugin_t *dynamic_eq_plugins[] =
            {
                &meta::dynamic_eq_mono,
                &meta::dynamic_eq_stereo,
                &meta::sc_dynamic_eq_mono,
                &meta::sc_dynamic_eq_stereo
            };

            static plug::Module *dynamic_eq_factory(const meta::plugin_t *metadata)
            {
                if (metadata == &meta::dynamic_eq_mono)
                    return new dynamic_eq_plugin(metadata, false);
                if (metadata == &meta::dynamic_eq_stereo)
                    return new dynamic_eq_plugin(metadata, true);
                if (metadata == &meta::sc_dynamic_eq_mono)
                    return new dynamic_eq_plugin(metadata, false, true);
                if (metadata == &meta::sc_dynamic_eq_stereo)
                    return new dynamic_eq_plugin(metadata, true, true);
                return NULL;
            }

            static plug::Factory dynamic_eq_plugin_factory(dynamic_eq_factory,
                                                            dynamic_eq_plugins, 4);

            float amplitudeToDb(float amplitude) noexcept
            {
                return 20.0f * std::log10(std::max(amplitude, 1.0e-9f));
            }

            float peakMagnitude(const float *samples, size_t count) noexcept
            {
                float peak = 0.0f;
                for (size_t i = 0; i < count; ++i)
                {
                    const float value = std::fabs(samples[i]);
                    if (std::isfinite(value))
                        peak = std::max(peak, value);
                }
                return peak;
            }

            bool write_mesh(plug::IPort *port, const float *frequencies,
                            const float *magnitude, std::size_t count) noexcept
            {
                if (port == NULL)
                    return false;
                plug::mesh_t *mesh = port->buffer<plug::mesh_t>();
                if ((mesh == NULL) || (!mesh->isEmpty()))
                    return false;
                if (count == 0)
                {
                    mesh->data(2, 0);
                    return true;
                }
                float *x = mesh->pvData[0];
                float *y = mesh->pvData[1];
                x[0] = 5.0f;
                x[1] = 5.0f;
                y[0] = 1.0f;
                y[1] = magnitude[0];
                for (std::size_t i = 0; i < count; ++i)
                {
                    x[i + 2] = frequencies[i];
                    y[i + 2] = magnitude[i];
                }
                x[count + 2] = 48000.0f;
                x[count + 3] = 48000.0f;
                y[count + 2] = magnitude[count - 1];
                y[count + 3] = 1.0f;
                mesh->data(2, count + 4);
                return true;
            }

            bool decodeFilter(float type_index, float mode_index,
                              std::uint32_t *type, std::uint32_t *slope) noexcept
            {
                using namespace lsp::dspu;
                static const std::uint32_t types[12][7] =
                {
                    { FLT_NONE, FLT_NONE, FLT_NONE, FLT_NONE, FLT_NONE, FLT_NONE, FLT_NONE },
                    { FLT_BT_RLC_BELL, FLT_MT_RLC_BELL, FLT_BT_BWC_BELL, FLT_MT_BWC_BELL,
                      FLT_BT_LRX_BELL, FLT_MT_LRX_BELL, FLT_DR_APO_PEAKING },
                    { FLT_BT_RLC_HIPASS, FLT_MT_RLC_HIPASS, FLT_BT_BWC_HIPASS, FLT_MT_BWC_HIPASS,
                      FLT_BT_LRX_HIPASS, FLT_MT_LRX_HIPASS, FLT_DR_APO_HIPASS },
                    { FLT_BT_RLC_HISHELF, FLT_MT_RLC_HISHELF, FLT_BT_BWC_HISHELF, FLT_MT_BWC_HISHELF,
                      FLT_BT_LRX_HISHELF, FLT_MT_LRX_HISHELF, FLT_DR_APO_HISHELF },
                    { FLT_BT_RLC_LOPASS, FLT_MT_RLC_LOPASS, FLT_BT_BWC_LOPASS, FLT_MT_BWC_LOPASS,
                      FLT_BT_LRX_LOPASS, FLT_MT_LRX_LOPASS, FLT_DR_APO_LOPASS },
                    { FLT_BT_RLC_LOSHELF, FLT_MT_RLC_LOSHELF, FLT_BT_BWC_LOSHELF, FLT_MT_BWC_LOSHELF,
                      FLT_BT_LRX_LOSHELF, FLT_MT_LRX_LOSHELF, FLT_DR_APO_LOSHELF },
                    { FLT_BT_RLC_NOTCH, FLT_MT_RLC_NOTCH, FLT_BT_RLC_NOTCH, FLT_BT_RLC_NOTCH,
                      FLT_BT_RLC_NOTCH, FLT_BT_RLC_NOTCH, FLT_DR_APO_NOTCH },
                    { FLT_BT_RLC_RESONANCE, FLT_MT_RLC_RESONANCE, FLT_BT_RLC_RESONANCE,
                      FLT_BT_RLC_RESONANCE, FLT_BT_RLC_RESONANCE, FLT_BT_RLC_RESONANCE,
                      FLT_DR_APO_PEAKING },
                    { FLT_BT_RLC_ALLPASS, FLT_BT_RLC_ALLPASS, FLT_BT_BWC_ALLPASS, FLT_BT_BWC_ALLPASS,
                      FLT_BT_LRX_ALLPASS, FLT_BT_LRX_ALLPASS, FLT_DR_APO_ALLPASS },
                    { FLT_BT_RLC_BANDPASS, FLT_MT_RLC_BANDPASS, FLT_BT_BWC_BANDPASS,
                      FLT_MT_BWC_BANDPASS, FLT_BT_LRX_BANDPASS, FLT_MT_LRX_BANDPASS,
                      FLT_DR_APO_BANDPASS },
                    { FLT_BT_RLC_LADDERPASS, FLT_MT_RLC_LADDERPASS, FLT_BT_BWC_LADDERPASS,
                      FLT_MT_BWC_LADDERPASS, FLT_BT_LRX_LADDERPASS, FLT_MT_LRX_LADDERPASS,
                      FLT_DR_APO_LADDERPASS },
                    { FLT_BT_RLC_LADDERREJ, FLT_MT_RLC_LADDERREJ, FLT_BT_BWC_LADDERREJ,
                      FLT_MT_BWC_LADDERREJ, FLT_BT_LRX_LADDERREJ, FLT_MT_LRX_LADDERREJ,
                      FLT_DR_APO_LADDERREJ }
                };
                const int type_id = static_cast<int>(type_index);
                const int mode_id = static_cast<int>(mode_index);
                if (type_id < 0 || type_id >= 12 || mode_id < 0 || mode_id >= 7)
                {
                    *type = FLT_NONE;
                    *slope = 1;
                    return false;
                }
                *type = types[type_id][mode_id];
                const bool doubled_slope =
                    (type_id == 2 || type_id == 4) && mode_id < 4;
                *slope = static_cast<std::uint32_t>(doubled_slope ? 2 : 1);
                return true;
            }
        }

        dynamic_eq_plugin::dynamic_eq_plugin(const meta::plugin_t *metadata,
                                             bool stereo, bool sidechain) noexcept
            : Module(metadata),
              stereo_(stereo),
              sidechain_(sidechain),
              filter_bank_(48000.0f)
        {
            input_[0] = input_[1] = NULL;
            output_[0] = output_[1] = NULL;
            sidechain_input_[0] = sidechain_input_[1] = NULL;
            input_gain_ = output_gain_ = analyzer_reactivity_ = analyzer_shift_ =
                inspect_index_ = overall_mesh_ = NULL;
            analyzer_ready_ = false;
            graph_refresh_samples_ = 0;
            band_meshes_.fill(NULL);
            filter_visible_.fill(NULL);
            input_spectrum_enable_[0] = input_spectrum_enable_[1] = NULL;
            input_spectrum_mesh_[0] = input_spectrum_mesh_[1] = NULL;
            output_spectrum_enable_[0] = output_spectrum_enable_[1] = NULL;
            output_spectrum_mesh_[0] = output_spectrum_mesh_[1] = NULL;
            input_meter_[0] = input_meter_[1] = NULL;
            output_meter_[0] = output_meter_[1] = NULL;
            for (band_ports_t &band : bands_)
                band = { NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
                         NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
                         NULL, NULL, NULL, NULL, NULL, NULL };
        }

        void dynamic_eq_plugin::init(plug::IWrapper *wrapper, plug::IPort **ports)
        {
            Module::init(wrapper, ports);
            if (stereo_)
            {
                input_[0] = ports[0];
                input_[1] = ports[1];
                output_[0] = ports[2];
                output_[1] = ports[3];
                if (sidechain_)
                {
                    sidechain_input_[0] = ports[4];
                    sidechain_input_[1] = ports[5];
                }
            }
            else
            {
                input_[0] = ports[0];
                output_[0] = ports[1];
                if (sidechain_)
                    sidechain_input_[0] = ports[2];
            }
            size_t index = (stereo_ ? 4 : 2) + (sidechain_ ? (stereo_ ? 2 : 1) : 0);
            for (band_ports_t &band : bands_)
            {
                band.type = ports[index++];
                band.mode = ports[index++];
                band.slope = ports[index++];
                band.solo = ports[index++];
                band.mute = ports[index++];
                band.dynamic_enabled = ports[index++];
                band.frequency = ports[index++];
                band.width = ports[index++];
                band.gain = ports[index++];
                band.q = ports[index++];
                band.threshold = ports[index++];
                band.attack = ports[index++];
                band.release = ports[index++];
                band.ratio = ports[index++];
                band.detector_mode = ports[index++];
                band.detector_source = ports[index++];
                band.sidechain_hpf_slope = ports[index++];
                band.sidechain_hpf_frequency = ports[index++];
                band.sidechain_lpf_slope = ports[index++];
                band.sidechain_lpf_frequency = ports[index++];
            }
            input_gain_ = ports[index++];
            output_gain_ = ports[index++];
            analyzer_reactivity_ = ports[index + 2]; // mode, decramping, reactivity
            analyzer_shift_ = ports[index + 3];
            index += 7; // mode, decramping, reactivity, shift, zoom, selector, quantize
            inspect_index_ = ports[index++];
            index += 2; // inspection range and automatic inspection
            overall_mesh_ = ports[index++];
            for (size_t i = 0; i < dynamic_eq::dsp::DynamicFilterBank::MAX_BANDS; ++i)
            {
                filter_visible_[i] = ports[index++];
                band_meshes_[i] = ports[index++];
            }
            const size_t channels = stereo_ ? 2 : 1;
            for (size_t channel = 0; channel < channels; ++channel)
            {
                input_spectrum_enable_[channel] = ports[index++];
                output_spectrum_enable_[channel] = ports[index++];
                input_spectrum_mesh_[channel] = ports[index++];
                output_spectrum_mesh_[channel] = ports[index++];
            }
            for (size_t channel = 0; channel < channels; ++channel)
            {
                input_meter_[channel] = ports[index++];
                output_meter_[channel] = ports[index++];
            }
            // Spectral controls are appended to metadata to avoid shifting any
            // existing LV2 control/audio port indices.
            for (band_ports_t &band : bands_)
            {
                band.spectral_enabled = ports[index++];
                band.spectral_sensitivity = ports[index++];
            }
            update_settings();
        }

        void dynamic_eq_plugin::destroy()
        {
            Module::destroy();
        }

        void dynamic_eq_plugin::ui_activated()
        {
            if (analyzer_ready_)
                analyzer_.set_activity(true);
        }

        void dynamic_eq_plugin::ui_deactivated()
        {
            if (analyzer_ready_)
                analyzer_.set_activity(false);
        }

        void dynamic_eq_plugin::update_settings()
        {
            if (analyzer_ready_)
            {
                const size_t channels = stereo_ ? 2 : 1;
                for (size_t channel = 0; channel < channels; ++channel)
                {
                    const bool enabled = input_spectrum_enable_[channel] != NULL &&
                                         input_spectrum_enable_[channel]->value() >= 0.5f;
                    analyzer_.enable_channel(channel * 2, enabled);
                    const bool output_enabled = output_spectrum_enable_[channel] != NULL &&
                                                output_spectrum_enable_[channel]->value() >= 0.5f;
                    analyzer_.enable_channel(channel * 2 + 1, output_enabled);
                }
                if (analyzer_reactivity_ != NULL)
                    analyzer_.set_reactivity(analyzer_reactivity_->value());
                if (analyzer_shift_ != NULL)
                    analyzer_.set_shift(analyzer_shift_->value() * 100.0f);
            }

            bool has_solo = false;
            for (const band_ports_t &band : bands_)
                has_solo |= band.solo->value() >= 0.5f;

            for (size_t i = 0; i < dynamic_eq::dsp::DynamicFilterBank::MAX_BANDS; ++i)
            {
                dynamic_eq::band_params params;
                std::uint32_t filter_type = lsp::dspu::FLT_NONE;
                std::uint32_t filter_slope = 1;
                decodeFilter(bands_[i].type->value(), bands_[i].mode->value(),
                             &filter_type, &filter_slope);
                params.filter_type = static_cast<lsp::dspu::filter_type_t>(filter_type);
                params.filter_slope = filter_slope *
                    (static_cast<std::uint32_t>(bands_[i].slope->value()) + 1U);
                params.spectral_enabled =
                    bands_[i].spectral_enabled->value() >= 0.5f;
                params.spectral_sensitivity =
                    bands_[i].spectral_sensitivity->value();
                params.enabled = ((filter_type != lsp::dspu::FLT_NONE) ||
                                  params.spectral_enabled) &&
                                 (bands_[i].mute->value() < 0.5f) &&
                                 (!has_solo || bands_[i].solo->value() >= 0.5f);
                params.frequency_hz = bands_[i].frequency->value();
                params.gain_db = amplitudeToDb(bands_[i].gain->value());
                params.q = bands_[i].q->value();
                params.width_octaves = bands_[i].width->value();
                params.threshold_db = amplitudeToDb(bands_[i].threshold->value());
                params.attack_ms = bands_[i].attack->value();
                params.release_ms = bands_[i].release->value();
                params.ratio = bands_[i].ratio->value();
                params.detector_mode = static_cast<std::uint32_t>(
                    bands_[i].detector_mode->value() >= 0.5f ? 1 : 0);
                params.detector_source = static_cast<std::uint32_t>(
                    bands_[i].detector_source->value() >= 0.5f ? 1 : 0);
                params.sidechain_hpf_slope = static_cast<std::uint32_t>(
                    bands_[i].sidechain_hpf_slope->value());
                params.sidechain_hpf_hz = std::min(
                    bands_[i].sidechain_hpf_frequency->value(),
                    filter_bank_.sampleRate() * 0.49f);
                params.sidechain_lpf_slope = static_cast<std::uint32_t>(
                    bands_[i].sidechain_lpf_slope->value());
                params.sidechain_lpf_hz = std::min(
                    bands_[i].sidechain_lpf_frequency->value(),
                    filter_bank_.sampleRate() * 0.49f);
                params.dynamic_enabled =
                    bands_[i].dynamic_enabled->value() >= 0.5f;
                filter_bank_.setBandParams(i, params);
            }
        }

        void dynamic_eq_plugin::update_sample_rate(long sample_rate)
        {
            constexpr size_t FFT_RANK = 13;
            constexpr float REFRESH_RATE = 20.0f;
            analyzer_ready_ = false;
            graph_refresh_samples_ = 0;
            if (sample_rate <= 0)
                return;

            filter_bank_.setSampleRate(static_cast<float>(sample_rate));
            set_latency(static_cast<ssize_t>(filter_bank_.latency()));
            const size_t channels = stereo_ ? 2 : 1;
            const size_t max_latency = (1 << (FFT_RANK + 1)) +
                                       dspu::OVERSAMPLER_MAX_LATENCY;
            // Match Parametric EQ: initialize at the host sample rate and
            // stop spectrum work if Analyzer allocation fails.
            if (!analyzer_.init(channels * 2, FFT_RANK,
                                static_cast<size_t>(sample_rate),
                                REFRESH_RATE, max_latency))
                return;

            analyzer_ready_ = true;
            analyzer_.set_sample_rate(static_cast<size_t>(sample_rate));
            analyzer_.set_rank(FFT_RANK);
            analyzer_.set_activity(ui_active());
            analyzer_.set_envelope(dspu::envelope::PINK_NOISE);
            analyzer_.set_window(dspu::windows::HANN);
            analyzer_.set_rate(REFRESH_RATE);
            if (analyzer_reactivity_ != NULL)
                analyzer_.set_reactivity(analyzer_reactivity_->value());
            if (analyzer_shift_ != NULL)
                analyzer_.set_shift(analyzer_shift_->value() * 100.0f);

            for (size_t channel = 0; channel < channels; ++channel)
            {
                const bool enabled = input_spectrum_enable_[channel] != NULL &&
                                     input_spectrum_enable_[channel]->value() >= 0.5f;
                analyzer_.enable_channel(channel * 2, enabled);
                const bool output_enabled = output_spectrum_enable_[channel] != NULL &&
                                            output_spectrum_enable_[channel]->value() >= 0.5f;
                analyzer_.enable_channel(channel * 2 + 1, output_enabled);
            }

            // Match Parametric EQ/mb-compressor: reconfigure Analyzer before
            // deriving the frequency and FFT-bin tables.
            if (analyzer_.needs_reconfiguration())
                analyzer_.reconfigure();
            analyzer_.get_frequencies(spectrum_frequencies_.data(),
                                      spectrum_indexes_.data(),
                                      10.0f, 24000.0f,
                                      spectrum_frequencies_.size());
        }

        void dynamic_eq_plugin::process(size_t samples)
        {
            // Read host control-port changes on the audio thread and publish
            // one coherent parameter snapshot to the DSP bank every block.
            update_settings();

            float *in_left = input_[0]->buffer<float>();
            float *out_left = output_[0]->buffer<float>();
            const float input_gain = (input_gain_ != NULL) ? input_gain_->value() : 1.0f;
            const float output_gain = (output_gain_ != NULL) ? output_gain_->value() : 1.0f;
            constexpr size_t BLOCK = 256;
            std::array<float, BLOCK> left_in{}, right_in{}, left_out{}, right_out{};
            std::array<float, BLOCK> analysis_left{}, analysis_right{};
            for (size_t offset = 0; offset < samples; offset += BLOCK)
            {
                const size_t count = std::min(BLOCK, samples - offset);
                for (size_t i = 0; i < count; ++i)
                {
                    left_in[i] = in_left[offset + i] * input_gain;
                    // Give Analyzer its own copy of the same pre-EQ program
                    // signal so detector/filter processing cannot affect it.
                    analysis_left[i] = left_in[i];
                }
                if (!stereo_)
                {
                    if (sidechain_)
                    {
                        float *sc = sidechain_input_[0]->buffer<float>();
                        for (size_t i = 0; i < count; ++i)
                            right_in[i] = sc[offset + i];
                        filter_bank_.processSidechain(left_in.data(), right_in.data(),
                                                      left_out.data(), count);
                    }
                    else
                        filter_bank_.process(left_in.data(), left_out.data(), count);
                }
                else
                {
                    float *in_right = input_[1]->buffer<float>();
                    for (size_t i = 0; i < count; ++i)
                    {
                        right_in[i] = in_right[offset + i] * input_gain;
                        analysis_right[i] = right_in[i];
                    }
                    if (sidechain_)
                    {
                        float *sc_left = sidechain_input_[0]->buffer<float>();
                        float *sc_right = sidechain_input_[1]->buffer<float>();
                        for (size_t i = 0; i < count; ++i)
                        {
                            left_out[i] = sc_left[offset + i];
                            right_out[i] = sc_right[offset + i];
                        }
                        filter_bank_.processStereoSidechain(
                            left_in.data(), right_in.data(), left_out.data(), right_out.data(),
                            left_out.data(), right_out.data(), count);
                    }
                    else
                        filter_bank_.processStereo(left_in.data(), right_in.data(),
                                                   left_out.data(), right_out.data(), count);
                    float *out_right = output_[1]->buffer<float>();
                    for (size_t i = 0; i < count; ++i)
                        out_right[offset + i] = right_out[i] * output_gain;
                }
                if (input_meter_[0] != NULL)
                    input_meter_[0]->set_value(peakMagnitude(left_in.data(), count));
                if (output_meter_[0] != NULL)
                    output_meter_[0]->set_value(
                        peakMagnitude(left_out.data(), count) * output_gain);
                if (stereo_)
                {
                    if (input_meter_[1] != NULL)
                        input_meter_[1]->set_value(peakMagnitude(right_in.data(), count));
                    if (output_meter_[1] != NULL)
                        output_meter_[1]->set_value(
                            peakMagnitude(right_out.data(), count) * output_gain);
                }

                // Match Parametric EQ's analysis call cadence and input stage:
                // analyze each processed chunk, using the input-gain-adjusted
                // program signal (not the detector/sidechain or output signal).
                const float *analysis_buffers[4] =
                    { analysis_left.data(), left_out.data(),
                      NULL, NULL };
                if (stereo_)
                {
                    analysis_buffers[2] = analysis_right.data();
                    analysis_buffers[3] = right_out.data();
                }
                if (analyzer_ready_)
                    analyzer_.process(analysis_buffers, count);

                for (size_t i = 0; i < count; ++i)
                    out_left[offset + i] = left_out[i] * output_gain;
            }
            update_input_spectrum();
            const size_t graph_refresh_period =
                std::max<size_t>(1, static_cast<size_t>(sample_rate()) / 30);
            const bool refresh_graphs =
                (samples >= graph_refresh_period) ||
                (graph_refresh_samples_ + samples >= graph_refresh_period);
            if (refresh_graphs)
                graph_refresh_samples_ = 0;
            else
                graph_refresh_samples_ += samples;
            update_graphs(refresh_graphs);
        }

        void dynamic_eq_plugin::update_input_spectrum() noexcept
        {
            if (!analyzer_ready_ || (input_spectrum_mesh_[0] == NULL) ||
                (input_spectrum_enable_[0] == NULL))
                return;
            const size_t channels = stereo_ ? 2 : 1;
            bool graph_updated = false;
            for (size_t channel = 0; channel < channels; ++channel)
            {
                plug::mesh_t *mesh =
                    input_spectrum_mesh_[channel]->buffer<plug::mesh_t>();
                if ((mesh != NULL) && mesh->isEmpty())
                {
                    if (input_spectrum_enable_[channel]->value() >= 0.5f)
                    {
                        mesh->pvData[0][0] = 5.0f;
                        mesh->pvData[0][spectrum_frequencies_.size() + 1] = 48000.0f;
                        mesh->pvData[1][0] = 0.0f;
                        mesh->pvData[1][spectrum_frequencies_.size() + 1] = 0.0f;
                        std::copy(spectrum_frequencies_.begin(), spectrum_frequencies_.end(),
                                  &mesh->pvData[0][1]);
                        if (analyzer_.get_spectrum(channel * 2, &mesh->pvData[1][1],
                                                   spectrum_indexes_.data(),
                                                   spectrum_frequencies_.size()))
                            mesh->data(2, spectrum_frequencies_.size() + 2);
                        else
                            mesh->data(2, 0);
                    }
                    else
                        mesh->data(2, 0);
                    graph_updated = true;
                }

                mesh = output_spectrum_mesh_[channel]->buffer<plug::mesh_t>();
                if ((mesh != NULL) && mesh->isEmpty())
                {
                    if (output_spectrum_enable_[channel]->value() >= 0.5f)
                    {
                        std::copy(spectrum_frequencies_.begin(), spectrum_frequencies_.end(),
                                  mesh->pvData[0]);
                        if (analyzer_.get_spectrum(channel * 2 + 1, mesh->pvData[1],
                                                   spectrum_indexes_.data(),
                                                   spectrum_frequencies_.size()))
                            mesh->data(2, spectrum_frequencies_.size());
                        else
                            mesh->data(2, 0);
                    }
                    else
                        mesh->data(2, 0);
                    graph_updated = true;
                }
            }
            if (graph_updated && (pWrapper != NULL))
                pWrapper->query_display_draw();
        }

        void dynamic_eq_plugin::update_graphs(bool force_refresh) noexcept
        {
            constexpr size_t POINTS = 640;
            std::array<float, POINTS> frequencies{};
            std::array<float, POINTS> response{};
            std::array<float, POINTS> total{};
            std::array<bool, dynamic_eq::dsp::DynamicFilterBank::MAX_BANDS> pending{};
            bool overall_pending = false;
            if (overall_mesh_ != NULL)
            {
                plug::mesh_t *mesh = overall_mesh_->buffer<plug::mesh_t>();
                overall_pending = (mesh != NULL) && (force_refresh || mesh->isEmpty());
            }
            bool any_pending = overall_pending;
            bool has_solo = false;
            for (size_t band = 0; band < dynamic_eq::dsp::DynamicFilterBank::MAX_BANDS; ++band)
                has_solo |= bands_[band].solo->value() >= 0.5f;
            for (size_t band = 0; band < dynamic_eq::dsp::DynamicFilterBank::MAX_BANDS; ++band)
            {
                if (band_meshes_[band] != NULL)
                {
                    plug::mesh_t *mesh = band_meshes_[band]->buffer<plug::mesh_t>();
                    pending[band] = (mesh != NULL) &&
                                    (force_refresh || mesh->isEmpty());
                }
                any_pending |= pending[band];
                if (filter_visible_[band] != NULL)
                    filter_visible_[band]->set_value(
                        ((bands_[band].type->value() >= 0.5f) ||
                          (bands_[band].spectral_enabled->value() >= 0.5f)) &&
                         bands_[band].mute->value() < 0.5f &&
                         (!has_solo || bands_[band].solo->value() >= 0.5f)
                            ? 1.0f : 0.0f);
            }
            if (!any_pending)
                return;

            const float start = std::log(10.0f);
            const float step = (std::log(24000.0f) - start) / float(POINTS - 1);
            total.fill(1.0f);
            for (size_t i = 0; i < POINTS; ++i)
                frequencies[i] = std::exp(start + step * float(i));

            bool graph_updated = false;
            for (size_t band = 0; band < dynamic_eq::dsp::DynamicFilterBank::MAX_BANDS; ++band)
            {
                if (!pending[band] && !overall_pending)
                    continue;
                if (!filter_bank_.bandFrequencyResponse(
                        band, frequencies.data(), response.data(), POINTS))
                    response.fill(1.0f);
                for (size_t i = 0; i < POINTS; ++i)
                    total[i] *= response[i];
                if (pending[band])
                    graph_updated |= write_mesh(band_meshes_[band], frequencies.data(),
                                                response.data(), POINTS);
            }
            if (overall_pending)
                graph_updated |= write_mesh(overall_mesh_, frequencies.data(), total.data(),
                                            POINTS);
            if (graph_updated && (pWrapper != NULL))
                pWrapper->query_display_draw();
        }
    }
}
