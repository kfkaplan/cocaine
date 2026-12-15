# Debugging, tests and layout

Moved from the README on 2026-11-18.

## Environment variables

For looking into what the system daemons are doing there are a few
environment variables, none of which change anything unless set:

| Variable | What it does |
|---|---|
| `COCAINE_DAEMONS=all`, `none`, or labels | which of Apple's daemons the session may start, instead of the usual list |
| `COCAINE_NO_VIEWER=1` | don't open the viewer window |
| `COCAINE_DUMP=address:bytes:seconds:file` | write that guest memory (hexadecimal address) to `file.<pid>` after that long |
| `kill -INFO <pid>` (not a variable) | write every guest thread's registers and calls to `$TMPDIR/cocaine-threads-<pid>.txt` without stopping the process: where a hung program is waiting. Works on a session launched from the GUI too. On PowerPC it also appends the 16 instructions handed to the interpreter most often since the start ("opcode.extended count", counted always; take two a while apart and subtract to see what a task is doing). It also samples every thread for 3 s (about 1 ms apart) into `$TMPDIR/cocaine-profile-<pid>.txt`: samples per thread, guest code by library, the 300 busiest guest instructions as library + offset, and host functions (waits, cocaine's own). Name an offset from the library's `ppc7400` slice; two libraries can share a name (CoreAudio.framework and CoreAudio.component). Name the functions as in "Reading a crash". |
| `COCAINE_SCRIPT="wait 20; click 300 400; key 28 56; shot /tmp/a.raw"` | play mouse and key actions into the guest's input system: `wait`, `move`, `down`, `up`, `dragto`, `click`, `drag`, `key`; `settle` and `change X Y W H` time how fast the window server and the display respond; `shot FILE` saves the published display at its current mode's dimensions, without forcing a refresh (see `run_input_script` in `src/kernel/iokit.cpp`) |
| `COCAINE_POKE=x,y,seconds` | short for a script that, after that long, clicks at x,y and types 8 and 9 |
| `COCAINE_NOTE_INPUT=1` | for three seconds after each click or key, log every message the window server sends and receives, with times |
| `COCAINE_VIEWER_SNAPSHOT=file.png` | have the viewer save what its window shows, twelve seconds in |
| `COCAINE_VIEWER_SCALE=actual` | viewer sizing: `actual` is one guest pixel per Mac logical point, `integer` uses the largest whole physical-pixel scale fitting the window, `fit` scales proportionally. Also in the View menu (Command-1/2/3). Takes precedence over `COCAINE_VIEWER_DOUBLE` |
| `COCAINE_CLASSIC_VIEW_SIZE=1280x960` | integrated Classic view-only size from the supported resolution list; `COCAINE_VIEWER_SCALE=view` activates it, without changing guest resolution. Integrated Classic also accepts numbered scales `1`-`9` |
| `COCAINE_CLASSIC_INTERPOLATION=lanczos` | integrated Classic sampling: `nearest` (default), `bilinear`, `catmull-rom`, `mitchell`, `bspline` or `lanczos`; also in the game menu and per-app launcher settings |
| `COCAINE_VIEWER_DOUBLE=0` | legacy override: one physical screen pixel per guest pixel, or two with `1`, fitting down if necessary. Only applies when explicitly set; game-specific defaults are retained. The View menu clears this override for that viewer |
| `COCAINE_INTEGRATED=1` | macOS-integrated windows and standard Cocoa/Carbon menus for Leopard programs: each guest window's own backing store is published by `src/kernel/window_bridge.cpp` as `<session>/window-<id>` and shown in a native window (`src/viewer/integrate.mm`; `windows_guest.py` lists the windows); `src/kernel/menu_bridge.cpp` reads menus inside the guest and dispatches native selections on its main run loop. The guest display defaults to the Mac's main screen size in this mode. The launcher's "Integrate windows with macOS" switch sets it |
| `COCAINE_PICK_ANSWER=file` | answer the file picker's requests from `file` instead of showing this Mac's open or save panel. The file is read afresh for each request, so a test can rewrite it between panels: an optional first line `delay N` (seconds, may be a fraction), then one absolute host path a line; no paths means cancel, a missing file is an error. The answer goes through the same checks as a real pick (`src/viewer/picker.mm`): one the real panel could not give (a file where only folders are allowed, several where one is, a type the panel would grey out) or a place the guest can't reach is an error, which the guest sees as cancel |
| `COCAINE_PICK_OPEN=path`, `COCAINE_PICK_SAVE=path` | the same for one kind of panel, without a file: paths separated by newlines, set but empty for cancel. `COCAINE_PICK_ANSWER` comes first if both are set. `tests/run.sh` sets both empty, so no test can put a real panel on the screen |
| `COCAINE_PICK_DELAY=seconds` | with `COCAINE_PICK_OPEN` or `COCAINE_PICK_SAVE`: wait that long before answering, as a person would (the helper still leaves at once if the guest goes away) |
| `COCAINE_PICK_LOG=file` | append one line to `file` for each request the file picker's helper gets: `request`, then every field as `key=value` with tabs between (tabs, line ends and backslashes inside a value written as `\t`, `\n`, `\r`, `\\`). Counting the lines proves a script really reached a panel |
| `COCAINE_PICK_REAL=1` | show the real panel even with `COCAINE_NO_VIEWER` or `COCAINE_SCRIPT` set. Without it such a run has nobody to answer a panel, so the helper answers cancel ("no viewer - file picker answered cancel") |
| `COCAINE_GUEST_PANELS=1` | leave AppKit's open and save panels alone: nothing of `src/kernel/panels.cpp` is planted and a guest builds Leopard's own panel, which dies in Disk Arbitration. For working on the panels themselves |
| `COCAINE_NOTE_MSG=number,first-last` | log every process that sends one of those Mach requests, and the answer it gets |
| `COCAINE_CALLS=address,address` | log each call a PowerPC guest makes to one of those addresses, with its arguments |
| `COCAINE_WATCH=address` | log each PowerPC store of a word to that address, and the code that made it |
| `COCAINE_SESSION_TRACE=1` | log every request the session server receives, with its sender |
| `COCAINE_DAEMON_STRACE=1` | pass `--strace` to every daemon the session starts; their system calls land, interleaved, in the session log |
| `COCAINE_TRACE_BYTES=n` | how many bytes of each Mach message `--strace` shows (48 unless set); more helps when working out a protocol |
| `COCAINE_NOTE_PATCHES=file` | append a line to `file` each time CoreGraphics is mapped, saying how many of the display-size patches took |
| `COCAINE_JIT=0` | interpret guest code instead of translating it |
| `COCAINE_CLASSIX_MATH=1` | in an opt-in Classix build, route PPC `libSystem` `ceil` through Classix MathLib |
| `COCAINE_CLASSIC_68K=1` | in an opt-in Classix build, run the experimental 68k CODE loader; `--max-insns` optionally bounds execution |
| `COCAINE_CLASSIC_QD_BRIDGE=1` | with `COCAINE_CLASSIC_68K=1` and a Leopard sysroot, enable the partial in-process PowerPC QuickDraw and default-volume bridges; the separate PowerPC bootstrap has a 500-million-instruction limit |
| `COCAINE_CLASSIC_PRESENT=1` | with the 68k QuickDraw bridge, present its session-sized 8-bit screen through Leopard's window server and enable limited mouse and keyboard input; integrated startup overrides this to `0` to avoid rendering an unseen duplicate desktop; uses the normal display size and viewer scaling modes, but full window management is not supported |
| `COCAINE_CLASSIC_INTEGRATED=1` | opt-in native macOS windows and menus for the standalone 68k QuickDraw bridge instead of the whole-desktop viewer; the launcher's 68k integration switch explicitly sets this to `1` or `0` and defaults to off. Leopard runs still use the desktop viewer |
| `COCAINE_CLASSIC_LOCAL_SCRAP=1` | opt into process-local 68k Scrap Manager data instead of sharing the integrated host clipboard |
| `COCAINE_CLASSIX_TRACE_CALLS=file` | in an opt-in Classix build, append each native PPC callback's symbol name, input registers and up to 8 saved LRs from the stack back chain (`bt=`), followed by its `r3` result when it returns; `FillRect` records port, bounds, pattern, colors, surface size and dirty region, while `DrawPicture` records the PICT, port, rect, context/image dimensions, destination, transform and clip |
| `COCAINE_CLASSIX_TRACE_DRAWING=1` menu diagnostics | `CLASSIX_MENU_SELECTION_TRACE` records native menu-selection requests and results, including cancellations |
| `COCAINE_CLASSIX_TRACE_DRAWING=1` | in an opt-in Classix build, print `DrawPicture`, `CopyBits`, `FillRect` and `EraseRect` details, screen-port opens and closes, `InvalRect` calls, up to 64 QuickDraw random reseeds, bounded local/global coordinate conversions and TextEdit geometry, full-port clears, large `CopyBits` source-pixel hashes, bounded palette-animation calls and recolored-pixel counts, `BeginUpdate`/`EndUpdate` window, caller and dirty-rectangle details, port transitions, non-null `GetNextEvent` results (event kind, message, caller, and mask), the first null result, up to eight PPC VBL install and removal results and 16 callback dispatches, the first PPC callback with procInfo `0x9802`'s target, TOC, and 32 instruction words, and native callback names to standard error; the Run tab's QuickDraw trace toggle enables it for PEF runs and it is off by default, while an inherited nonzero value still enables it; interpreter trace settings are cached for the process lifetime |
| `COCAINE_CLASSIX_TRACE_IMPORTS=1` | in an opt-in Classix build, log symbols resolved from native libraries |
| `COCAINE_CLASSIX_TRACE_SOUND=0` | in an opt-in Classix build, suppress routine InterfaceLib, Sound Manager, MixedMode 68k and PPC callbacks (including PPC target/resolved-address lines, the first 256 unique PCs and code words in the first selector-0x00, selector-0x07, selector-0x0d, and selector-0x0f callbacks and scheduled-task callback, selector-21 VBL instruction traces, the last 12 instructions for the first eight nonzero scheduled VBL returns or when a callback hits an unsupported trap, Mixed Mode descriptor, or unmapped-memory fault, with register/stack context for unsupported descriptor dispatch, and MDRV work-area, state, and 16-byte data-target summaries for the first eight callbacks then every 60th callback; reads and writes across the 0xC04-byte MDRV data allocation are logged up to 128 each), sound-resource (`snd `, MIDI, instrument, driver, effect, and song), and Gestalt traces; VIA reads and writes, including zero-value offset-0 accesses, are logged for the first 64 accesses each; non-silence SoundBase writes for the first 32 writes, and peaks for the first eight VBL blocks then once per second; errors remain visible |
| `COCAINE_CLASSIC_SOUND_TIMING=1` | log monotonic timestamps for SoundBase underruns and the first overrun, double-buffer underruns, `underrun_edge_peak` (signal amplitude at transitions into/out of underrun silence), host render timing (68k reports every 64 completions and when stopped), and Classix native calls taking at least 30 ms; native call duration can include guest callbacks and VBL servicing |
| `COCAINE_JIT_BARRIERS=1` | Intel translator: put a memory barrier after every guest instruction (an experiment in memory ordering; slow) |
| `COCAINE_JIT_CACHE=0` | turn off the translator's cache of floating-point and vector registers (every read loads from the PPCState, every write stores to it): for telling whether a wrong result comes from the cache |
| `COCAINE_JIT_LOOPS=0` | PowerPC translator: don't translate a block that branches back to its own start a second time as a loop (keeping its floating-point and vector registers cached from one time round to the next): for telling whether a wrong result comes from loop mode |
| `COCAINE_JIT_DUMP=1c00a000-1c00b000` | PowerPC translator: write each block starting in that guest range to `$TMPDIR/cocaine-jit-<pid>.txt`, each guest instruction with the ARM64 words made for it (the block's cold code after its last); disassemble with Capstone |
| `COCAINE_JIT_RETURNS=0` | both translators: calls and returns through the block table only, without the ring of return addresses that lets a return be a host `ret` |
| `COCAINE_JIT_CONTINUE=0` | PowerPC translator: the code after a `bl` is a block of its own, not the rest of the caller's block |
| `COCAINE_JIT_LAYOUT=0` | PowerPC translator: no conditional branch laid out to fall through and patched straight to its target |
| `COCAINE_JIT_CARRY=0` | PowerPC translator: make XER's carry for every instruction that sets it, read or not |
| `COCAINE_JIT_SWAPS=0` | PowerPC translator: no block keeps a busy r13-r26 in the host register of a register it doesn't use |
| `COCAINE_JIT_STATS=1` | on exit, say how much was translated and which instructions were left to the interpreter (AltiVec ones too: opcode 4 with the low 6 bits for the three-source forms, else the low 11); a number of seconds instead also reports then, for programs that don't end. The PowerPC line ends with the time spent translating. The Intel report also counts each way translated code was left (block lookups, countdowns, links, stops) and the calls of the interpreter's shifts, and lists the 24 places that worked their flags out from a note most often, with the note and the code bytes around each |
| `COCAINE_FAULT_MEM=r6:160,@2eebd0:16` | when a guest crashes, or its threads are dumped (`kill -INFO`), also print memory at those registers or addresses: `r0`-`r31` on PowerPC, `eax`-`edi` (as `esp:64`) on Intel, whose words print little-endian (the crash report always names the library each caller is in) |
| `COCAINE_NAN=1` | report the first places a PowerPC guest's floating point arithmetic makes a NaN out of numbers, with the inputs (interpreted, so slow) |
| `COCAINE_GL_FRAME=n:file` | save OpenGL frame n, as cocaine read it back from the Mac's GPU, to `file` (raw, A R G B, bottom row first) |
| `COCAINE_GL_LEGACY_TEXTURE_FILTER=1` | newly created 2D textures default to linear minification; DXT 2D textures clamp their maximum mip level to the supplied contiguous chain, within the guest's requested maximum. Explicit minification/magnification filters remain unchanged. Fixes Halo's radar and dark gun-smoke blocks. The launcher enables it for PowerPC and 32-bit Intel Halo/Halo Demo, including app bundles and universal binaries, unless this variable is already set |
| `COCAINE_GL_FPS=60` | the most frames a second an OpenGL game is shown at (120 unless set; 0 for no limit) |
| `COCAINE_GL_LOW_LATENCY=1` | enable View > Low Latency at startup; leave unset for the usual timing. The menu changes it for the running session |
| `COCAINE_DISPLAY=1280x1024` | the guest display's size (largest conventional mode fitting the host's available logical desktop, allowing room for the viewer's frame; 1280 x 800 with no screen). Resolved once and inherited by the session. Postal 2 keeps its 1024 x 768 default and Snes9x HQ! its 1280 x 800, with doubled viewer pixels; the launcher keeps Ghost Recon Demo at 800 x 600. Tests use 1280 x 1024 |
| `COCAINE_WALLPAPER=path` | the guest's desktop picture, a JPEG or PNG on this Mac (`images/linen.jpeg` by default, else Leopard's `DefaultDesktop.jpg`); `none` leaves the window server's plain grey (see `src/kernel/wallpaper.cpp`) |
| `COCAINE_MENU_LOGO=apple` | keep Apple's logo in the guest's menu bar instead of cocaine's (a pile of powder, drawn in each logo's colour into a copy of Leopard's art file, `.cocaine/art/` in the system root; see `src/session/art.cpp`) |
| `COCAINE_UI_SCALE=2` | opt into Leopard's unfinished resolution-independent drawing (1 by default for all display sizes). Values from 1 to 3 override the default; larger-than-1 drawing can break QuickDraw/SDL coordinates and clip windows |
| `COCAINE_AL_DUMP=dir` | write each buffer of sound a game hands OpenAL to `dir`, one raw file each, 16-bit samples in this Mac's byte order, named by order, buffer, format and rate (see `src/al/al.cpp`) |
| `COCAINE_AL_TRACE=1` | log each OpenAL call that leaves an error, and the source, listener and buffer-name calls with their arguments |
| `COCAINE_AUDIO_DUMP=file` | also write everything the guest plays to `file`, as raw 44.1 kHz stereo 32-bit floats |
| `COCAINE_FAULT_CODE=1` | when an Intel guest crashes, also print the code around the instruction and the native backtrace; also prints host backtraces for unmapped guest accesses. Classix PEF host faults additionally report the guest allocation containing the fault address; PPC interpreter failures dump registers, nearby code at the fault PC and LR, 32 bytes at r5, 48 bytes of stack memory, and up to 16 valid stack frames with saved-register areas. They also report the last 32 direct guest calls and the last negative signed-halfword load per register, including its base, offset, source address and memory at the time of the fault; these historical loads may no longer correspond to current register values. The GUI enables this for Classix PEF runs unless overridden |
| `COCAINE_ABORT_REGS=file` | when a guest aborts (sends itself SIGABRT or another crash signal with no handler), append its pid, program, registers and callers to `file`. A file because daemons point their stderr at `/dev/null` |
| `COCAINE_TEST_JOBS=n` | how many checks `tests/run.sh` runs at once (one for each performance core by default) |
| `COCAINE_JIT_MAP=file` | both translators: at exit, write each translated guest instruction's host address, guest address, bytes and host words to `file`, to put guest instructions to the `???` addresses of a `sample` profile (join them by address: the entry at or below) |
| `COCAINE_JIT_CR=0` | PowerPC translator: make every compare's CR field, even when only the branch after it reads it (from the host's flags) |
| `COCAINE_JIT_VERIFY=1` | run each translated Intel SSE instruction through the interpreter too, and report any difference |
| `COCAINE_JIT_POISON=1` | report any read of flags the Intel translator decided nobody reads |
| `COCAINE_JIT_SKIP=70,62` | leave those Intel SSE instructions (by second opcode byte) to the interpreter |
| `COCAINE_JIT_FLAGS=0` | Intel translator: work out every instruction's flags, skip none, fuse no compare with its branch (3 is the usual) |
| `COCAINE_JIT_BUDGET=1` | Intel translator: check the countdown at the top of every block, not only on backward and indirect exits |
| `COCAINE_JIT_CONDSITES=0` | Intel translator: no forward conditional jump as a single `b.cond` patched to its target |
| `COCAINE_JIT_SLOTS=0` | Intel translator: no base-register slots (x9-x11) for `[reg+disp]` operands |
| `COCAINE_JIT_WRITABLE=0` | Intel translator: interpret code in writable memory instead of translating it |
| `COCAINE_JIT_MATHS=0` | have the Intel translator leave floating point and vector instructions to the interpreter, as it did at first |

