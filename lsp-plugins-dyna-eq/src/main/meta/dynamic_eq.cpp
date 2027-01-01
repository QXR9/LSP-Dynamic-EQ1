#include <lsp-plug.in/plug-fw/meta/ports.h>
#include <lsp-plug.in/plug-fw/meta/registry.h>
#include <lsp-plug.in/shared/meta/developers.h>
#include <private/meta/dynamic_eq.h>

#define DYNAMIC_EQ_VERSION LSP_MODULE_VERSION(1, 2, 0)

namespace lsp
{
    namespace meta
    {
        static const int dynamic_eq_classes[] = { C_FILTER, C_EQ, C_PARA_EQ, C_DYNAMICS, -1 };
        static const int dynamic_eq_clap_mono[] = { CF_AUDIO_EFFECT, CF_MONO, -1 };
        static const int dynamic_eq_clap_stereo[] = { CF_AUDIO_EFFECT, CF_STEREO, -1 };

        static const port_item_t dynamic_eq_filter_types[] =
        {
            { "Off", "eq.flt.off" },
            { "Bell", "eq.flt.bell" },
            { "Hi-pass", "eq.flt.hipass" },
            { "Hi-shelf", "eq.flt.hishelf" },
            { "Lo-pass", "eq.flt.lopass" },
            { "Lo-shelf", "eq.flt.loshelf" },
            { "Notch", "eq.flt.notch" },
            { "Resonance", "eq.flt.resonance" },
            { "Allpass", "eq.flt.allpass" },
            { "Bandpass", "eq.flt.bandpass" },
            { "Ladder-pass", "eq.flt.ladpass" },
            { "Ladder-rej", "eq.flt.ladrej" },
            { NULL, NULL }
        };

        static const port_item_t dynamic_eq_filter_modes[] =
        {
            { "RLC (BT)", "eq.mode.rlc_bt" },
            { "RLC (MT)", "eq.mode.rlc_mt" },
            { "BWC (BT)", "eq.mode.bwc_bt" },
            { "BWC (MT)", "eq.mode.bwc_mt" },
            { "LRX (BT)", "eq.mode.lrx_bt" },
            { "LRX (MT)", "eq.mode.lrx_mt" },
            { "APO (DR)", "eq.mode.apo_dr" },
            { NULL, NULL }
        };

        static const port_item_t dynamic_eq_filter_slopes[] =
        {
            { "x1", "eq.slope.x1" },
            { "x2", "eq.slope.x2" },
            { "x3", "eq.slope.x3" },
            { "x4", "eq.slope.x4" },
            { NULL, NULL }
        };

        static const port_item_t dynamic_eq_filter_select[] =
        {
            { "All bands", NULL },
            { "Band 1", NULL },
            { "Band 2", NULL },
            { "Band 3", NULL },
            { "Band 4", NULL },
            { "Band 5", NULL },
            { "Band 6", NULL },
            { "Band 7", NULL },
            { "Band 8", NULL },
            { NULL, NULL }
        };

        static const port_item_t dynamic_eq_modes[] =
        {
            { "IIR", "eq.type.iir" },
            { "Linear phase (FIR)", "eq.type.fir_lp" },
            { "Linear phase (FFT)", "eq.type.fft_lp" },
            { "Linear phase (SPM)", "eq.type.spm_lp" },
            { "Minimum phase (FIR)", "eq.type.fir_mp" },
            { "Minimum phase (FFT)", "eq.type.fft_mp" },
            { "Minimum phase (SPM)", "eq.type.spm_mp" },
            { NULL, NULL }
        };

        static const port_item_t dynamic_eq_decramping[] =
        {
            { "Off", "eq.decramp.off" }, { "x2", "eq.decramp.x2" },
            { "x3", "eq.decramp.x3" }, { "x4", "eq.decramp.x4" },
            { "x6", "eq.decramp.x6" }, { "x8", "eq.decramp.x8" },
            { NULL, NULL }
        };
        static const port_item_t dynamic_eq_detector_modes[] =
        {
            { "Peak", "sidechain.peak" },
            { "RMS", "sidechain.rms" },
            { NULL, NULL }
        };

        static const port_item_t dynamic_eq_detector_sources[] =
        {
            { "Feed-forward", "sidechain.feed_forward" },
            { "External", "sidechain.external" },
            { NULL, NULL }
        };
        static const port_item_t dynamic_eq_sidechain_filter_slopes[] =
        {
            { "Off", "eq.slope.off" },
            { "12 dB/oct", "eq.slope.12db" },
            { "24 dB/oct", "eq.slope.24db" },
            { "36 dB/oct", "eq.slope.36db" },
            { "48 dB/oct", "eq.slope.48db" },
            { NULL, NULL }
        };

