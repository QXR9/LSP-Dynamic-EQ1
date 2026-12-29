# LSP Dynamic EQ

An eight-band Dynamic Equalizer built on the LSP DSP framework. The project
contains a mono/stereo processing core, an LSP plugin integration, a custom
compact UI, and standalone DSP tests.

> This is a development/integration project, not an official upstream LSP
> release. The LV2 bundle and the source module are built from the LSP source
> tree in this workspace.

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

This repository contains the Dynamic EQ contribution, not a complete,
standalone LSP checkout. To build it, download both this repository and the
full upstream LSP source repository. The Dynamic EQ files must be overlaid onto
the matching paths inside the LSP checkout.

> **Before building:** Read
> [`modules/lsp-plugins-dyna-eq/README.md`](modules/lsp-plugins-dyna-eq/README.md)
> first. It contains the module-specific build prerequisites and instructions.
> The steps below describe how to integrate this repository with a full LSP
> checkout.

### 1. Get both repositories

Choose a workspace directory and clone the full LSP repository and this
Dynamic EQ repository into it. Replace the second URL with the GitHub URL of
this repository:

```sh
mkdir dynamic-eq-work
cd dynamic-eq-work
git clone <LSP_REPOSITORY_URL> lsp-plugins
git clone <DYNAMIC_EQ_REPOSITORY_URL> dynamic-eq
```

The names can differ, but the resulting layout before copying should look like
this:

```text
dynamic-eq-work/
├── lsp-plugins/                 # Full upstream LSP checkout
│   ├── .config.mk               # LSP build configuration
│   └── modules/                 # LSP framework and dependencies
└── dynamic-eq/                  # This GitHub repository
    ├── modules/
    │   └── lsp-plugins-dyna-eq/
    └── nightly-work/
```

### 2. Copy the Dynamic EQ files into the LSP checkout

Run these commands from `dynamic-eq-work/`. They preserve the expected paths
and merge the Dynamic EQ module into the upstream `modules/` directory:

```sh
cp -a dynamic-eq/modules/lsp-plugins-dyna-eq \
  lsp-plugins/modules/
cp -a dynamic-eq/nightly-work lsp-plugins/
```

The new module must also be registered in the full LSP checkout's root
`modules.mk` and `plugins.mk` (do not replace either file with a partial
copy). Add the module definition alongside the other plugin modules:

```make
LSP_PLUGINS_DYNA_EQ_VERSION := 1.0.0
LSP_PLUGINS_DYNA_EQ_NAME    := lsp-plugins-dyna-eq
LSP_PLUGINS_DYNA_EQ_TYPE    := plug
LSP_PLUGINS_DYNA_EQ_URL_RO  := https://github.com/lsp-plugins/lsp-plugins-dyna-eq.git
LSP_PLUGINS_DYNA_EQ_URL_RW  := git@github.com:lsp-plugins/lsp-plugins-dyna-eq.git
```

Also add `LSP_PLUGINS_DYNA_EQ` to the root `PLUGIN_DEPENDENCIES` list in
`plugins.mk`, then regenerate the checkout configuration:

```sh
cd lsp-plugins
make config
```

The final relevant layout must be:

```text
dynamic-eq-work/
└── lsp-plugins/
    ├── .config.mk
    ├── modules/
    │   ├── lsp-plugin-fw/
    │   ├── lsp-dsp-units/
    │   ├── ... other upstream modules ...
    │   └── lsp-plugins-dyna-eq/         # Copied from dynamic-eq/modules/
    └── nightly-work/                     # Copied from dynamic-eq/
        ├── Makefile
        └── src/dynamic_eq/
```

Do not copy the Dynamic EQ repository's root `README.md` over the upstream
LSP repository's root README. The `nightly-work/Makefile` expects its parent
directory to be the full LSP checkout, including `.config.mk` and the LSP
dependency modules. The full checkout must also have the build prerequisites
required by LSP.

### 3. Build and run the standalone DSP tests

From the LSP checkout:

```sh
cd lsp-plugins/nightly-work
make test
```

The Makefile reads `../.config.mk`, creates a local configuration copy under
`nightly-work/build/`, builds the required LSP DSP dependencies, then builds
and runs the mono/eight-band and stereo test executables. It does not fetch
sources. If `.config.mk` is missing, configure the full LSP checkout using its
upstream build instructions before running this command.

### 4. Build the LV2 plugin and UI

From the LSP checkout root:

```sh
make -C modules/lsp-plugins-dyna-eq lv2 EXT_FLAGS=-UUSE_LIBXRANDR
```

This delegates to the LSP plugin framework build and builds the LV2 wrapper
and UI using the regenerated root `.config.mk`. The build products are placed
under `.build/target/lsp-plugin-fw/`.

To compile only the module's metadata, DSP/plugin and UI objects, use the same
module Makefile with the `compile` target instead of `lv2`.

To try it in a host, add the bundle's parent directory to `LV2_PATH`, rescan
plugins, and instantiate one of the four variants above. For External
detection, connect the host's sidechain input and select **External** in the
band's Detector source control.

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