Drawing tracing also logs the first native call at each of up to 8192 PPC return addresses as `CLASSIX_DRAW_CALL`, to identify imported calls made by guest drawing routines.

The QuickDraw trace also records bounded Classix dialog creation, user-item
installation and drawing, modal update-filter results, and distinct TextBox
rectangles, foreground and background colors, and background-color changes.
It does not record TextBox contents.

For Classic timing investigations, reproduce the launcher's environment, not
just the chosen runtime binary: it sets `COCAINE_CLASSIC_PRESENT=1` alongside
the selected integration mode. Match the application's guest resolution,
view scale and interpolation too. Omitting presentation or using different
display settings can hide the actual rendering cost; integrated mode must
suppress the desktop render path as well as its viewer. The focused
`classic-integrated-presentation` and `classic-integrated-event-polling`
tests cover exclusive presentation and coalesced native event pumping while
retaining queued keyboard delivery. `classic-integrated-interpolation`
checks actual GPU pixels for filter differences, orientation, linear-light
blending, source color profiles, alpha and Retina sizing. It also bounds
rendering-context creation and requires native frame delivery without CGImage
readback. A new
context per draw or a synchronous enlarged-image readback can cause audio
gaps even when nearest-neighbor replay has no underruns. Profile with the
Zero underruns also do not prove continuous resampling: a future buffer that
arrives just before the next render callback must not change any sample already
played. `classix-sound` compares the complete rendered prefix as well as output
after refills. `classic-runtime` checks that an interrupt-enabled clock-poll
loop preserves elapsed ticks without burning a full CPU core. Profile with the
actual settings, then measure unprofiled playback too: sampling itself can
disturb short audio deadlines.

