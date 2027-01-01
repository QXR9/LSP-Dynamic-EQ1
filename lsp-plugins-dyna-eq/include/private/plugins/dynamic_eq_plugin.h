#ifndef PRIVATE_PLUGINS_DYNAMIC_EQ_PLUGIN_H_
#define PRIVATE_PLUGINS_DYNAMIC_EQ_PLUGIN_H_

#include <lsp-plug.in/plug-fw/plug.h>
#include <lsp-plug.in/dsp-units/util/Analyzer.h>
#include <lsp-plug.in/dsp-units/misc/envelope.h>
#include <lsp-plug.in/dsp-units/misc/windows.h>
#include <private/plugins/dynamic_eq_dsp.h>
#include <private/meta/dynamic_eq.h>
#include <array>

namespace lsp
{
    namespace plugins
    {
        class dynamic_eq_plugin: public plug::Module
        {
            private:
                struct band_ports_t
                {
                    plug::IPort *type;
                    plug::IPort *mode;
                    plug::IPort *slope;
                    plug::IPort *solo;
                    plug::IPort *mute;
                    plug::IPort *dynamic_enabled;
                    plug::IPort *frequency;
                    plug::IPort *width;
                    plug::IPort *gain;
                    plug::IPort *q;
                    plug::IPort *threshold;
                    plug::IPort *attack;
                    plug::IPort *release;
                    plug::IPort *ratio;
                    plug::IPort *detector_mode;
                    plug::IPort *detector_source;
                    plug::IPort *sidechain_hpf_slope;
                    plug::IPort *sidechain_hpf_frequency;
                    plug::IPort *sidechain_lpf_slope;
                    plug::IPort *sidechain_lpf_frequency;
                    plug::IPort *spectral_enabled;
                    plug::IPort *spectral_sensitivity;
                };

                bool stereo_;
                bool sidechain_;
                plug::IPort *input_[2];
                plug::IPort *output_[2];
                plug::IPort *sidechain_input_[2];
                plug::IPort *input_gain_;
                plug::IPort *output_gain_;
                plug::IPort *analyzer_reactivity_;
                plug::IPort *analyzer_shift_;
                plug::IPort *inspect_index_;
                plug::IPort *overall_mesh_;
                plug::IPort *input_spectrum_enable_[2];
                plug::IPort *input_spectrum_mesh_[2];
                plug::IPort *output_spectrum_enable_[2];
                plug::IPort *output_spectrum_mesh_[2];
                plug::IPort *input_meter_[2];
                plug::IPort *output_meter_[2];
                dspu::Analyzer analyzer_;
                bool analyzer_ready_;
                size_t graph_refresh_samples_;
                std::array<float, 640> spectrum_frequencies_;
                std::array<std::uint32_t, 640> spectrum_indexes_;
                std::array<plug::IPort *, dynamic_eq::dsp::DynamicFilterBank::MAX_BANDS> band_meshes_;
                std::array<plug::IPort *, dynamic_eq::dsp::DynamicFilterBank::MAX_BANDS> filter_visible_;
                band_ports_t bands_[dynamic_eq::dsp::DynamicFilterBank::MAX_BANDS];
                dynamic_eq::dsp::DynamicFilterBank filter_bank_;

                void update_graphs(bool force_refresh) noexcept;
                void update_input_spectrum() noexcept;
            public:
                dynamic_eq_plugin(const meta::plugin_t *metadata, bool stereo,
                                  bool sidechain = false) noexcept;
                dynamic_eq_plugin(const dynamic_eq_plugin &) = delete;
                dynamic_eq_plugin &operator=(const dynamic_eq_plugin &) = delete;

                void init(plug::IWrapper *wrapper, plug::IPort **ports) override;
                void destroy() override;
                void update_settings() override;
                void update_sample_rate(long sample_rate) override;
                void process(size_t samples) override;
                void ui_activated() override;
                void ui_deactivated() override;
        };
    }
}

#endif
