# LSP Dynamic EQ

An eight-band Dynamic Equalizer built on the LSP DSP framework. The project
contains a mono/stereo processing core, an LSP plugin integration, a custom
compact UI, and standalone DSP tests.

> This is a development/integration project, not an official upstream LSP
> release. Build the module against a complete LSP source checkout.

> [!WARNING]
> **AI-authored project:** This project was written with **Qwen3.5:4B** and
> **GPT-6 Luna**. Treat the code and documentation as AI-generated
> contributions: review and test them carefully before using them in
> production. This is an explicit notice, not an official LSP endorsement.

## Features

- Eight independently configurable EQ bands.
- Mono and stereo processing; stereo uses separate filter state per channel
  and a linked detector.
- Parametric filter type, frequency, gain, Q/width, solo and mute controls.
- Per-band Dynamic on/off, threshold, attack, release, ratio, and Peak/RMS
  detector mode.
- Feed-forward and External detector-source choices. External detection is
  available on the sidechain plugin variants and uses the sidechain input
  routed to the selected band.
- A compact **All bands** overview and a detailed panel for each band.
- Filter type defaults to Off; the default compressor ratio is 4:1.

### Dynamic gain behavior

When Dynamic is off, Gain is the band's static EQ gain. When Dynamic is on,
Gain is the maximum signed dynamic adjustment. For example, a Gain setting of
-3 dB gives the band a dynamic range from 0 to -3 dB. Detector level relative to
Threshold and the compressor Ratio determine how far the adjustment moves.

At 1:1, the compressor produces unity gain, so there is no detector-driven
change. A 0 dB Gain setting also means there is no dynamic range.

## LV2 variants

| Plugin | Description |
| --- | --- |
| `dynamic_eq_mono` | Mono, feed-forward detector |
| `dynamic_eq_stereo` | Stereo, feed-forward detector |
| `sc_dynamic_eq_mono` | Mono with an external sidechain input |
| `sc_dynamic_eq_stereo` | Stereo with external sidechain inputs |

The External source choice is useful with the `sc_dynamic_eq_*` variants.
Variants without sidechain audio ports fall back to the program input.

## Build and test

**Read [`modules/lsp-plugins-dyna-eq/README.md`](modules/lsp-plugins-dyna-eq/README.md)
before building.** It is the authoritative module build guide.

In short, use a complete LSP source checkout with its normal build
dependencies, copy this repository's `modules/lsp-plugins-dyna-eq/` directory
into the checkout's `modules/` directory, register `LSP_PLUGINS_DYNA_EQ` in the
checkout's root `modules.mk` and `plugins.mk`, then run `make config` from the
LSP checkout root. Do not replace the upstream makefiles with files from this
repository.

Build the LV2 plugin and UI from that root:

```sh
make -C modules/lsp-plugins-dyna-eq lv2
```

If the local build needs the XRandR workaround, use
`EXT_FLAGS=-UUSE_LIBXRANDR` as in the module README. Standalone DSP tests are
optional and require copying this repository's `nightly-work/` directory into
the LSP checkout; then run `make test` from `nightly-work/`.

## Implementation notes

- The plugin uses LSP `DynamicFilters` for EQ and band detection and one LSP
  `Compressor` per band.
- Filter and compressor state persists across audio blocks.
- Parameter updates use atomic snapshots; the documented control contract
  supports one control-thread writer.
- EQ and compressor parameter changes crossfade between preallocated paths
  over 20 ms.
- The audio processing path uses fixed-size buffers and does not construct DSP
  objects during processing.

## Known limitations

- Host-specific scanning, UI sizing and sidechain routing should be checked in
  the target DAW; standalone DSP tests do not replace host verification.
- Preset/state serialization is not included.
- Dedicated real-time CPU/allocation profiling and sanitizer coverage remain
  incomplete.
- The upstream LSP `DynamicFilters.h` currently emits an unused-parameter
  warning for `set_filter_active`; the upstream header is not modified here.

See [`PROJECT_STATUS.md`](PROJECT_STATUS.md) for the detailed verification
record and remaining work.