        #define DYNAMIC_EQ_BAND_PORTS(n, freq) \
            COMBO("ft_" #n, "Filter type " #n, "Type " #n, 0, dynamic_eq_filter_types), \
            COMBO("fm_" #n, "Filter mode " #n, "Mode " #n, 0, dynamic_eq_filter_modes), \
            COMBO("s_" #n, "Filter slope " #n, "Slope " #n, 0, dynamic_eq_filter_slopes), \
            SWITCH("xs_" #n, "Filter solo " #n, "Solo " #n, 0.0f), \
            SWITCH("xm_" #n, "Filter mute " #n, "Mute " #n, 0.0f), \
            SWITCH("dy_" #n, "Dynamic processing enable " #n, "Dynamic " #n, 0.0f), \
            LOG_CONTROL_ALL("f_" #n, "Frequency " #n, "Freq " #n, U_HZ, 20.0f, 21600.0f, freq, 0.0025f), \
            CONTROL_ALL("w_" #n, "Filter width " #n, "Width " #n, U_OCTAVES, 0.0f, 12.0f, 4.0f, 0.002f), \
            LOG_CONTROL_ALL("g_" #n, "Gain " #n, "Gain " #n, U_GAIN_AMP, 0.0158489f, 63.0957f, 1.0f, 0.01f), \
            CONTROL_ALL("q_" #n, "Quality factor " #n, "Q " #n, U_NONE, 0.0f, 100.0f, 2.0f, 0.025f), \
            LOG_CONTROL_ALL("th_" #n, "Threshold " #n, "Threshold " #n, U_GAIN_AMP, 0.0000316228f, 3.98107f, 0.1f, 0.05f), \
            CONTROL_ALL("at_" #n, "Attack " #n, "Attack " #n, U_MSEC, 0.1f, 5000.0f, 10.0f, 0.1f), \
            CONTROL_ALL("rl_" #n, "Release " #n, "Release " #n, U_MSEC, 1.0f, 10000.0f, 100.0f, 0.1f), \
            CONTROL_ALL("rt_" #n, "Ratio " #n, "Ratio " #n, U_NONE, 1.0f, 20.0f, 4.0f, 0.01f), \
            COMBO("dm_" #n, "Detector mode " #n, "Detector " #n, 0, dynamic_eq_detector_modes), \
            COMBO("ds_" #n, "Detector source " #n, "Detector source " #n, 0, dynamic_eq_detector_sources), \
            COMBO("shpm_" #n, "Sidechain high-pass slope " #n, "SC HP slope " #n, 0, dynamic_eq_sidechain_filter_slopes), \
            LOG_CONTROL_ALL("shpf_" #n, "Sidechain high-pass frequency " #n, "SC HP freq " #n, U_HZ, 20.0f, 20000.0f, 20.0f, 0.0025f), \
            COMBO("slpm_" #n, "Sidechain low-pass slope " #n, "SC LP slope " #n, 0, dynamic_eq_sidechain_filter_slopes), \
            LOG_CONTROL_ALL("slpf_" #n, "Sidechain low-pass frequency " #n, "SC LP freq " #n, U_HZ, 20.0f, 20000.0f, 20000.0f, 0.0025f)

        #define DYNAMIC_EQ_BANDS \
            DYNAMIC_EQ_BAND_PORTS(0, 20.0f), DYNAMIC_EQ_BAND_PORTS(1, 40.0f), \
            DYNAMIC_EQ_BAND_PORTS(2, 100.0f), DYNAMIC_EQ_BAND_PORTS(3, 250.0f), \
            DYNAMIC_EQ_BAND_PORTS(4, 630.0f), DYNAMIC_EQ_BAND_PORTS(5, 1600.0f), \
            DYNAMIC_EQ_BAND_PORTS(6, 4000.0f), DYNAMIC_EQ_BAND_PORTS(7, 10000.0f)

        // Appended after the existing ports to preserve their LV2 port indices.
        #define DYNAMIC_EQ_SPECTRAL_PORTS(n) \
            SWITCH("sp_" #n, "Spectral processing enable " #n, "Spectral " #n, 0.0f), \
            CONTROL_ALL("ss_" #n, "Spectral sensitivity " #n, "Sensitivity " #n, U_PERCENT, 0.0f, 100.0f, 50.0f, 0.1f)

        #define DYNAMIC_EQ_SPECTRAL_BANDS \
            DYNAMIC_EQ_SPECTRAL_PORTS(0), DYNAMIC_EQ_SPECTRAL_PORTS(1), \
            DYNAMIC_EQ_SPECTRAL_PORTS(2), DYNAMIC_EQ_SPECTRAL_PORTS(3), \
            DYNAMIC_EQ_SPECTRAL_PORTS(4), DYNAMIC_EQ_SPECTRAL_PORTS(5), \
            DYNAMIC_EQ_SPECTRAL_PORTS(6), DYNAMIC_EQ_SPECTRAL_PORTS(7)

        #define DYNAMIC_EQ_COMMON_PORTS \
            AMP_GAIN("g_in", "Input gain", "Input gain", 1.0f, 10.0f), \
            AMP_GAIN("g_out", "Output gain", "Output gain", 1.0f, 10.0f), \
            COMBO("mode", "Equalizer mode", "Mode", 0, dynamic_eq_modes), \
            COMBO("decramp", "Equalizer decramping", "Decramping", 0, dynamic_eq_decramping), \
            LOG_CONTROL_ALL("react", "FFT reactivity", "Reactivity", U_MSEC, 0.0f, 1.0f, 0.2f, 0.001f), \
            AMP_GAIN("shift", "Shift gain", "Shift gain", 1.0f, 100.0f), \
            LOG_CONTROL_ALL("zoom", "Graph zoom", "Zoom", U_GAIN_AMP, 0.00794328f, 1.0f, 0.0158489f, 0.025f), \
            COMBO("bsel", "Band select", "Band", 0, dynamic_eq_filter_select), \
            SWITCH("quant", "Quantize note frequencies when editing", "Quantize Notes", 0), \
            INT_CONTROL_ALL("insp_id", "Inspected filter identifier", "Inspect index", U_NONE, -1, 7, -1, 1), \
            CONTROL_ALL("insp_r", "Inspect frequency range", "Inspect range", U_OCTAVES, 0.0f, 5.0f, 1.0f, 0.005f), \
            SWITCH("insp_on", "Automatically inspect filter when editing", "Auto inspect", 0), \
            MESH("ag", "Amplitude graph", 2, 644), \
            BLINK("fv_0", "Filter visibility 0"), MESH("agf_0", "Amplitude graph 0", 2, 644), \
            BLINK("fv_1", "Filter visibility 1"), MESH("agf_1", "Amplitude graph 1", 2, 644), \
            BLINK("fv_2", "Filter visibility 2"), MESH("agf_2", "Amplitude graph 2", 2, 644), \
            BLINK("fv_3", "Filter visibility 3"), MESH("agf_3", "Amplitude graph 3", 2, 644), \
            BLINK("fv_4", "Filter visibility 4"), MESH("agf_4", "Amplitude graph 4", 2, 644), \
            BLINK("fv_5", "Filter visibility 5"), MESH("agf_5", "Amplitude graph 5", 2, 644), \
            BLINK("fv_6", "Filter visibility 6"), MESH("agf_6", "Amplitude graph 6", 2, 644), \
            BLINK("fv_7", "Filter visibility 7"), MESH("agf_7", "Amplitude graph 7", 2, 644)

        static const port_t dynamic_eq_mono_ports[] =
        {
            PORTS_MONO_PLUGIN,
            DYNAMIC_EQ_BANDS,
            DYNAMIC_EQ_COMMON_PORTS,
            SWITCH("ife", "Input spectrum graph enable", "Input spectrum", 1.0f),
            SWITCH("ofe", "Output spectrum graph enable", "Output spectrum", 1.0f),
            MESH("ifg", "Input spectrum graph", 2, 642),
            MESH("ofg", "Output spectrum graph", 2, 640),
            METER_GAIN("im", "Input signal meter", GAIN_AMP_P_12_DB),
            METER_GAIN("sm", "Output signal meter", GAIN_AMP_P_12_DB),
            DYNAMIC_EQ_SPECTRAL_BANDS,
            PORTS_END
        };

        static const port_t dynamic_eq_stereo_ports[] =
        {
            PORTS_STEREO_PLUGIN,
            DYNAMIC_EQ_BANDS,
            DYNAMIC_EQ_COMMON_PORTS,
            SWITCH("ife_l", "Left input spectrum graph enable", "Left input spectrum", 1.0f),
            SWITCH("ofe_l", "Left output spectrum graph enable", "Left output spectrum", 1.0f),
            MESH("ifg_l", "Left input spectrum graph", 2, 642),
            MESH("ofg_l", "Left output spectrum graph", 2, 640),
            SWITCH("ife_r", "Right input spectrum graph enable", "Right input spectrum", 1.0f),
            SWITCH("ofe_r", "Right output spectrum graph enable", "Right output spectrum", 1.0f),
            MESH("ifg_r", "Right input spectrum graph", 2, 642),
            MESH("ofg_r", "Right output spectrum graph", 2, 640),
            METER_GAIN("iml", "Input signal meter Left", GAIN_AMP_P_12_DB),
            METER_GAIN("sml", "Output signal meter Left", GAIN_AMP_P_12_DB),
            METER_GAIN("imr", "Input signal meter Right", GAIN_AMP_P_12_DB),
            METER_GAIN("smr", "Output signal meter Right", GAIN_AMP_P_12_DB),
            DYNAMIC_EQ_SPECTRAL_BANDS,
            PORTS_END
        };

        static const port_t sc_dynamic_eq_mono_ports[] =
        {
            PORTS_MONO_PLUGIN,
            PORTS_MONO_SIDECHAIN,
            DYNAMIC_EQ_BANDS,
            DYNAMIC_EQ_COMMON_PORTS,
            SWITCH("ife", "Input spectrum graph enable", "Input spectrum", 1.0f),
            SWITCH("ofe", "Output spectrum graph enable", "Output spectrum", 1.0f),
            MESH("ifg", "Input spectrum graph", 2, 642),
            MESH("ofg", "Output spectrum graph", 2, 640),
            METER_GAIN("im", "Input signal meter", GAIN_AMP_P_12_DB),
            METER_GAIN("sm", "Output signal meter", GAIN_AMP_P_12_DB),
            DYNAMIC_EQ_SPECTRAL_BANDS,
            PORTS_END
        };

        static const port_t sc_dynamic_eq_stereo_ports[] =
        {
            PORTS_STEREO_PLUGIN,
            PORTS_STEREO_SIDECHAIN,
            DYNAMIC_EQ_BANDS,
            DYNAMIC_EQ_COMMON_PORTS,
            SWITCH("ife_l", "Left input spectrum graph enable", "Left input spectrum", 1.0f),
            SWITCH("ofe_l", "Left output spectrum graph enable", "Left output spectrum", 1.0f),
            MESH("ifg_l", "Left input spectrum graph", 2, 642),
            MESH("ofg_l", "Left output spectrum graph", 2, 640),
            SWITCH("ife_r", "Right input spectrum graph enable", "Right input spectrum", 1.0f),
            SWITCH("ofe_r", "Right output spectrum graph enable", "Right output spectrum", 1.0f),
            MESH("ifg_r", "Right input spectrum graph", 2, 642),
            MESH("ofg_r", "Right output spectrum graph", 2, 640),
            METER_GAIN("iml", "Input signal meter Left", GAIN_AMP_P_12_DB),
            METER_GAIN("sml", "Output signal meter Left", GAIN_AMP_P_12_DB),
            METER_GAIN("imr", "Input signal meter Right", GAIN_AMP_P_12_DB),
            METER_GAIN("smr", "Output signal meter Right", GAIN_AMP_P_12_DB),
            DYNAMIC_EQ_SPECTRAL_BANDS,
            PORTS_END
        };

        static const bundle_t dynamic_eq_bundle =
        {
            "dynamic_eq",
            "Dynamic Equalizer",
            B_DYNAMICS,
            "rvEhP_PRtzk",
            "Eight-band dynamic equalizer using LSP DSP-units."
        };

        const plugin_t dynamic_eq_mono =
        {
            "Dynamic EQ Mono", "Eight-band Dynamic Equalizer Mono",
            "Dynamic EQ Mono", "DEQ1M", &developers::v_sadovnikov,
            "dynamic_eq_mono",
            {
                LSP_LV2_URI("dynamic_eq_mono"),
                LSP_LV2UI_URI("dynamic_eq_mono"),
                NULL,
                LSP_VST3_UID("deq1m   lqpm"),
                LSP_VST3UI_UID("deq1m   lqpm"),
            LSP_LADSPA_DYNAMIC_EQ_BASE,
                LSP_LADSPA_URI("dynamic_eq_mono"),
                LSP_CLAP_URI("dynamic_eq_mono"), LSP_GST_UID("dynamic_eq_mono")
            },
            DYNAMIC_EQ_VERSION, dynamic_eq_classes, dynamic_eq_clap_mono,
            E_DUMP_STATE, dynamic_eq_mono_ports,
            "plugins/dynamics/processor/dynamic_eq_mono.xml", NULL,
            mono_plugin_port_groups, &dynamic_eq_bundle, 90
        };
        LSP_REGISTER_METADATA(dynamic_eq_mono);

        const plugin_t dynamic_eq_stereo =
        {
            "Dynamic EQ Stereo", "Eight-band Dynamic Equalizer Stereo",
            "Dynamic EQ Stereo", "DEQ1S", &developers::v_sadovnikov,
            "dynamic_eq_stereo",
            {
                LSP_LV2_URI("dynamic_eq_stereo"),
                LSP_LV2UI_URI("dynamic_eq_stereo"),
                NULL,
                LSP_VST3_UID("deq1s   lqpm"),
                LSP_VST3UI_UID("deq1s   lqpm"),
            LSP_LADSPA_DYNAMIC_EQ_BASE + 1,
                LSP_LADSPA_URI("dynamic_eq_stereo"),
                LSP_CLAP_URI("dynamic_eq_stereo"), LSP_GST_UID("dynamic_eq_stereo")
            },
            DYNAMIC_EQ_VERSION, dynamic_eq_classes, dynamic_eq_clap_stereo,
            E_DUMP_STATE, dynamic_eq_stereo_ports,
            "plugins/dynamics/processor/dynamic_eq_stereo.xml", NULL,
            stereo_plugin_port_groups, &dynamic_eq_bundle, 91
        };
        LSP_REGISTER_METADATA(dynamic_eq_stereo);

        const plugin_t sc_dynamic_eq_mono =
        {
            "Dynamic EQ Mono (Sidechain)", "Eight-band Dynamic Equalizer Mono with Sidechain",
            "Dynamic EQ Mono SC", "DEQ1MS", &developers::v_sadovnikov,
            "sc_dynamic_eq_mono",
            {
                LSP_LV2_URI("sc_dynamic_eq_mono"),
                LSP_LV2UI_URI("sc_dynamic_eq_mono"),
                NULL,
                LSP_VST3_UID("deq1ms  lqpm"),
                LSP_VST3UI_UID("deq1ms  lqpm"),
                LSP_LADSPA_DYNAMIC_EQ_BASE + 2,
                LSP_LADSPA_URI("sc_dynamic_eq_mono"),
                LSP_CLAP_URI("sc_dynamic_eq_mono"), LSP_GST_UID("sc_dynamic_eq_mono")
            },
            DYNAMIC_EQ_VERSION, dynamic_eq_classes, dynamic_eq_clap_mono,
            E_DUMP_STATE, sc_dynamic_eq_mono_ports,
            "plugins/dynamics/processor/dynamic_eq_mono.xml", NULL,
            mono_plugin_sidechain_port_groups, &dynamic_eq_bundle, 92
        };
        LSP_REGISTER_METADATA(sc_dynamic_eq_mono);

        const plugin_t sc_dynamic_eq_stereo =
        {
            "Dynamic EQ Stereo (Sidechain)", "Eight-band Dynamic Equalizer Stereo with Sidechain",
            "Dynamic EQ Stereo SC", "DEQ1SS", &developers::v_sadovnikov,
            "sc_dynamic_eq_stereo",
            {
                LSP_LV2_URI("sc_dynamic_eq_stereo"),
                LSP_LV2UI_URI("sc_dynamic_eq_stereo"),
                NULL,
                LSP_VST3_UID("deq1ss  lqpm"),
                LSP_VST3UI_UID("deq1ss  lqpm"),
                LSP_LADSPA_DYNAMIC_EQ_BASE + 3,
                LSP_LADSPA_URI("sc_dynamic_eq_stereo"),
                LSP_CLAP_URI("sc_dynamic_eq_stereo"), LSP_GST_UID("sc_dynamic_eq_stereo")
            },
            DYNAMIC_EQ_VERSION, dynamic_eq_classes, dynamic_eq_clap_stereo,
            E_DUMP_STATE, sc_dynamic_eq_stereo_ports,
            "plugins/dynamics/processor/dynamic_eq_stereo.xml", NULL,
            stereo_plugin_sidechain_port_groups, &dynamic_eq_bundle, 93
        };
        LSP_REGISTER_METADATA(sc_dynamic_eq_stereo);
    }
}
