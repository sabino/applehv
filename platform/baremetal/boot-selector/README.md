# Original framebuffer boot selector

`menu.c` implements the selection policy; `render.c` draws the 720×1440 screen
with original bitmap lettering. `run.c` connects that same code to a display,
monotonic timer and debounced input backend. It starts twelve seconds after
the first frame is published. Host tests exercise the actual C implementation;
the browser adapter compiles it to WebAssembly.

The newest **ready** OS wins by numeric major/minor/patch version. A preference
breaks equal-version ties: M68 before N45 in the current preview. Disabled
entries remain visible and cannot be selected. Volume navigation pauses the
timer; Power confirms. Recovery is a normal selectable row, with an immediate
Escape/recovery action in the browser. Input at the deadline takes precedence.
A backward clock pauses automatic boot. A backend failure returns zero, which
the caller must route to its existing recovery path.

Build an offline, self-contained preview:

```sh
python3 scripts/build_boot_selector_preview.py --out work/boot-menu-preview
```

Open the generated `index.html`. It returns a simulated selection; it cannot
boot or write to a device. The adjacent buttons and arrow/Enter/Escape keys
exercise the same C state machine. Clicking the canvas pauses the timer.

## Physical integration

The pinned NuttX integration copies these same sources and `pinephone_backend.c`
(as `boot_selector_backend.c`). It initializes the proven PinePhone panel, renders
into a separate back buffer and copies only changed regions into scanout. An
unchanged tick performs no render or present. Countdown updates once per second;
selection updates the old/new rows and status band. Cache cleaning covers only
the published regions. Host tests exercise separate buffers, stride padding,
selection/countdown damage and rejection before any partial invalid copy.

The backend reads Volume from LRADC and Power from
the AXP803 PEK status, and returns the choice across a watchdog reset in A64
RTC `GP_DATA_REG0`. The record carries magic, choice, complement and tail
bytes. It pets the watchdog during polling even when no frame changes.
U-Boot consumes the record before loading any guarded profile; an armed failure
record returns to the reviewed Jumpdrive script.

The exact selector FIT hashes the compressed NuttX image and board DTB. The
stager writes only microSD `/boot.scr` and AHVBOOT
`/selector/{applehv-selector.itb,report.json}`, after verifying the live N45,
M68 and 3.1.3 profile hashes and saving an exact rollback. It does not replace
AHVBOOT `/boot.scr` or mount/write an OS root or data partition.

An earlier unattended phone run physically executed the backend and its twelve-second
3.1.3 default, loaded the guarded 7E18 profile, reached launchd/display and
returned through the one-shot Jumpdrive watchdog path with no panic. Manual
Volume/Power input and a panel photograph remain to be recorded. The revised
buffer/damage backend has a validated private NuttX build; it awaits physical
visual acceptance and has not replaced the accepted selector.
See [Stage 4 and selector acceptance](../../../docs/109-iphone313-stage4-and-selector.md).
