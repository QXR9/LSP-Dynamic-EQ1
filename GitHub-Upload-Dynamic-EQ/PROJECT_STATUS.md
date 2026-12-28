# Project Status — LSP Dynamic EQ

**Updated:** 2026-12-28  
**Scope:** eight-band LSP DSP core, registered mono/stereo LSP plugin variants,
LSP XML UI templates, and standalone DSP tests. Host installation and GUI
runtime are not yet verified.

## Summary

The project builds an eight-band dynamic-EQ engine on the real LSP
`DynamicFilters` and `Compressor` APIs. Mono, planar stereo and interleaved
stereo processing are implemented. Stereo uses separate per-channel filter
memories and a linked per-band detector (the greater L/R detector magnitude).

Frequency/Q, static gain and compressor-control changes use a 20 ms dual-path
crossfade. Both filter/compressor paths are preallocated and the alternate path
is kept warm, so switching does not construct DSP objects in the audio callback.

## Verified

`make test` completed successfully on 2026-12-28:

- `test_dynamic_eq`: passed. Includes an eight-distinct-frequency-band
  multitone check, dynamic gain reduction/recovery, threshold-below versus
  threshold-above behavior at 3:1, unrelated-frequency preservation during
  sidechain gain reduction, explicit Feed-forward versus External detector
  selection, maximum dynamic-gain bound and live response-graph value,
  invalid detector-source rejection, coefficient-change
  and compressor-control crossfade transient bound, impulse and deterministic
  noise input, input sanitization, sample-rate checks and concurrent
  single-writer parameter publication.
- `test_stereo_stability`: passed. Includes linked L/R detector action,
  independent channel filter state, planar/interleaved equivalence,
  in-place processing and NaN/Inf containment.
- The test executables were compiled and linked against LSP DSP-units and its
  dependencies. Build outputs remain under `build/`.
- `make test` passed after the dynamic-gain amount change:
  `test_dynamic_eq` and `test_stereo_stability` both passed. Stereo tests
  explicitly verify external sidechain reduction on both program channels.
- Following the default-ratio/UI update, both standalone test executables were
  rebuilt against the existing LSP DSP objects and passed again.

The compile emits an upstream warning in
`modules/lsp-dsp-units/include/lsp-plug.in/dsp-units/filters/DynamicFilters.h`:
`set_filter_active` does not use its `active` argument. This source is read-only
and was not changed. Inspection confirms that this upstream method sets the
filter active regardless of the requested boolean. Prototype bypass therefore
uses unity gain, which is covered by the existing signal-preservation tests.

## LSP plugin integration

- Packaged the current LV2 build in `lsp-dynamic-eq.lv2/` with the shared LV2
  binary, mono/stereo TTL metadata, bundle manifest and license texts.
  `lv2ls` listed both plugin URIs and `lv2info` read both descriptors and all
  128 band controls for each variant, including per-band dynamic switches
  and detector-source selectors.
- The bundle contains both `lsp-plugins-lv2.so` and
  `lsp-plugins-lv2ui.so`. The LV2 build completed with the configured
  `EXT_FLAGS=-UUSE_LIBXRANDR` workaround. The bundle binaries' SHA-256 hashes
  match their build outputs.
- Added mono, stereo, and sidechain Dynamic EQ metadata/ports and a `plug::Module` adapter
  to `modules/lsp-plugins-dyna-processor`. The adapter maps eight bands of
  filter type, dynamic enable, frequency, gain, Q, threshold, attack, release,
  ratio, detector mode and detector source controls to the shared DSP bank.
- Registered all four Dynamic EQ variants with the module's `ui::Factory` and added
  `res/main/ui/plugins/dynamics/processor/dynamic_eq.xml`, using the LSP
  toolkit templates for per-band controls. The factory registration was
  missing in the previous bundle, which prevented the custom Dynamic EQ UI from
  being offered by the LSP LV2 UI.
- Moved the DSP bank's source/header into that module. Standalone tests now
  compile the same DSP source used by the plugin adapter.
- The plugin module `compile` target passed for metadata, DSP and UI C++ objects.
- The targeted framework `all` command completed with exit status 0. Its
  metadata validator reported 200 plugins, 0 warnings and 0 errors; the
  generated registry includes `dynamic_eq_mono` and `dynamic_eq_stereo`.
  CLAP, LADSPA, LV2, VST2 and VST3 wrapper binaries were produced under
  `build/lsp-build/target/lsp-plugin-fw/`.
- UI XML resource parsing/build succeeded; actual host display and interaction
  remain unverified.
