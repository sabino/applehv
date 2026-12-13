# M68 Camera source used by the accepted manual-input builder

These are the byte-identical original C sources from the archived 4A102
Camera build. `settings.generated.c` contains caller-supplied sensor settings;
the C glue contains exact-build bindings and the disposable input replay used
only to verify the archived module before replacing it with manual input.
`historical_build_camera22.py` is retained byte-identically for the archived
source hash and has hard-coded historical work paths. Run
`scripts/build_pinephone_m68_manual_camera.py` for the public source path.

The builder checks each file against the archived build report and rebuilds
the accepted module before linking the manual-input replacement. The accepted
profile and report remain private inputs. No Apple firmware, extracted
resource, built module or device image is present here. The source was copied
for reproducibility but has not been rebuilt in a fresh checkout.