When ModalDialog finds a non-dialog front window, its error includes the guest
caller, current port and up to 32 window addresses, kinds and visibility states.

For Classix InterfaceLib changes, build `cocaine` (for example,
`cmake --build build/classix --target cocaine`) to refresh the bundled
`ClassixInterfaceLib`; building only `classix-interfacelib` leaves the bundle
used by the launcher stale.

Standard File regressions are `classix-standard-file` (ABI, callbacks, type
filtering, working directories, cancellation and physical home privacy) and
`classix-standard-file-ui` (head IPC, native panel presentation and cancellation).
The filesystem tests create fixtures beneath their working directory.
CTest injects the test-only `classix-test-home` interposer to give
`classix-fsspec` and `classix-standard-file` a synthetic fixture home; production
privacy code has no override, even when the checkout itself is in `~/Library`.
`classix-file-eof-leopard` exercises the real Leopard-backed Classix data-fork
transport; `classix-fsspec-leopard` exercises resource validation through the
service, catalog enumeration, Finder metadata and FCB fork sizes. `classix-sound-file-api-leopard`
checks service-backed sound reads and file-mark preservation.
`classix-filesystem-client` checks descriptor passing, directory enumeration,
resource and Finder metadata reads, Leopard catalog dates and fork sizes, and
identity after a file's original pathname is replaced. Run from the checkout
under `~/Library`, `classix-fsspec-leopard` exercises the catalog fallback,
because the guest can't see its fixtures by path; run it from `/tmp` to use
Leopard's catalog. `classic-runtime` checks the 68k File Manager bridge's
refnum mapping, async completions and teardown against a fake, and
`classic-launch` runs a 68k program that creates, writes, reads back and
inspects a file through real Leopard CarbonCore, in both CPU modes.
`classic-runtime` checks private resource-dialog text handles, mutation isolation
and disposal without a presenter. `classic-integrated-native` runs synthetic
DLOG/DITL guests through direct and callable traps, item/text/control access,
TextEdit setup, user-item pen-state save/restore, modal filter callbacks and
native radio/button clicks and text round-trips. Missing, truncated, unsupported
and invalid-callback resources fail before modal presentation. These fixtures
do not automate Widget Workshop or test microphone capture.
`classic-integrated-standard-file-background` checks that hidden or disposed
guest windows remain visible behind native open and save panels as non-interactive
snapshots, and that closing the panel removes them.
`classic-runtime-test --pixel-pattern` checks direct and callable 68k `FillCRgn`
with complex regions; `classic-monochrome.py` checks Leopard rendering of color,
monochrome and table-free pixel patterns with clipping in both CPU modes.
`build/classix/classic-runtime-test --dialog-residency-hints` checks the obsolete
68k `CouldDialog`, `FreeDialog`, `CouldAlert` and `FreeAlert` traps through direct,
callable and auto-pop entries. They consume one signed-word ID and do nothing
else, matching the System 7-and-later Dialog Manager rather than the original
diskette-era resource-residency operations. The historical Dialog Manager's
`CouldDialog`, `CouldAlert`, `FreeDialog` and `FreeAlert` entries all share
`DoObsoleteExit` ([source](https://github.com/elliotnunn/supermario/blob/master/base/SuperMarioProj.1994-02-09/Toolbox/DialogMgr/DialogMgr.a)).
The test checks absent/malformed resources, unchanged loaded-handle flags,
no resource preloading, preserved resource-loading/error/alert-stage state and
invalid stacks, without requiring Dialog Manager initialization or presentation.
With `--trace`, 68k `Alert` logs substituted button/static-text labels before
requiring integrated presentation, so alerts can be diagnosed headlessly.
Quotes, backslashes, controls and non-ASCII MacRoman bytes are escaped; output
is absent without `--trace`. `classic-runtime-test --alert-trace` checks this
without a QuickDraw bridge or native presenter.
`classic-runtime-test --grow-zone` checks 68k `SetGrowZone` registration through
direct and callable OS traps, NIL removal, Pascal callback arguments/results,
nonzero-result retries, zero-result termination, CPU/stack preservation and
protected-handle resizing after a callback disposes an emergency handle.
An unproductive callback is stopped with a diagnostic and allocation failure
after 64 consecutive calls without increasing total free space or the largest
free block (measured after purging/compaction). Actual incremental freeing resets
the guard; tests cover 80 small frees, transient bookkeeping-only callbacks and
a repeatedly positive callback that makes no heap progress.
The default application arena invokes its callback only after compaction and
purging fail; the needed size is the modeled arena's aligned physical allocation
(it has no inline Classic block headers). `GZRootHnd`/`GZSaveHnd` exposes the
protected handle during the call and is restored afterward. The callback bridge
supports pointer/handle disposal, emptying and real handle-state operations;
callbacks must not allocate, load code segments or present UI. Arbitrary custom
heap allocation and custom/system-heap grow-zone execution remain unsupported.
Semantics: [SetGrowZone](https://dev.os9.ca/techpubs/mac/Memory/Memory-125.html)
and [MyGrowZone](https://dev.os9.ca/techpubs/mac/Memory/Memory-147.html).
`classic-runtime-test --reserve-memory` checks `ReserveMem`/`ResrvMem`
(`0xa040`, system variant `0xa440`) through direct/callable entries. Reservation
plans a low-address contiguous gap by relocating unlocked handles upward,
including across fixed pointers/locked handles without touching their storage;
it does not allocate or retain a reservation. Compaction, purging and the
existing application grow-zone recovery are used when necessary. Tests cover
data preservation, the next handle's placement, unchanged free-byte counts,
purging, system/default isolation, zero/negative requests and custom-zone errors.
Both modeled heaps already have their full fixed extent; arbitrary custom zones
and expanding those arenas remain unsupported.
Reference: [ReserveMem](https://dev.os9.ca/techpubs/mac/Memory/Memory-98.html).
`classic-runtime-test --application-limit` checks `SetApplLimit` (`0xa02d`)
through direct/callable entries, including absolute byte limits, `MemErr`,
`MaxApplZone` interoperability, application-versus-current-zone behavior and
unchanged existing allocations. `ApplLimit` at low memory `0x130` starts at the
modeled application arena's upper boundary (`0x00d00000`); supported setter
calls update it without shrinking the already-expanded heap. Limits above that
fixed arena and custom application zones return `memFullErr` without changing
the limit. Direct low-memory replacement of the application-zone/limit globals
remains unsupported by `MaxApplZone`; use the supported setter.
Reference: [SetApplLimit](https://dev.os9.ca/techpubs/mac/Memory/Memory-140.html).
`classic-runtime-test --os-trap-patching` checks per-runtime legacy
`SetTrapAddress` (`0xa047`, compatibility `0xa147`), `SetOSTrapAddress`
(`0xa247`) and existing `SetToolTrapAddress` (`0xa647`) interoperability.
Legacy get/set calls classify the low nine-bit number identically:
`0x00`–`0x4f`, `0x54` and `0x57` select the OS table; all other numbers select
the toolbox table. Explicit OS/toolbox calls use their respective eight-/ten-bit
indices. Getters read back installed patches, including invalid addresses;
bad targets/stacks are rejected when dispatched, rather than silently ignored.
OS A-line patch calls supply the full instruction in D1.w, preserve its high
word on entry, restore D1/D2/A1/A2 and (unless bit 8 requests an A0 result) A0,
and set N/Z from D0.w while clearing V/C and preserving X on return.
The obsolete A046 getter retains its A0-return compatibility behavior.
Saved native entries bypass the patch table for JMP head chains and JSR tail
chains, retaining SYS/CLEAR/selector flags from a matching D1 instruction.
Restoring an original native OS stub restores that entry's default variants.
A raw JSR to a getter's returned patch address is a register-routine call, not
an A-line dispatch: the caller supplies D1 flags and gets no dispatcher register
preservation. Tests cover both paths, nested OS traps, originally unsupported OS
entries, table isolation, restoration and independent runtime instances.
This models application-local patches, not cross-process/system-wide patches or
Apple's come-from patch machinery. The separate restricted callback interpreter
does not gain general OS patch execution support.
References: [SetTrapAddress](https://dev.os9.ca/techpubs/mac/OSUtilities/OSUtilities-186.html),
[SetOSTrapAddress](https://dev.os9.ca/techpubs/mac/OSUtilities/OSUtilities-179.html)
and [OS trap calling conventions](https://dev.os9.ca/techpubs/mac/OSUtilities/OSUtilities-170.html#HEADING170-71).
`classic-runtime-test --resource-disk-size` checks `GetResourceSizeOnDisk`
(`SizeResource`, `0xa9a5`) through direct, callable and auto-pop entries.
The result uses the resource fork's parsed byte length, not the current handle
size, and does not load or decompress data. Resized, emptied, unloaded,
compressed and zero-length resources are covered; detached/released/nonresource
and NIL handles return -1 with `resNotFound`. Resource forks remain read-only.
Reference: [GetResourceSizeOnDisk](https://dev.os9.ca/techpubs/mac/MoreToolbox/MoreToolbox-82.html).
`classic-runtime-test --resource-attributes` checks `GetResAttrs` (`0xa9a6`)
through direct, callable and auto-pop entries. It returns the resource map's
attribute byte in a zero-extended Pascal word, independently of Memory Manager
handle flags, without loading even compressed resource data. Unloaded/emptied
resources remain valid; detached, released, nonresource, NIL, arbitrary and
corrupted handles return zero with `resNotFound`. A successful query clears
`ResErr`, preserving `MemErr` and `ResLoad`. `SetResAttrs` remains unsupported.
Reference: [GetResAttrs](https://dev.os9.ca/techpubs/mac/MoreToolbox/MoreToolbox-60.html).
`classic-runtime-test --open-df-directory` checks non-hierarchical `OpenDF`
(`HFSDispatch` selector `0x1a`, trap `0xa060`) with poisoned `ioDirID`.
The bridge sends directory ID zero to `PBHOpenDFSync` to use the current
working directory, then restores the caller's unused field; hierarchical
`HOpenDF` (`0xa260`) keeps its explicit directory ID. Direct/callable forms and
success/error results are checked against a fake backend without launching UI.
`build/classix/classic-integrated-native-test --alert-icons` runs only the shared
68k alert icon regressions: application/system monochrome and matching color
resources, application-resource precedence, reload after `ReleaseResource` and
`DetachResource` (including detached-data independence), enabled
icon activation, disabled selection rejection, and missing/truncated/malformed
icon resources. It bypasses the earlier dialog-control fixtures.
`build/classix/classic-integrated-native-test --dialog-icons` runs the normal
DLOG/DITL icon cases without creating a native presenter: application and system
monochrome/color resources, live item lookup/replacement, redraws, color-icon
disposal versus retained resource handles, enabled/disabled modal hits and
missing/malformed resources, through direct and callable dialog traps.
`build/classix/classic-integrated-native-test --dialog-pictures` checks enabled
and disabled picture hits through direct and callable traps and native activation.
`classic-integrated-native --keyboard-input` checks native keyboard delivery
before a mouse click, `GetKeys`-only polling and its Classic bit layout, and
Delete character translation without consuming the queued key events.
`classic-runtime` checks that `StillDown` observes both the host mouse button
and pending mouse events without dequeuing them, including a released button
with an empty event queue.
`classic-integrated-native --dialog-edit-text` checks full-letter visibility
in an 11-by-15 Classic edit rectangle, both in the field and its active editor.
`classix-alias-leopard` runs from `/tmp` so Leopard can see its fixtures and
checks Classix alias creation, relative and minimal aliases, resolution after
rename, handle growth and rejection of targets outside the exposed roots.

Mixed Mode faults include the 68k A2 operand register. When a truncated
24-bit pointer matches multiple guest mappings, the sound trace lists the
conflicting full addresses and allocation names; the bridge rejects that
read instead of selecting an unrelated allocation.

QuickDraw copy traces sample guest-backed and surface-backed destinations separately,
including copies rejected by clipping; `emptyAt` identifies the first empty
intersection and `sample` is the count in that category.

## Tests

```bash
ctest --test-dir build --output-on-failure
```

`tests/run.sh` (the `guest-programs` test) runs its checks side by side as
background jobs, `COCAINE_TEST_JOBS` at a time, each writing to a numbered file
in `<work>/results`; the files are printed in order at the end and the totals
counted from their `ok`, `FAIL` and `skip` lines. A new check goes inside
`throttle; next_out; ( ... ) >"$out" 2>&1 & started`, or through `real`,
which does that itself. About 100 seconds on an M-series Mac (it was nine
minutes one at a time). A check that plays a timed `COCAINE_SCRIPT` must
leave room: under load a session takes longer to reach its window server,
and the script's clock starts there.

For focused Classic window, desktop repaint and visibility checks, use
`ctest --test-dir build/classix -R '^classic-window$' --output-on-failure`.
It requires the Leopard sysroot and skips if that root is unavailable.
The Classic runtime's named manager tests live in `tests/classic-runtime-*.cpp`;
the shared fixtures are in `tests/classic-runtime-support.h`, while
`tests/classic-runtime.cpp` retains the callback and end-to-end harness.
The [README](../../../README.md#building-and-running) describes configuring
the optional Classix build and running its `classic-` and `classix-` tests.
The [Classic execution overview](how-it-works.md#classic-execution-paths)
distinguishes standalone 68k, Classix PPC and Mixed Mode callbacks.

Each test in `tests/guest/` is built as a guest program and as a reference,
and the emulated program must print exactly what the reference prints, bit
for bit. Each is run twice, translated and interpreted, and each way must
match. A second, quick test checks every ARM64 instruction the translators
can emit against the system's assembler
(`tests/a64-check.sh`). The `ppc-fpscr` test compares translated and
interpreted FPSCR saves and restores across field masks and rounding modes.
There are three kinds of reference:

- Plain C tests (`t_int`, `t_fp`, `t_fma`, `t_signal`) are built natively for
  this Mac. `t_signal` interrupts a long calculation with a timer's signals
  and checks that the result comes out the same.
- The Intel-only tests (`t_x87`, `t_sse`) are built for 64-bit Intel and run
  under Rosetta, which has a real x87 and SSE to compare against. They are
  skipped if Rosetta isn't installed.
- No current Mac has AltiVec, so `t_altivec` writes every operation twice:
  the real instruction for PowerPC, and a plain C model of the documented
  behaviour for the reference.

If a system root has been imported, the tests also run real Mac OS X programs
from it on both CPUs and check their output. That includes a shell script
(`tests/guest/procs.sh`) that exercises processes, pipes and signals, Python
programs that use threads and fork from them, and `t_ipc`: two processes
exchanging Mach messages with port rights and out-of-line memory in them.
`task-for-pid.py` checks self and child task lookup, immediate post-fork
lookup, exec, process exit, and rejection of processes outside the session.
`access-extended.py` asks the kernel's several-questions-at-once permission
call what Carbon asks, and `save.py` saves Cocoa documents (PyObjC, no
window) onto files that already exist, with a backup, and over a file with
an access control list. Both work in the guest system's own Library; give
either a folder name as its argument to run it somewhere else.

`speech.py` checks that two spoken messages finish without a main run loop;
the test runner also checks that the audio contains nonzero samples.
Three of Apple's daemons are tested through their clients: the guest system
must know the person running the tests by name, and one program must hear a
notification that another posts (`tests/guest/notify.sh`). And Calculator is
run on both CPUs. It must come up in front with Apple's window server
behind it and be handed a key typed some seconds in (which takes the window
server, the font server, the login window and the whole input path). If the
keys for the Intel system programs aren't there, the Intel one must instead
get as far as it can: through Launch Services to asking for the window
server.

Two host tests cover the file picker's helper without any guest or panel.
`picker` (`tests/picker.mm`, which includes `src/viewer/picker.mm` the way
`tests/viewer-resize.mm` includes the viewer) checks its plain functions: the
messages, the open panel's type filter against the type lists VLC,
Transmission and TextEdit really pass, how a saved name is finished, the
stand-in answer file, the log line, and the path check, in a made-up system
root and home folder under a temporary folder. `picker-process`
(`tests/picker-process.cpp`) starts `cocaine --pick` as a guest's process
would, with a socket pair as descriptor 3, and checks the replies to each
`COCAINE_PICK_*` variable, that hanging up during a delay ends the helper
within a second, and that an impossible answer is an error. The viewer test
checks what the viewer holds back from the guest while a panel is up.

The guest side of the panels is tested with real guests, on both CPUs (the
Intel ones only with the keys, like Calculator), the stand-in answering
every time. `tests/guest/panels.py` is one PyObjC program that runs 26
panels, rewriting the stand-in's answer file before each: fifty open
and fifty save panels made and let go with no window, every setting read
back, each way of running a panel with a pick and a cancel, a folder,
several files, types, a save with its extension added, a pick that takes
three seconds while a signal arrives, two threads asking at once, sheets
and a modeless panel answered from the run loop, a sheet on a modal dialog
that stops the modal session from its did-end method, and the paths a guest
can't reach. After each panel it reads `COCAINE_PICK_LOG`: there must be one
more request, saying what the panel was set to, so a panel that never
reached the picker fails. `tests/run.sh` then checks from outside that the
count matches, the saved file is where the stand-in said, and nothing was
written to a refused place. TextEdit is run with a script: Open cancelled,
the Apple menu opened (a panel once left the window server unable to open
it), a file opened, a letter typed and saved over it, and Save As to
another name, the test handing the stand-in each answer as the requests
come in. A guest that ends during a 60-second pick, by a thread of its own
calling exit or ended from outside, must take the helper with it within
seconds (`panel-wait.py`), and a Carbon `NavGetFile` from Python must come
back cancelled (`nav.py`).

The volume test always checks the guest root. To exercise a mounted disk
image too, set `COCAINE_TEST_VOLUME` to its `/Volumes/...` mount point before
running the suite. Optionally set `COCAINE_TEST_VOLUME_MARKER` to a file
relative to that mount; the test checks it through both the mount and `/.vol`.

The built guest programs live in `tests/bin/`, so running the tests needs
nothing extra. Rebuilding them after an edit needs Homebrew LLVM for the
PowerPC half: `sh tests/build-guest.sh`.

## Source layout

```
src/main.cpp        command line tool
src/macho/          Mach-O parser
src/mem/            the 4 GB guest address space
src/cpu/ppc/        PowerPC: the interpreter, AltiVec, and the translator to ARM64
                    (ppc_jit.cpp, with its instruction encoder in a64.h)
src/cpu/x86/        32-bit Intel: the interpreter, x87 (with its 80-bit maths), MMX
                    and SSE, and the translator to ARM64 (x86_jit.cpp)
src/kernel/         the fake kernel: process loading, BSD system calls, sysctl,
                    Mach ports and messages, the comm page, path translation,
                    getattrlist, sockets, threads, processes, signals, IOKit
                    and its input system, decrypting protected programs, and
                    taking over guest library functions (hooks.cpp), and
                    AppKit's open and save panels (panels.cpp)
                    Classic PPC lives in the optional Classix path; standalone
                    68k execution is in classic68k.cpp, with trap routing in
                    classic68k_traps.cpp and shared bridges in separate files
src/session/        the session server, cocaine's stand-in for launchd
src/viewer/         the window that shows the guest system's display, and the
                    helper that shows this Mac's file picker (picker.mm)
src/gl/, src/al/    OpenGL and OpenAL for guests, done by the Mac's own
src/audio/          Core Audio's hardware layer and output units for guests, played
                    through the Mac's own output
tools/              import-sysroot.sh; find-mig-stub.py, for working out the
                    private message protocols of system daemons; and
                    ppc-dis.py, a small PowerPC disassembler for reading
                    Apple's PowerPC code
tests/guest/        test programs and their tiny runtime
tests/tools/        elf2macho.py, a small linker for PowerPC test programs, and
                    a64-check.cpp, which checks the translators' ARM64 encodings
docs/               screenshots of firsts
tests/bin/          the built guest test programs
tests/bench/        a maths benchmark for the Intel translator, and how to build and time it
tests/bin-dynamic/  ones linked against the real libSystem (need a system root to run)
sysroots/           imported Mac OS X system roots (not in git)
```
