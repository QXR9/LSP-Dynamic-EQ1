# LSP Dynamic EQ

An eight-band Dynamic Equalizer built on the LSP DSP framework. The project
contains a mono/stereo processing core, an LSP plugin integration, a custom
compact UI, and standalone DSP tests.

> This is a development/integration project, not an official upstream LSP
> release. The LV2 bundle and the source module are built from the LSP source
> tree in this workspace.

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

The workspace is expected at `lsp-plugins/nightly-work/` inside an LSP source
checkout. Build and test outputs are written under this directory's `build/`.

### Standalone DSP tests

From `nightly-work/`:

```sh
make test
```

This builds the standalone mono/eight-band and stereo tests against the LSP
DSP-units libraries, then runs them. The tests cover dynamic gain action and
recovery, threshold and ratio behavior, Feed-forward versus External
detection, stereo linking and channel state, planar/interleaved processing,
parameter changes, and non-finite input handling.

### LV2 plugin and UI

From `nightly-work/`:

```sh
make -C ../modules/lsp-plugin-fw/src lv2 \
  CONFIG="$PWD/build/lsp-config.mk" EXT_FLAGS=-UUSE_LIBXRANDR
```

This uses the existing LSP source/build configuration and builds the LV2
wrappers, including the plugin UI. The packaged bundle is:

```text
lsp-dynamic-eq.lv2/
```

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