- The Dynamic EQ ratio UI now displays a fixed `:1` denominator in both mono
  and stereo layouts, matching the multiband compressor style. XML is
  well-formed and the updated UI was included in the rebuilt bundle. Host
  display and interaction are still unverified. No state/preset serialization
  is included.
- The plugin adapter now calls `update_settings()` at the start of each audio
  block. Previously it was only called during initialization, so host changes
  to band parameters were not published to the DSP bank.
- Each band has a `Detector source` control with Feed-forward (internal
  program input) and External options. The selector is now visible in both
  detailed-band and All bands views. On sidechain plugin variants, External
  selects and band-filters the sidechain for that band's envelope/compressor;
  source changes use the existing dual-path crossfade. Variants without
  sidechain ports safely fall back to program input.
- Each band has a separate Dynamic on/off switch. When off, the Gain control is
  static EQ gain; when on, it is the maximum dynamic boost/cut amount. For
  example, -3 dB sets a dynamic range from 0 to -3 dB; the amount follows the
  selected detector and compressor ratio and is bounded by that target.
- The default compressor ratio is now 4:1 rather than 1:1. At 1:1, the LSP
  Compressor intentionally returns unity gain, so Dynamic mode cannot produce
  detector-driven gain movement. A zero-dB Gain setting still means zero
  dynamic range by design.
- The Band ComboGroup has an “All bands” view plus Band 1–8. All bands are
  visible side by side in a compact overview showing filter type, Dynamic,
  frequency, Gain and detector source. Q/width, threshold, timing, ratio,
  detector mode, solo and mute remain in the selected-band detail view. The
  detail controls use a compact 3-by-4 grid rather than individual padded
  background cards, following the MB Compressor/parametric-EQ layout approach.
- Rebuilt the LV2/UI bundle after the ratio and band-panel changes. `lv2info`
  confirms `rt_0` defaults to 4:1 and `bsel` spans 0–8, with “All bands” at
  index 0 followed by Band 1–8. The sidechain variants retain the `sc` /
  `sc_l` / `sc_r` audio ports and all eight `ds_0`–`ds_7` controls, each with
  Feed-forward and External options. UI XML resources were parsed and embedded;
  all four Dynamic EQ URIs are listed and bundled LV2/UI hashes match the build
  outputs. Actual host GUI rendering and sidechain routing remain unverified.
- Rebuilt the LV2/UI bundle after compacting the overview and detailed panels.
  The source templates parse successfully and the generated resource contains
  the 92-pixel band columns, compact detail grid and detector-source controls.
  LV2 DSP binary remained unchanged; only the UI binary changed in this pass.
- Filter type defaults to Off (not Bell). The live amplitude response uses the
  current dynamic gain and refreshes at approximately 30 Hz, subject to the
  host's mesh-port handoff.

## Remaining gaps

1. **Host/UI verification:** test scanning, instantiation, the Dynamic EQ UI,
   mono/stereo port layout and control automation in a host. Add state/preset
   serialization if required.
2. **Real-time evidence:** callback timing, worst-case CPU, stack use and
   allocation behavior have not been independently profiled in a host. The
   implementation uses fixed-size callback buffers and no explicit locks or
   heap allocations in the prototype processing methods; this is not a
   substitute for an allocator/RT audit.
3. **Sanitizers:** ASan/UBSan test linking was attempted, but this environment
   has no `libasan` runtime (`/usr/bin/ld.bfd: cannot find
   /usr/lib64/libasan.so.8.0.0`). The regular build and tests pass; sanitizer
   coverage remains unverified.
4. **Control contract:** parameter publication supports one control-thread
   writer. Sample-rate changes must happen while audio processing is stopped.

## Next work

1. Rescan/reopen the latest bundle, then test the LSP UI, parameter-to-knob
   mapping, per-band Dynamic switches, and External routing in a DAW/host.
2. Add dedicated real-time allocation/timing checks and denser automation tests.
3. Run ASan/UBSan once the missing runtime is installed/available.

## Build command

From `nightly-work/`:

```sh
make test
```

This compiles the DSP-units dependency target and standalone test executables.
It does not run `make fetch` or build the LSP plugin wrappers.

The authorized LV2/UI bundle build was run from `lsp-plugins/nightly-work/`:

```sh
make -C ../modules/lsp-plugin-fw/src lv2 \
  CONFIG="$PWD/build/lsp-config.mk" EXT_FLAGS=-UUSE_LIBXRANDR
```

Generated mono/stereo and sidechain TTL descriptors, plus the LV2 and UI
shared libraries, were copied to `lsp-dynamic-eq.lv2/`.
