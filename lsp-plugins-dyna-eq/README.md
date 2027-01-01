# lsp-plugins-dyna-eq

Eight-band Dynamic EQ plugin module for the LSP Plugins framework. It provides
mono and stereo variants with feed-forward detection, plus mono and stereo
variants with external sidechain inputs. On each band, the external detector
path has independent high-pass and low-pass cutoff and slope controls.

The module is registered in the parent LSP checkout's `modules.mk` and
`plugins.mk`. After the parent checkout has been configured, build from the
checkout root with:

```sh
make -C modules/lsp-plugins-dyna-eq compile
make -C modules/lsp-plugins-dyna-eq lv2
```

The build requires a complete, configured LSP source checkout and its normal
dependencies. The module is not a standalone replacement for the framework.
