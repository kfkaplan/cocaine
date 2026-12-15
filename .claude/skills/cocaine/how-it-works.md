# How cocaine works

Moved from the README on 2026-11-18. The design of each piece, with the reasons; keep it current when a piece changes.

## Classic execution paths

These are separate experimental paths, not a booted Mac OS 9 environment:

### Classix PPC architecture

Classix loads PPC PEF/CFM applications in its own `VirtualMachine`. Its 32-bit
guest addresses are mapped through cocaine's reserved `GuestMemory`, and
cocaine supplies a partial InterfaceLib plus selected Leopard-backed helpers.
This is independent of the standalone 68k loader. See the
[Classix implementation notes](#architecture) and
[Classix limitations](known-gaps.md#classix-ppc).

### Standalone 68k architecture

Musashi executes classic `CODE` resources in a private 16 MiB, 24-bit address
space with its own A5 world, heaps, resources, traps and low-memory globals.
Optional Leopard bridges provide selected QuickDraw and File Manager services,
while desktop and integrated frontends present the guest. Several real 68k
applications can start and exercise supported menus, windows, dialogs, sound
or games, but no application is evidence of complete compatibility. See the
[standalone 68k implementation notes](#architecture) and
[standalone 68k limitations](known-gaps.md#standalone-68k).

### Mixed Mode architecture

Classix can enter Musashi for selected 68k callbacks within the PPC
application's guest memory. This bridge borrows mapped Classix memory and
callback state; it does not enter the standalone runtime's address space or
provide a complete 68k Toolbox. See
[Mixed Mode limitations](known-gaps.md#mixed-mode).

### Blue Box architecture

The PowerPC kernel's separate Blue Box assists route descriptor exceptions and
interrupt notifications toward guest-supplied vectors. They do not provide a
Classic pseudo-kernel, a System Folder or a runtime. See
[Blue Box limitations](known-gaps.md#blue-box).

The [known gaps](known-gaps.md) describe limitations, and the
[debugging guide](debugging.md) lists build and diagnostic controls.

### Memory and callback boundaries

- **Classix PPC** runs in its own `VirtualMachine` and guest address space.
  Its 32-bit addresses are backed by cocaine's `GuestMemory`; they are not
  addresses into the standalone 68k runtime.
- **Standalone 68k** runs Musashi over its own private 16 MiB memory image.
  Mixed Mode callbacks instead receive a `Classic68kMemory` bridge over the
  caller's selected mapped guest memory; callback validation, reads, writes and
  pointer/resource operations do not become part of the standalone image.
- **Mixed Mode** enters 68k through explicit callback bridges. The Musashi
  adapter has process-global active-runtime state, so callback entry rejects
  nested 68k execution; sound servicing likewise avoids re-entering an active
  68k run. The standalone runtime saves and temporarily suspends its active
  state only at controlled callback boundaries that run on the same emulation
  thread. Preserve this boundary when extracting managers.

## Architecture

- **Guest memory.** A native Apple Silicon process can't use addresses below
  4 GB, which is exactly where a 32-bit program lives. So cocaine reserves a
  4 GB window and guest address A is host address `base + A`.
- **CPU cores.** One interpreter per architecture (`src/cpu/ppc`,
  `src/cpu/x86`). They run guest code until it traps into the kernel. They are
  the simple, exact reference.
- **Blue Box architecture details.** The PowerPC kernel's experimental Classic interface
  (`src/kernel/bluebox.cpp`) registers per-thread guest descriptors, redirects
  their trap-table exceptions and system calls to guest pseudo-kernel vectors,
  and queues interrupt notifications. It does not provide the pseudo-kernel or
  Mac OS 9 itself. Descriptor pages are validated rather than wired, and the
  saved MSR is a limited model, so this is not yet a full Classic runtime.
- **Classix PPC architecture details.** `COCAINE_CLASSIX_EXPERIMENT` fetches pinned
  GPLv3-or-later Classix sources into an opt-in build. `COCAINE_CLASSIX_MATH=1`
  hooks PPC `libSystem` `ceil`; the same build adapts Classix's 32-bit guest
  addresses to cocaine's reserved 4 GB `GuestMemory`.
  PPC Memory Manager blocks and resource handles share four-byte-aligned heap
  regions. Freed blocks are reused and adjacent free blocks coalesce; new
  allocations are cleared. PPC loads can read the actual neighbouring or free
  bytes in a mapped region, while allocation metadata and bounded native
  operations retain the requested sizes. Each block has four trailing bytes
  to keep empty handle targets distinct from subsequent allocations. Other
  Classix allocations still own separate host pages. This is not a complete Classic heap layout: handle
  master pointers initially sit next to their data, and there is no heap
  compaction or purging.
  PPC `DisposePtr` frees only an allocation's base pointer. An unallocated
  or interior pointer sets `MemError` to `memWZErr` (-111), leaving memory
  untouched rather than throwing a host exception or freeing a guessed base.
  A null pointer remains a successful no-op. `memWZErr` is a documented
  [`DisposePtr` result](https://dev.os9.ca/techpubs/mac/Memory/Memory-79.html);
  this rejection policy does not imply that invalid interior pointers are
  supported by Classic.
  PPC `MaxMem` writes zero growth and reports a conservative snapshot of the
  largest currently free guest-address run or heap free block, accounting for
  host-page rounding, allocation search slack and the handle's four-byte
  master pointer. The page-table snapshot includes non-Classix mappings and reservations; it is not
  a heap-zone or host-memory guarantee. No blocks are purged or compacted.
  The first query logs this limitation. The CFM resolver supplies Classix's
  partial MathLib. Standard scalar functions include `sin`, classification,
  NaN, nextafter, integer rounding, relation, financial operations, decimal
  conversion and double/80-bit transfers. The
  native macOS math and CarbonCore routines provide their numerical results;
  pointer-based calls validate and marshal guest memory in big-endian order.
  `rint`, `nearbyint` and `rinttol` read the PPC rounding mode, but floating-point environment and
  exception emulation are incomplete. MathLib rejects its uninitialized
  `_FE_DFL_ENV`, and its other unimplemented functions report errors when
  called. Missing weak CFM libraries and
  weak symbols resolve to zero; missing strong imports still fail. PPC FixMath
  uses native integer arithmetic with Leopard-compatible rounding and saturation
  for fixed-point operations. Its transcendental and floating-point conversion
  routines and `Wide*` operations call Leopard CarbonCore through the same
  persistent, serialized helper used by ColorPicker; guest wide values and
  optional remainder pointers are marshalled explicitly. Classic date and
  time calls use local wall-clock seconds since 1904; setters adjust only a
  per-Classix-instance virtual offset. Date conversion edge cases and long
  dates use the Leopard helper. Localized date parsing and formatting remain
  unimplemented. Classix's DITL enumerator advances over even-padded items
  and interprets the item-disable bit; the host control bridge applies the
  enabled state and excludes disabled buttons from press feedback.
  `GetMemFragment` copies guest PEF bytes into a private mapping, validates
  the supported loader and relocation forms before using Classix's linker,
  and returns a guest connection and main transition vector. It runs fragment
  initializers and final-close terminators through the PPC interpreter; imports
  can resolve against libraries already loaded by the fragment manager.
  Classix's PPC `fneg` flips the raw binary64 sign bit, preserving NaN
  payloads and FPSCR; the record form copies FPSCR's top nibble to CR1.
  Double-precision fused multiply-add/subtract instructions use fused host
  arithmetic; their record forms copy FPSCR's current top nibble to CR1,
  though PPC floating-point exception state is not yet emulated.
  Every load and store the Classix interpreter makes is checked by the
  allocator, under its lock and `GuestMemory`'s, with map lookups (stores
  also copied a `shared_ptr` twice); that was half the interpreter's time.
  Each thread now remembers four ranges, a page or less, that passed
  (`GetInstructionReadPointer`, and `GetInstructionWritePointer`, patched in
  for stores with `Bless`'s check as its default), good while neither the
  allocator's generation (moved by frees) nor `GuestMemory::generation()`
  (moved by every map, unmap and protection change) has. A load-add-store
  loop went from 73 to 139 million instructions a second (2026-12-14).
  Since 2026-12-15 that cache belongs to each interpreter
  (`Common::InstructionAccessCache`, patched into Classix's `Allocator.h` and
  `Interpreter.h`, filled by `ClassixGuestAllocator`) rather than to the
  thread, whose lookups (`_tlv_get_addr`) had become 14% of the time. At the
  start of each run of instructions up to a branch the interpreter reads the
  two generations once (`RefreshInstructionAccessCache`); within the run,
  loads and stores accept a remembered range inline, without a call, since
  nothing on that thread frees or remaps memory there. Another thread's
  change is seen at the next branch. The cache is turned off before native
  calls and when the run ends (an exception included), and refreshed after
  guest callback polls, so `ExecuteOne` and `ExecuteUntil` take the full
  check. The loop dispatches through a `switch` generated from
  `InstructionDispatcher.h`'s tables, and the five patched instruction files
  compile as one unit (`classix-compat/InterpreterInstructions.cpp`) so the
  instructions inline into it; the poll counter is looked up once per
  `Execute`, and the fault history is kept only with `COCAINE_FAULT_CODE`.
  The same loop now runs about 245 million instructions a second.
  `cmake/ClassixIntegerInstructions.cmake` corrects Classix's integer
  instructions: `cmpi` is a signed compare, `cmp`/`cmpl`/`cmpi` copy XER[SO]
  into the CR field, `sraw` sets CA only when a negative value loses 1-bits,
  `addme`/`subfme` carry whenever CA was set, and rotates by 0 are defined.
  `stfdx` stores frS (Classix stored the FPR numbered like the base GPR,
  which could leave object positions stale) and `bclrl` branches to the old LR before linking
  (tests/classix-interpreter.cpp). `lswx` of a whole number of words no
  longer clears the register after the last, `stswx` wraps from r31 to r0,
  and `stwcx.` reports its success in CR0[EQ]. PPC `OffsetRgn` pins coordinates leaving
  the 16-bit plane and drops what becomes empty (`offset_pinned`) rather than
  failing, as QuickDraw does not report an error there.
  `GetNewDialog` creates a color window and a private DITL copy with button,
  checkbox, radio button, static-text and edit-text views, plus resource-backed
  PICT and monochrome ICON items and PPC user-drawn items; `DisposeDialog` releases owned allocations
  without disposing image resources. Missing images are logged and left empty.
  PPC `NewDialog` and `NewColorDialog` read their ninth parameter from stack
  offset 56, after the eight register home slots. A nil item-list handle creates
  a real empty dialog and remains nil in its record; counting, drawing and
  disposal accept it, matching the historical Dialog Manager.
  `DrawDialog` and `UpdateDialog` redraw the images and refresh the native
  views, invokes installed user-item callbacks in the dialog port, and item lookup
  and counting use the private DITL. `SetDialogItem` installs user-item callbacks
  and bounds; other item replacements are not supported. `SetDialogItemText`
  replaces the guest text data while preserving the handle and updates the
  corresponding native static or edit field. Like Leopard, it ignores a null
  handle without reading the string; `GetDialogItemText` reads the text data.
  PICT items use the existing partial PICT decoder; color icons are not
  supported. `SetDialogDefaultItem` records a push-button item and sets the
  corresponding native default button. `ModalDialog` waits through the shared
  event path, invokes PPC filters, handles default/cancel keys, tracks standard
  controls and redraws dialog updates. Other windows' update events are deferred
  and restored when the modal call returns. Edit-field keyboard input goes
  through the native field editor for enabled edit items, including insertion,
  deletion, navigation, selection and Tab/Shift-Tab focus traversal.
  `SelectDialogItemText` focuses edit items and clamps the selection to their
  text; static items are left unchanged. Edits synchronize to guest text handles
  on keyboard handling, modal completion and `GetDialogItemText`; setting text
  also updates an active native editor. Input must fit a 255-byte MacRoman
  string; unrepresentable or longer edits are rejected without changing text.
  The update region is not yet used to clip the refresh. Caller-supplied dialog
  storage and other item types remain unsupported.
  PPC `Alert` reads the ALRT bounds, DITL ID and four stage nibbles, plays the
  requested number of system beeps, and uses the same modal dialog path and
  PPC filter as `ModalDialog`; it returns the selected item or -1 for a
  non-displaying stage or missing resource. Repeated alerts advance the stage
  up to three; a different ID or `ResetAlertStage` starts again. Static DITL
  text expands `ParamText` substitutions when a dialog is created, without
  recursively expanding parameter values. Auto-positioning, alert color
  tables, custom `ErrorSound`, and updating already-open dialogs when
  parameters change are not implemented.
  Palette changes publish recolored screen ports without synthesizing Window
  Manager update events: only actual windows receive those events. This keeps
  modal event polling from encountering graphics-port addresses as windows.
  PPC Color
  QuickDraw color tables store the last index in `ctSize`, rather than the
  number of entries. `ProtectEntry` changes the current device table's
  protection flag, preserving the other bits, and reports range and
  protection errors through `QDError`. `ReserveEntry` updates the reservation
  flag, client ID and table seed, and reports errors through `QDError`;
  `GetCTSeed` supplies new seeds within the Classix instance. `SetClientID`
  changes the current graphics device's client ID, while `SetDeviceAttribute`
  changes the specified device's attribute flags. PPC `MakeITable` runs
  Leopard QuickDraw in a bounded helper process and copies its inverse table
  into the Classix guest handle; transient Leopard scratch bytes are cleared.
  Answers are cached by the exact request (table bytes and resolution, up to
  64 entries), since programs copy one table into many offscreen worlds and
  each helper run starts a Leopard process (about 200 ms); a cache hit has no
  wait and so no sound safe point.
  `SetEntries` updates the current device palette, invalidates its inverse
  table, and updates tracked screen surfaces. `Index2Color` and `Color2Index`
  use the current port's depth and palette; indexed color tables can be copied
  from application resources or Leopard's built-in tables with `GetCTable`
  and released with `DisposeCTable`. `GetCTable` accepts empty tables whose
  `ctSize` is -1 and provides writable room for up to 256 entries. This remains
  a partial Color Manager. PPC ColorPicker's RGB, CMY, HSL and HSV conversions
  and fixed-point helpers use Leopard's CommonPanels implementations in a
  persistent, serialized helper process, preserving its rounding behavior.
  The helper is stopped on reconfiguration or unload; failed requests are
  reported and a later call may start a fresh helper. `GetColor` presents a
  modal native color panel in the Classix UI process, decodes the Classic
  MacRoman prompt, and returns the selected RGB color over IPC. Cancel and
  closing the panel leave the guest's output color unchanged. Placement is
  constrained to the Classic desktop; the native panel does not reproduce the
  appearance of the original Classic dialog.
  `SetSoundVol` updates the shared
  68k low-memory volume and scales Classic audio output linearly; `GetSoundVol`
  reads its low three bits into a guest short. Its `--info` path can
  relocate a Classic PEF, and `COCAINE_CLASSIX_PEF=1` opts into execution
  through Classix's InterfaceLib.   The PPC InterfaceLib
  `ClipRect` replaces the guest clip region with the requested rectangle;
  `SetClip` replaces it with the supplied region. Both apply the result,
  intersected with the visible region, to the native context. Empty guest,
  visible or update regions suppress all drawing; `CopyBits` to a non-current
  port bypasses its port clip without changing that clip.
  InterfaceLib's `p2cstr` and `c2pstr` convert strings in
  place and return the original guest pointer. They respect allocation bounds
  for tracked guest memory and mapped-range bounds elsewhere; `c2pstr`
  truncates input at the Pascal maximum of 255 bytes. `EqualString` marshals
  length-prefixed strings and their case/diacritic sensitivity flags to
  Leopard CarbonCore through the persistent shared helper, preserving Classic
  MacRoman comparison rather than substituting Unicode collation. Inputs may
  be read-only; lengths are checked against guest allocation or mapping bounds.
  PPC `Munger` snapshots its handle and input buffers, then uses Leopard
  CarbonCore through the same helper. Resizing keeps the master pointer stable,
  updates resource bounds, and tracks separately allocated data for disposal.
  Locked handles can grow only within their existing allocation.
  The Resource Manager
  tracks current resource-file references and
  serializes `UpdateResFile` to isolated
  per-app overlays or guest resource-fork xattrs, leaving original application
  bundles untouched. Persistence across relaunch remains unverified.
  `CallUniversalProc` has a limited 68k callback path using 68020 mode so
  32-bit guest code and stack addresses are not truncated to 24 bits. It
  reads the standard 20-byte `0xAAFE` routine records and dispatches 68k
  entries while preserving the callback stack. All 68k callbacks use the
  same bounded 20-million-instruction budget. Callback `NewPtr`, `NewHandle`
  and `NewHandleClear` allocations use the caller's memory manager and remain
  owned by the guest across callbacks, with pointer logical sizes preserved
  for `GetPtrSize`. Handle allocation supports application/system variants,
  zero-byte handles and real allocation errors; disposal frees owned handles.
  Callback-created handles retain direct guest-address precedence over 24-bit
  aliases. Remaining allocations are released when the guest unloads.
  The callback stack is a bounded 1 MiB allocation, not a 256-byte frame.
  Live PPC allocations and the actual callback stack are resolved before
  24-bit alias fallbacks, preventing an alias from shadowing driver code.
  Handle-state traps forward to the PPC Memory Manager. `ReleaseResource`
  clears released resource data while retaining catalog bytes for a genuine
  reload. WDEF callbacks can use the shared main graphics-device handle and
  manager color port, pen/background
  patterns and foreground/background colors; the rest of the Toolbox remains
  limited rather than silently succeeding.
  The callback bridge also resolves read/write guest pages beyond logical
  allocation boundaries, without fabricating their contents; unmapped pages
  remain inaccessible.
  PPC load instructions can read the mapped Classic low-memory page at address
  zero; API null pointers and PPC stores through zero remain invalid.
  Its QuickDraw geometry traps
  support `SetRect` and `OffsetRect`, including calls through trap stubs.
  Mixed Mode 68k Sound Manager callbacks use the same channels and mixer as
  Classix's PPC Sound Manager, including double-buffer playback.
  Classix `FindWindow` runs application 68k WDEF `wCalcRgns` and `wHit` messages
  against a complete temporary Classic window record for the host-selected
  candidate. Its title handle and window data refer to the persistent backing
  record, not workspace region bytes; title contents and metadata changed by
  callbacks survive. Window titles are real Memory Manager handles with their
  logical Pascal-string size; `SetWTitle` resizes the data while retaining the
  master pointer, then redraws the definition. Owned title handles are disposed
  with their windows.
  WDEF `RectInRgn` queries decode the actual shared region handle and use
  `classic_region` intersection semantics, including holes and empty rectangles;
  direct traps and callable trap stubs preserve Pascal Boolean result slots.
  WDEF `PenSize` updates the selected port's real `pnSize`, including both
  Window Manager ports through PPC QuickDraw. Window-workspace changes persist
  to the backing port; frame drawing reads that shared size. Zero sizes are
  accepted and negative sizes are rejected.
  PPC windows own persistent, linked auxiliary-window handles shared with
  68k WDEF callbacks. `InitWindows` installs the default record; a nil window
  returns it with true. `SetWinColor` uses the caller's table handle and
  applies its content color; non-resource window tables are disposed when
  resetting to the default or disposing the record. A matching `wctb` resource
  is applied to resource-created windows. Leopard contains no Classic system
  `wctb` 0, so the initial 13-entry table uses the System 7 resource defaults,
  not the user's Classic preferences. The values and handle behavior are
  documented in the historical System 7 sources `Resources/Sys.r` and
  `Toolbox/WindowMgr/WindowMgr.a`.
  Window-specific records are unlinked and disposed on CloseWindow or
  DisposeWindow; the default survives until the library unloads.
  The Pascal stack and QuickDraw region operations are separate from the
  ordinary C-stack callback path. For supported 68k WDEFs, `wDraw` renders
  into a separate frame IOSurface using a limited QuickDraw canvas with a
  single monochrome `DeviceLoop` device. The AppKit head keeps the content
  surface separate, clipped to its content bounds so it cannot cover the frame,
  and uses the original window proc ID to select standard
  striped, untitled, or fallback native chrome. New window ports, their
  PixMaps, and their visible and clip regions start in local coordinates;
  screen bounds are used for placement, not for drawing into the surface.
  The PPC screen port and main graphics device share the AppKit head's
  physical desktop dimensions in logical points, including the area behind the
  Dock and the screen edges. The host screen frame is stable while the Dock hides or appears, so
  guest surfaces and window coordinates do not shift with `visibleFrame`.
  The head hides the Dock while a visible Classic window overlaps its
  reserved screen edge. PPC `LMSetMBarHeight` also hides the host menu bar
  when the guest sets its height to zero, and restores it when the height
  becomes nonzero; AppKit requires the Dock to be hidden with the menu bar.
  Otherwise the Dock is restored when no window covers its reserved edge.
  Screen compositing, window placement and mouse coordinates use the physical
  screen bounds; the physical topmost pixel maps to guest row zero.
  A native menu selection made without a pending PPC `MenuSelect` queues a
  guest menu-bar mouse-down and returns the saved selection when the guest
  calls `MenuSelect`.
  Dragging uses the guest's original click point and each native event's
  screen position rather than resampling the host cursor. Oversized windows
  remain anchored at the drag area's upper-left corner instead of being
  shifted left and down by inverted containment limits.
  Unsupported WDEF operations
  are logged; draw and hit testing fall back independently. For PPC entries, the 68k path
  currently bridges only the C-stack `procInfo` `0xC1` signature (one
  32-bit argument), resolving low-address aliases before using Classix's
  `CallUniversalProc` path; other PPC callback signatures and relative
  descriptors remain unsupported. The PPC path resolves transition vectors,
  including vectors embedded in instantiable sections, before invoking guest
  callbacks. It maintains persistent
  low-memory globals and VBL queue registration. It initializes an empty
  queue with the system VBL entry before linking a driver's task; malformed
  queue pointers are rejected.
  The bridge gives the low-memory VIA pointer a memory-backed register area
  and `SoundBase` space for two 370-sample blocks when its pointer is zero
  or unmapped. Valid mapped pointers are preserved regardless of their value.
  MDRV writes unsigned 8-bit PCM to even byte offsets. The
  bridge starts with the first sample written in a VBL tick and wraps at
  the block boundary. It streams the resulting frame, including silent
  frames, to Core Audio at the VBL rate. The output resampler preserves its
  phase and interpolates across frame boundaries instead of clamping each
  frame's last sample. An eight-tick (~133 ms) music-only
  preroll absorbs short event-loop stalls without delaying sound effects;
  if a longer stall empties the queue, music refills it before resuming.
  VIA timer and interrupt behavior are not emulated yet.
  Each serviced VBL tick advances the guest low-memory `Ticks` counter;
  `WaitNextEvent`, `GetNextEvent`, and `SystemTask` service due VBL tasks
  cooperatively, with event waits capped to one tick while tasks are active.
  Window selection, redraw boundaries and `CopyBits` also service due Mixed
  Mode tasks on the guest thread, without reentering an active callback.
  InterfaceLib native-call trampolines service due tasks before entering
  Toolbox functions, allowing drawing loops to advance audio without asking
  for events. Other native libraries leave this optional hook unset. The
  callback guard prevents recursive servicing, and PPC register state is
  preserved. This does not interrupt arbitrary PPC instructions or service
  audio inside a single blocking native call.
  Uncompressed `SndPlayDoubleBuffer` copies ready guest PCM into two host
  slots. Core Audio consumes them without accessing guest memory and queues
  exhausted slots for the owning guest thread. Resampling interpolates across
  ready buffer boundaries rather than holding the last sample. The PPC interpreter polls
  every 1,024 instructions, including branch-only loops, and after native calls
  return; event, Delay, channel-status and direct MakeITable helper waits
  also service callbacks at explicit safe points. MakeITable snapshots and
  revalidates its inputs around the wait; internal inverse-table operations do
  not yield. Native call depth suppresses polling in nested guest interpreters and suppresses
  explicit servicing when another native call remains active. Dispatch uses
  a separate guest stack and copied PPC state; 68k doublebacks use Pascal
  `procInfo` `0x3c0`. Disposal and quiet cancel queued slots under the same
  serialized service lock. The Classic output unit is stopped and disposed
  before its callback state is destroyed at shutdown. Long native calls
  without a safe point can still starve audio, so the double-buffer Gestalt
  capability is not advertised.
  When resolving a stripped 24-bit pointer, the bridge skips empty high-byte
  ranges using the allocator's next-allocation boundary; it still rejects
  ambiguous aliases before falling back to mapped guest pages.
  After each callback, the dispatcher checks the live VBL queue before reading
  the task again or running another due task: a driver can unlink and dispose
  either record during that callback.
  Mixed Mode passes callback arguments and results through unchanged; MDRV
  selector meanings vary by driver version.
  Classix `VInstall`/`VRemove` schedule and remove zero-phase PPC callbacks;
  palette animation has not yet been visually confirmed.
  MIDI resource lookups do not start or stop playback. Original drivers use
  the   shared 68k callback and SoundBase audio paths. Resource lookup only locates
  driver data; playback requires execution through the implemented driver path.
  `ReadPartialResource` reads unloaded catalog resources without loading their
  handles, validates guest handles and output buffers, copies available bytes
  for overlong requests, and reports `paramErr` through
  `ResError` rather than aborting. This is not a Mac OS 9 runtime; the normal
  build and runtime are unchanged. `GetNewMBar` builds a guest `MenuBarHeader`
  and `MenuBarMenu` array referencing the corresponding `MENU` handles;
  `SetMenuBar` parses that layout with checked guest-memory reads, and
  `SetMenuBar` owns a copy of the supplied list, and `GetMenuBar` returns an
  independent, caller-owned copy. Disposing either supplied or returned
  handles must not invalidate the active menu list. PPC `CheckItem` updates
  the guest item mark; mark changes update the corresponding native menu item
  without rebuilding the menu bar, and survive later redraws. Both
  `NewCWindow` and `GetNewCWindow` allocate a 156-byte Classic
  WindowRecord followed by its state-data handle and two state rectangles.
  PPC `NewCWindow` accepts a nil title as an empty title and validates
  non-nil Pascal strings. They pass the
  window definition ID to the host: standard untitled dialog variants use a
  key-capable borderless window, while document and movable dialog variants
  retain the native title bar. File Manager
  filename reads use checked guest-memory copies, including mapped stack
  memory. `SendBehind` sends the guest window key and behind-window key over
  UI IPC; the host orders it behind the requested window by window number,
  or behind all windows at its level for a nil key. Window creation follows
  the same ordering without activating windows placed behind others. Native
  mouse-down ordering is suppressed for Classic window content and frames.
  If AppKit nevertheless activates a clicked background window, the host
  restores its prior place and key window; explicit guest ordering cancels
  this guard. Window ports have guest
  visible- and clip-region handles. New windows start with an unrestricted
  clip region; their visible region constrains drawing to the window. Window
  creation, movement, resizing, visibility changes, closing, selection and
  ordering recompute visible regions against overlapping windows and refresh
  each native drawing context's complex clip. Movement, resizing, hiding and
  closing invalidate
  newly exposed content; resizing with the update flag also invalidates the
  resized window's replacement surface, so applications
  that do not call `CalcVisBehind` still receive correct clipping. `CalcVis`
  refreshes the visible region's rectangular bounds from the port.
  `InvalRect` clips and accumulates each window's invalid rectangle and queues
  a coalesced update event; invalidations made during an update remain pending
  for the next update. `BeginUpdate` clips drawing to the union of invalidated
  rectangles until `EndUpdate`, even when the guest changes its clip rectangle;
  the guest clip remains in effect afterward. `BeginUpdate` empties the guest
  update-region handle; new invalidations during drawing remain pending after
  `EndUpdate`. The handle exposes only the pending union's bounding rectangle.
  PPC `FSMakeFSSpec` resolves relative Classic paths from the application's
  parent directory, or from the isolated guest root returned by `FindFolder`.
  It assigns directory IDs, converts MacRoman names, returns a usable
  specification with `fnfErr` for an absent leaf, and supports absolute
  `Macintosh HD:` paths. Parent traversal can leave the application folder
  and continue to the host filesystem root; Classic documents remain a
  separate root. Symlink targets are checked against the host's private
  home paths and system-root write protection.
  PPC Standard File open and save use the same macOS panels as the 68k
  runtime. The Classix head sends the selected host path to the runtime,
  which maps its parent to a Classic directory ID and checks it through the
  descriptor-confined File Manager before returning a reply. Finder file
  types, invisible flags, aliases, MacRoman names and PPC `FileFilterUPP`
  callbacks are checked after selection; the selected file's identity is
  revalidated. Dialog hooks require a guest dialog record and currently cause
  explicit cancellation rather than being ignored. The picker starts at the
  File Manager default, remembers the last selected folder, and falls back to
  isolated Classic documents when inaccessible.
  Legacy replies carry session-local working-directory references; `SetVol`,
  `GetVol`, `PBGetWDInfoSync`, `FSOpen`, `HOpen` and `FSMakeFSSpec` understand
  them. `StandardGetFile` returns the volume/directory/name FSSpec directly.
  Every host directory open checks its descriptor's physical
  path against home privacy, including paths through symlink ancestors.
  `FSpCreateResFile` creates an empty resource map and Finder type, creator
  and script metadata there, without replacing an existing resource fork or
  data fork; failures are reported through `ResError`.
  `FSpOpenResFile` and application-relative `OpenResFile` validate the fork
  map and load it as the current resource catalog; read-only opens reject
  resource additions and updates. PPC `PBGetFCBInfoSync` reports the
  application and opened resource forks by reference or index, retaining
  descriptors for file identity and reporting current fork lengths. PPC
  `GetEOF` reads data-fork lengths from those open descriptors and
  resource-fork lengths from their resource xattrs, without moving the mark.
  Lengths outside the signed 32-bit Classic range return an I/O error.
  PPC data-fork opens support read, write, read/write and shared-write modes;
  `FSRead`, `FSWrite` and `SetEOF` use the open fork's mark. Writable host
  folders include the application folder and browsed host directories; Apple's
  system root and private home paths remain protected. Symlinks to accessible
  regular files are followed; non-regular and multiply-linked files are rejected.
  Classix data-fork transfers, resizing and length queries go through a
  persistent Leopard filesystem helper. The runtime passes its already
  checked descriptor over a Unix socket for fork transfers. Readable forks use Leopard File Manager calls;
  write-only transfers and data lengths use guest POSIX calls on the retained
  descriptor because `/dev/fd`-opened Carbon forks do not handle these reliably.
  Sound-file reads and FCB fork lengths also use the helper. Opened resource
  catalogs consume the descriptor's validated resource-fork bytes, and catalog
  Finder metadata and directory enumeration use descriptor-based helper calls.
  Enumeration restores the directory descriptor's position after reading.
  `PBGetCatInfo` takes dates and fork sizes from Leopard's
  `FSGetCatalogInfo`: the helper gets the descriptor's path with `F_GETPATH`,
  checks that it names the same device and inode, and checks Leopard's node
  ID against it again afterwards, because `/dev/fd` references report no
  creation date and empty resource forks. When the path isn't visible to the
  guest (home privacy) or names another node, the helper answers 1 and the
  catalog falls back to the descriptor's own host metadata. The application's
  resource fork is read through the helper at `__LibraryInit` and handed to
  the catalog as bytes; the old named-fork mapping remains the fallback, and
  an existing resource overlay still wins. Resource updates go through the
  helper's chunked `U`/`A`/`Z` operations. `ChangedResource` marks the owning
  catalog dirty, and `WriteResource` writes that handle's owning catalog even
  when another resource file is current. The catalog retains saved resource
  bytes so a single-resource write does not flush other pending changes.
  `FSpSetFInfo` sends its checked descriptor and 16 Finder bytes to the helper,
  which preserves the extended Finder metadata. Writes reject multiply-linked
  files and protected system-root locations, including through symlinks.
  `GetFPos` and `SetFPos` use the same per-open mark, including an independent
  mark for resource forks; seeking past EOF moves the mark there and returns
  `eofErr`.
  `FSpDelete` removes closed files, links and empty directories in writable
  folders, invalidating deleted directory IDs. Removing a symlink removes the
  link rather than its target; open forks and the default directory are checked.
  `ResolveAliasFile` recognizes ordinary files and directories and resolves
  Finder alias files with Leopard's `FSResolveAliasFile`. It follows chains one
  link at a time, checking and reopening every target before the next link. Cycles
  and chains over 256 links fail.
  Classix `NewAlias`, `NewAliasMinimal` and `ResolveAlias` use `FSNewAlias`,
  `FSNewAliasMinimal` and `FSResolveAlias` in the filesystem helper. An alias
  must refer to the real node, not `/dev/fd/N`, so the helper obtains the
  checked descriptor's path and verifies its device and inode and Leopard's
  node ID. Paths hidden by guest home privacy cannot be used. Resolved paths
  are converted back to Classix FSSpecs only after checking the exposed root,
  opening components and matching device and inode.
  Updated alias bytes stay in the guest handle; when a Classix-owned handle
  must grow, its master pointer stays fixed while its data allocation moves.
  A checked directory
  can move into private home before `openat`; rechecking its descriptor cannot
  prevent that access.
  `PBGetCatInfoSync` looks up and enumerates mapped directories and reports
  Finder metadata, fork sizes and Classic-local timestamps. `FSpGetFInfo`
  reads the Finder information of a mapped file or directory.
  Resource counting and indexed lookup follow the open catalog chain;
  `CloseResFile` removes a catalog from subsequent searches.
  Resource reference-list offsets are honored when loading catalogs.
  The selected system root is passed to the Classix host bridge for GUI and
  command-line launches. PPC `InitWindows` initializes the menu-bar height to
  20 in low memory at `0x0baa`; `LMGetMBarHeight`, `LMSetMBarHeight` and
  `GetMBarHeight` access the same value. On app deactivation the Classix head
  cancels native menu tracking and completes any pending `MenuSelect` with no
  selection, so the guest does not wait for a hidden menu. PPC `ForeColor` and `BackColor` map
  legacy color numbers to QuickDraw RGB values. Foreground changes update the
  current port's fill and stroke colors; background changes affect erasing and
  text without changing the foreground. `RGBBackColor` and `GetBackColor`
  set and retrieve color-port backgrounds. On gray ports the existing packed
  8-bit RGB representation makes `GetForeColor` and `GetBackColor`
  approximate non-black and non-white values; `RGBBackColor` remains
  unsupported there.
  PPC `Gestalt('qd  ')` reports `0x0220` (Color QuickDraw 1.2), matching
  Classix's implemented color drawing and port support; this version report
  does not imply that every QuickDraw routine is implemented.
  Every InterfaceLib export that Classix leaves as a "not implemented" stub
  is rewritten by `cmake/ClassixToolbox.cmake` (run after all other Classix
  patches, since they match the original stub text) to call
  `classix_toolbox_handler(__func__)` (`src/kernel/classix_toolbox.cpp`).
  Implementations register by name with `CLASSIX_TOOLBOX(Name)` in the
  `classix_toolbox_*.cpp` files by area: `memory`, `quickdraw`, `text`,
  `lowmem`, `files` (File/Device Manager, aliases, Standard File, CFM disk
  fragments), `os` (time, atomics, Gestalt, processes, scrap, traps, events,
  sound utilities, power and display leftovers), `ui` (windows, controls,
  dialogs, balloons), `menus` (menus, lists, icons, palettes), `resources`
  (Resource Manager, TextEdit, PictUtils), `appleevents` (AE, components,
  Launch) and `glue` (the lowercase C-string wrappers). A name with no
  handler gets `classix_toolbox_unavailable`: it logs "Classix X is not
  available on this Mac" once and answers `unimpErr`, or 0 for the calls
  listed in `kValueReturning`. Handlers may call other InterfaceLib exports
  through `classix_tb::call`, but never one that calls back into the stub
  being implemented.
  PPC toolbox trap-address lookup shares a per-process patch table among
  `GetToolboxTrapAddress`, `GetToolTrapAddress` and the toolbox form of
  `NGetTrapAddress`. Its built-in callable PPC targets cover `SetRect` and
  `OffsetRect`; other unpatched traps share a target that explicitly fails if
  called. The corresponding setters update the table, but it does not patch
  68k trap dispatch. OS traps have their own per-`Globals` table
  (`classix_toolbox_os.cpp`): `SetOSTrapAddress` patches read back through
  `GetOSTrapAddress`, `GetTrapVector` and `NGetTrapAddress`, and an unpatched
  OS trap reads as 0, never as `_Unimplemented`, so `TrapAvailable`-style
  checks treat every OS trap as present. `GetOSTrapAddress` must not call
  `NGetTrapAddress`, which calls it back for OS traps.
  PPC ToolUtils `BitAnd` computes a 32-bit bitwise AND.
  PPC `NewHandleClear` allocates through the existing fixed-address handle
  allocator and clears the requested data bytes. Zero-length handles report
  size zero, and `DisposeHandle` releases these contiguous allocations.
  Every Classix guest allocation starts zeroed (`ClassixGuestAllocator`), as
  Classic heaps did. Classix's own 0xAF debug fill gave programs
  garbage indices that could be consumed as palette indexes. The fill had also
  hidden a missing flag: the main display's color table sets `ctFlags`
  0x8000 (a device table, indexed by position) and seed 8. Without the flag,
  copies of it made by `HandToHand` were indexed by their `value` fields,
  which `SetEntries` keeps as reservation bits, and every picture drawn
  through them collapsed to one color.
  Both runtimes honor the System 7 position word that follows a `WIND`,
  `DLOG` or `ALRT` title (`classic_auto_position` in src/macho/classic.cpp):
  0x280A centers on the main screen, 0x300A uses the alert position (a third
  of the free space above), 0x380A staggers, and bit 0x8000 makes the parent
  (front) window the reference. Results are clamped below the menu bar and
  title bar. Classix applies it in `GetNewDialog`, `Alert` and
  `GetNewWindow`, and through a CMake patch of `GetNewCWindow`; the 68k
  runtime applies it in `get_new_color_window`.
  macOS raises the clicked window while activating an app, before the app
  sees the click, which put a modal Classix alert behind the window clicked.
  `ClassixRestoreListedOrder` (cmake/ClassixWindowList.h) reorders the
  visible windows to the Classic window list, front to back, on
  `NSApplicationDidBecomeActiveNotification` and at each mouse-down, and
  keys the frontmost listed window.
  Classix's native host windows start with a host-sized guest desktop. When a
  visible non-dialog window's content covers it, `ClassixWindowPresentation`
  transforms all listed windows together into a centered, aspect-preserving
  screen fit, with black backing and bars. It follows guest menu visibility and
  restores the original placement on exit. Host/guest point conversion and
  screen-port compositing undo the transform; IOSurfaces and guest regions are
  unchanged. Window views keep guest-sized bounds, and saved guest geometry
  avoids accumulating AppKit frame rounding across transitions. A host display
  change updates the fit without changing guest coordinates. Menu changes during fullscreen are reconciled
  with the saved windowed Dock settings, and deactivation restores the host
  presentation even when the guest hid its menu before entering fullscreen.
  Fullscreen black backing and letterbox areas consume mouse clicks without
  becoming key or forwarding them to the guest, so clicks cannot activate
  windows behind the game; they disappear when presentation is suspended.
  If the app starts inactive, screen takeover waits until it becomes active.
  PPC menu-height writes made directly to low memory are synchronized to the
  host when the guest next polls events; accessor calls update it immediately.
  Invalid display geometry logs a diagnostic and disables this presentation.
  `cmake/ClassicPresentationGeometry.h` shares display-cover detection, and
  `cmake/ClassicPresentationShared.h` supplies fullscreen fitting, centering,
  coordinate transforms and menu/Dock option policy to Classix, the integrated
  68k frontend and the desktop viewer. Each frontend retains its own window
  lifecycle and guest display handling; Classix copies the shared headers into
  its generated head.
  DisplayLib enumerates common resolutions and the original desktop size;
  Display Manager mode changes resize the indexed guest screen and host
  surfaces without changing the Mac's display mode. Only 8-bit indexed modes
  are supported. Direct screen-port drawing alone does not trigger fullscreen
  and is composited into existing windows rather than presented as its own desktop.
  AppKit frame constraints are bypassed during transitions.
  PPC QuickDraw `SetOrigin` shifts port and pixel bounds and the visible
  region, preserves the pen and clip coordinates, and translates drawing and
  dirty rectangles for the port's surface.
  PPC QuickDraw calls that draw into a port with guest-owned pixels (an
  application `baseAddr`) go through `ClassixPortDrawing`
  (src/kernel/classix_copybits.cpp). It converts the pixels to an RGB bitmap,
  lets Classix draw there, and writes the clipped pixels back to their
  indices. Each writeback caches nearest palette matches for repeated RGB
  colors, while retaining tracked indices for unchanged pixels. Each call
  converts only the area it can touch:
  - shape calls use their rectangle;
  - polygon calls use their points;
  - text calls use rows around the pen's baseline;
  - lines use their ends.
  Converting the whole port for every string or oval is avoided because it can
  make even partial drawing expensive.
  PPC QuickDraw region handles use the shared region codec and Boolean
  operations. `OpenRgn` records rectangle frames and horizontal or vertical
  line contours per port, and `CloseRgn` constructs their even-odd region.
  It hides and restores the pen, and framed rectangle and line drawing honor
  pen visibility. The Window Manager initializes `GrayRgn` in low memory
  from the screen bounds below the menu bar; `GetGrayRgn` and
  `LMGetGrayRgn` return the same mutable handle.
  `CalcVisBehind` returns immediately for a null starting window. The host
  maintains a Classic front-to-back list independently of AppKit's visible-only
  order: hiding and showing preserve position, selecting moves to the front,
  creation and `SendBehind` honor hidden references, and closing removes entries.
  `CalcVisBehind` and `PaintBehind` snapshot this complete list and skip hidden
  entries without losing the starting position. Visibility clips content to
  `GrayRgn` and the display, subtracts structures above, and updates affected
  `visRgn` handles in port coordinates. Custom WDEF shapes use the 68k WDEF
  shape path; standard windows use the host frame. `PaintBehind` invalidates
  exposed content, redraws frames and paints the desktop pattern in the
  remaining region of the screen surface. Showing or selecting a hidden
  window invalidates its full content for its first update.
  The Classix host marks window content for display when a dirty rectangle
  arrives, without waiting for the guest's next event call. Presentation
  aligns cropped dirty regions to source pixels and disables interpolation,
  preserving one-pixel details during partial and Retina redraws.
  `OpenCPort` initializes a screen-backed color port with its own graphics
  state, guest-format PixMap, regions and pixel patterns; `CloseCPort`
  releases those records without freeing the caller's port. The PixMap does
  not expose the surface pixels to guest code.
  PPC QuickDraw `Random` reads and updates the guest's `randSeed` global,
  initialized by `InitGraf`, so restoring a seed reproduces the same sequence.
  `FlushEvents` removes only low-level mouse, keyboard, and disk events;
  update and other synthetic events neither get removed nor stop the scan.
  Native key-down and key-up events share a null-safe MacRoman conversion;
  arrow keys use their Classic character codes and retain their hardware codes.
  `GetKeys` returns the host's current per-key state and publishes pending
  direct window pixels; losing application focus clears the key state.
  `GetNextEvent` polls without waiting, and both it and `WaitNextEvent`
  dequeue only when a non-null event was returned, preserving events arriving
  after an empty poll. Window update events remain pending until `BeginUpdate`
  clears them; returning one moves it behind other pending events. Updates for
  hidden windows remain pending but are not returned until the window is shown.
  Apple Event handler installation, lookup and removal use separate
  per-process application and system tables; event delivery and a system-wide
  table are not implemented. `GetWMgrPort` lazily creates a monochrome
  screen-backed port, preserving the current port. This does not implement a
  full Window Manager desktop or the color `GetCWMgrPort`.
  `HiliteWindow` updates the WindowRecord hilite byte; Cocoa remains
  responsible for native key-window and title-bar appearance.
  PPC `ShowWindow` rejects nil or inaccessible window pointers before reading
  the visibility flag; already-visible windows remain a no-op.
  PPC `GetWRefCon` and `SetWRefCon` access the guest WindowRecord's refCon field,
  including direct guest changes; creation initializes it from its arguments
  or `WIND` resource. WindowRecord `nextWindow` is not yet synchronized with
  Cocoa's window order.
  `LMGetCurActivate` and `LMSetCurActivate` read and write the WindowRef at
  guest low-memory address `0x0A64`. QuickDraw `EmptyRect` returns true for
  rectangles whose top is not above the bottom or whose left is not before the
  right. `GetIndString` reads 1-based Pascal strings from `STR#` resources into
  a checked guest `Str255` buffer; missing resources and out-of-range indices
  produce an empty string. `SetWTitle` transfers updated Pascal titles to the
  native window. Classic `CloseWindow` orders a window out without disposing
  its port; `DisposeWindow` closes and removes the native window.
  `DrawPicture` decodes indexed, monochrome and direct-color PICT bitmap
  records, including cropped source rectangles, and flushes before publishing
  the dirty region; PICT region masks and other formats remain unsupported.
  A picture made of several bitmap opcodes (version-1 mask PICTs are often
  stacks of horizontal `PackBitsRect` strips) is composited strip by strip
  at each strip's place in the picture frame, keeping palette indices only
  when all strips share one colour table and together cover the frame.
  PPC `FrameRoundRect` clips the existing patterned fill to an
  inset rounded outline, honoring pen dimensions and visibility; it currently
  supports only `patCopy` and approximates QuickDraw's rasterization with
  Quartz. New gray and color ports initialize their pen location, size and
  mode. `PaintRect` handles `patXor` against the existing bitmap pixels,
  retaining indexed GWorld palette identities and using the shared Color Manager
  conversion for indexed pen colors, including duplicate palette entries.
  Raw indexed pixels may contain values absent from a sparse color table;
  they display as black but retain their original indices through drawing and
  XOR, with XOR results limited to the bitmap depth.
  `PenNormal` restores the solid pen pattern. PPC `CopyBits` supports scaled `srcCopy` between registered ports,
  tracked GWorld PixMaps and guest bitmaps, including non-current
  destinations and region masks. PPC GWorld drawing and `CopyBits` use the
  PixMap's guest-owned pixels as their shared backing, so direct writes through
  `GetPixBaseAddr` and QuickDraw operations see each other's results.
  When the host menu bar is taller than Classic's 20-pixel menu, the stable
  Classic desktop starts below the host menu's excess height. Its guest screen
  bounds and host coordinate conversions use that same desktop, so applications
  size full-height windows and their controls to the available space.
  Standard growable document windows expose their bottom-right grow box to
  `FindWindow` and draw it through `DrawGrowIcon`; the guest's `GrowWindow`
  tracking displays a non-interactive outline, and `SizeWindow` applies the
  dimensions when the drag ends.
  Standard PPC scroll bars draw into their owning window and share geometry
  for rendering, hit testing, and live thumb tracking; arrow and page actions
  run while pressed. Classic controls are guest-dereferenceable handles, and
  `NewControl` reads its ninth argument, the refCon, from the PPC stack.
  Moving or resizing a control invalidates the old window contents.
  Source bitmap views need only contain the
  sampled pixels, not padding after the last sampled row. Indexed bitmap
  color tables are validated and read in bulk before decoding; 8-bit pixels
  use a byte-aligned palette lookup while retaining per-pixel index checks. Raw destination
  commits examine only the clipped area, and raw destinations read and
  write only the affected rows for both CopyBits and CopyMask, preserving
  neighboring packed pixels and row padding; line drawing bounds its raw bitmap
  conversion to the stroked area. Full-size indexed bitmap contexts initialize
  their palette indices directly. `GetCIcon` separates a `cicn` resource into
  guest-owned icon, color-table and pixel handles; `PlotCIcon` scales its mask
  into a region and uses `CopyBits`, with a monochrome fallback for gray ports.
  `DisposeCIcon` releases all three handles. Indexed PICTs keep a per-pixel palette-index plane
  beside each bitmap context; scaled `CopyBits` transfers those indices in
  bitmap row order. Palette tracking retains the original palette identities
  across animation, so subsequent offscreen copies use the current display
  colors and remain eligible for later `AnimatePalette` updates.
  Palette changes invalidate the full affected bitmap surface so IOSurface
  redraw crops stay aligned. `EndUpdate` closes its dirty-region batch so
  later palette frames publish their own updates instead of remaining queued
  after a dialog opens. The PPC TextEdit implementation calculates line starts
  from the destination width and font advances, and recalculates them after
  text edits or `TECalText`. New monostyled edit records inherit the current
  port's text attributes and derive their initial line metrics from the font.
  Their view rectangle clips the destination text. PPC `TETextBox` uses the
  same MacRoman byte measurement, wrapping and line drawing, aligns each
  line in its rectangle, intersects the rectangle with the port clip
  without changing the port or its text position, erases the box first even
  for empty text, and
  draws through the same port drawing path as other QuickDraw calls, so
  offscreen ports receive the text. QuickDraw and TextEdit can
  register user-supplied TrueType fonts in `.cocaine/classix/fonts/` under the
  Classic family name. An optional `families.tsv` in that directory maps
  Classic family IDs and names to PostScript names (one tab-separated entry
  per line), allowing `GetFNum` and text rendering to find locally imported
  fonts and host fonts with different names. The local import contains regular
  outlines; QuickDraw font styles are not yet selected from separate faces.
  Otherwise missing families use available host fonts (Times for New York,
  Geneva for other unavailable families). New QuickDraw ports select their
  default font, and recreated contexts restore the port's font and size.
  Text is drawn from Classic 1-bit bitmap strikes where they exist, as
  QuickDraw drew it: Leopard's `.dfont` suitcases in the system root's
  `/System/Library/Fonts` and `/Library/Fonts` still carry the `NFNT`
  strikes of Geneva, Monaco, Times, Helvetica and Courier at their Classic
  sizes (`src/kernel/classix_bitmap_font.cpp` reads only the resource maps,
  then each FOND's association table). `src/kernel/classix_text_shim.h` is
  force-included into the whole InterfaceLib target and renames
  `CGContextSelectFont`, `SetFontSize`, `SetTextDrawingMode`, `SetAlpha`,
  `Save`/`RestoreGState` and `ShowText` to wrappers that mirror the text
  state per context (Quartz has no getters for it); `ShowText` with a plain
  strike at exactly the selected size and an unscaled upright text matrix
  fills the glyph pixels and advances by whole pixels, otherwise it falls
  through to outlines. Invisible or zero-alpha shows only measure, so widths
  match. `GetFontInfo` reports the strike's metrics. The header avoids
  CoreGraphics headers itself, since MacTypes' `Point` clashes with
  Classix's; styled faces and app-supplied `sfnt`/`NFNT` resources still
  use host outlines.
  PPC `OpenPort` creates a gray context sharing the main screen IOSurface,
  with independently owned visible and clip regions that `ClosePort` releases.
  The host refreshes that surface from visible managed windows and composites
  dirty screen-port pixels back into their content, respecting front-window
  frames. Window drawing refreshes only the changed screen area; selecting a
  screen port still prepares the whole surface. `FrameRect` batches its four
  strips into one dirty publication without changing an enclosing update.
  Context clipping remains independent for each port. This does not
  provide a full desktop framebuffer or support custom `SetPortBits` bitmaps.
  The main device's guest-accessible 8-bit buffer is a two-way mirror of the
  visible managed windows, tracked from the moment `GetMainDevice` creates it
  (games often blit straight to `gdPMap`'s `baseAddr` without calling
  `GetPixBaseAddr`). At cursor, pixel-unlock, key-poll and event-loop
  boundaries, when screen memory changed, screen pixels are reconciled
  (`ClassixIndexedScreen::sync`): a direct guest write wins and is pushed to the
  owning window; a QuickDraw-drawn window pixel is pulled in, preferring the
  current index, then the PICT index, then the nearest palette colour; a
  `SetEntries` change recolours pixels that showed the old entry. Pixels outside
  every window keep their guest value. A window layout change reassigns pixel
  ownership front to back instead of failing. Unchanged blocks are skipped only
  when their owner, palette, guest indices and window pixels all match the
  previous sync. `GetPixBaseAddr` forces a pull first. Once a program has
  written screen memory, every QuickDraw `SetDirtyRect` also pulls the changed
  window pixels in that rectangle at once (`ClassixIndexedScreen::pull`, via a
  `UIChannel` observer): a later sync can't order drawing against direct
  writes, so a program that erased through QuickDraw and then rewrote an index
  a pixel already held, the affected pixels were lost. `SetPalette(-1, ...)` updates the default for subsequently
  created ports without changing existing ports. Desktop and other
  applications' pixels are not represented. `UIChannel` reads complete IPC
  response values in wire order, even when pipe reads split a value, and sends
  argument fields in order.
- **Standalone 68k architecture details.** `--info` inspects native resource forks of files with
  empty data forks and recognizes `CODE` 0 plus code segments as 68k code.
  Resource maps can contain duplicate type/ID references despite Apple's
  guidance to use unique IDs. The inspector retains every reference in map
  order, validates the references it inspects, and classifies code using the first reference for
  each ID, matching Leopard Resource Manager's ID lookup. Leopard can
  enumerate duplicate empty resource references and return the first for ID
  lookup; their presence alone is not grounds to reject the fork.
  In the opt-in build, `COCAINE_CLASSIC_68K=1` runs a separate, single-threaded
  Musashi 68020 with isolated 24-bit memory. Each `m68k_execute` call arms
  Musashi's bus-error `setjmp`; on macOS Musashi is built with
  `_setjmp`/`_longjmp`, because Darwin's `setjmp` saves the signal mask with
  two system calls, which made guest code about 3.5 times slower, including
  visible delays in frame republishing and picture decoding. `classic-m68k`
  checks single steps make no system calls. Ordinary instructions run in
  batches of at most 256 between scheduler and native-window checks; A-line
  traps, low-memory callback returns, faults, tracing and the exact
  instruction limit end a batch. A batch is one `m68k_execute` call: the
  build patches a copy of Musashi's loop (`cmake/ClassixPPCMath.cmake`) so
  that a hook, `cocaine_m68k_before`, can end it before an instruction
  (`batch_stop`); one call per instruction had spent five times as long as
  the instructions. Musashi's reads and writes of the runtime's own memory
  load and store whole words, decided once a batch (`g_quick`); external
  memory, write observers and sound-buffer capture keep the byte-by-byte
  path. Since 2026-12-15 those tests run inside Musashi: the patched loop
  and a patched copy of `m68kcpu.h` (both in
  `build/classix/musashi-generated`) read the C structs `cocaine_m68k_quick`
  and `cocaine_m68k_batch`, shared with `classic68k.cpp`, and make the same
  checks as `batch_stop`, `read_memory` and `write_memory` inline, for
  instruction fetches too; those functions handle everything else. Musashi's
  copy of the 16 registers before every instruction, kept only for bus
  errors, is skipped in a batch, since cocaine never raises one (bring it
  back if anything calls `m68k_pulse_bus_error`). A register-and-memory
  loop went from 70 to 135 million instructions a second (2026-12-14), then
  to about 210. `run_callback`, Classix's way into 68k code, still runs one
  instruction per `m68k_execute`.
  Audio/VBL safe points remain on the emulation thread.
  Repeated foreground `TickCount` calls at the same guest address with an
  unchanged tick yield for at most a millisecond instead of saturating a core.
  These waits run through the scheduler, servicing sound completions and
  advancing VBL deadlines even when the instruction counter is not advancing.
  Interrupt callbacks and interrupt-masked code never take this cooperative wait.
  Integrated windows convert their 256 palette colours
  once per republish, not per pixel, since fades republish every frame.
  It builds an A5 world and jump table from `CODE` 0. `CurStackBase` points
  to the bottom of the below-A5 globals, as expected by application startup
  data initialization, rather than to the separate execution stack.
  It loads segments on `LoadSeg`, and dispatches
  `BlockMove`, `MoreMasters`, `MaxApplZone`, bounded `NewPtr`, `DisposePtr`
  and `GetPtrSize`, handle state, `SetHandleSize` and `StripAddress`, `GetResource`,
  `ReleaseResource`, `ResError`, partial `InitGraf`, `InitFonts`, `InitWindows`, `InitMenus`,
  `TEInit`, `InitDialogs`, `InitCursor`, `HideCursor` and `ShowCursor`, `GetWMgrPort`, limited
  `EventAvail`, limited `FlushEvents`, resource-backed `GetNewMBar`,
  `SetMenuBar`, `GetMenuHandle`, limited `AppendResMenu`, `ParamText`, approximate
  `DrawMenuBar`, and `ExitToShell`.
  The obsolete `CouldDialog`, `FreeDialog`, `CouldAlert` and `FreeAlert`
  residency hints consume their resource ID without loading or releasing
  resources, matching the System 7-and-later Dialog Manager.
  In integrated presentation, 68k `Alert` reads ALRT stage nibbles and DITL
  button, static-text, ICON and PICT items. It substitutes `ParamText`, draws
  images through Leopard QuickDraw (using a matching `cicn` if present, otherwise
  the monochrome `ICON`), and waits for a native button or enabled icon, then disposes its
  temporary window and restores the previous port and device. `StopAlert`,
  `NoteAlert`, and `CautionAlert` first draw ICON IDs 0, 1, and 2 respectively
  at the standard alert position, using the application resource before the
  system fallback. Suppressed stages do not load or draw an icon. Direct and
  callable traps share this path. Alert image lookup searches the 68k resource
  chain first for each type/ID, then asks Leopard's Resource Manager for the
  missing resource. The bridge loads and copies the real resource bytes and
  releases its Leopard handle. The dialog resource cache owns the copied bytes
  independently of loaded 68k handles, so releasing or detaching a handle cannot
  discard its reload source. Cached resources participate in normal ID lookup
  after application resource maps (not `Get1Resource`); full system-map
  enumeration is still unavailable.
  This supplies system alert icons without synthesized artwork or app-specific
  IDs. The installed Leopard `HIToolbox.rsrc` contains `ICON` and `cicn` IDs 0–2;
  its ID 2 color icon is an uncompressed 32×32, 4-bit image with a 1-bit mask.
  Missing resources still fail explicitly. The current alert ID and stage use the Classic
  low-memory globals, so inline stage queries and resets work. Suppressed stages
  return without showing a window. Default alert sounds and `SysBeep` request the host system alert
  sound; repeated requests may overlap. `ErrorSound` can install a 68k Pascal
  sound procedure or disable the sound with nil. Modal filters use a live,
  temporary DialogRecord and the existing dialog callback continuation.
  Pending updates and native activations supply real EventRecords; a false
  filter result permits default handling. Callback completion disposes the
  dialog and its owned handles, restores the port/device and balances direct
  and callable Pascal stacks. Mixed Mode descriptors and other item types
  remain unsupported.
  The standalone 68k Dialog Manager also loads `DLOG`/`DITL` through
  `GetNewDialog` (`0xa97c`), keeping a private item-list copy, owned text/control
  handles and a real `DialogRecord` with a TextEdit handle. `NewDialog`
  (`0xa97d`) uses the same item initialization with caller-provided bounds,
  title, window attributes and item-list handle. It takes ownership of that
  handle, detaching resource-backed lists before replacing their template
  entries with live item handles; disposal releases the list and its owned
  items. Caller-supplied DialogRecord storage remains unsupported. Item lookup,
  replacement, text transfer, edit selection, control title/value/highlight and
  disposal use these guest records. DITL icon items load a matching `cicn` when
  available, otherwise a 128-byte monochrome `ICON`, using the same application-
  then-Leopard resource lookup as alerts. Their live item slot exposes the
  image handle through `GetDialogItem`/`SetDialogItem`. Dialog-created color
  icons are disposed with their component handles on failure or dialog disposal;
  resource-backed monochrome handles and caller-installed replacements are not
  owned by the dialog. `DrawDialog`/`UpdateDialog` scale and clip the icons into
  guest pixels; enabled icons use the native presenter's existing transparent
  user-item hit surface without changing the guest item type. Disabled icons
  remain visible but cannot produce modal hits.
  `DrawDialog`/`UpdateDialog` also draw PICTs; enabled picture items use the
  same hit surface while disabled pictures cannot produce modal hits. They
  refresh native buttons, checkboxes, radios and text fields, then invoke direct
  Pascal user-item procedures in the dialog port. `ModalDialog` uses the same
  native presentation helper as alerts, copies edited MacRoman text back, and
  invokes an optional direct Pascal filter with pending dialog update events
  before waiting for native item activation. This lets application filters paint
  background pictures and call `BeginUpdate`/`UpdateDialog`/`EndUpdate` before
  text is drawn over them. Unhandled updates use the same balanced update/draw
  path; entering the modal wait alone does not redraw guest items. Native item
  activations still reach the filter as mouse-down records before returning a
  hit. Callback registers, stack, port and device are
  preserved; nested dialog drawing uses separate continuation frames.
  Filter event and item-hit storage sits above the callback's Pascal argument
  block so local variables and nested Toolbox calls cannot overwrite it.
  `GetNewDialog` reads its optional `dctb` and the item list's matching `ictb`.
  Content/text colors initialize the dialog port, and its background is erased
  when first visible, before application drawing. Static text style records
  validate offsets and font names, apply their font/face/size/mode and RGB
  overrides, and render through Leopard TextEdit instead of an unstyled AppKit
  label. This shares the single-run style-scrap builder with `TEStyleNew`.
  The native presenter does not overlay labels already drawn into guest pixels.
  Control color tables and editable-item font/color overrides remain unsupported;
  buttons and editable fields retain native styling.
  Resource control items (DITL type 7) load their `CNTL` templates and use the
  item-list bounds. Standard button, checkbox and radio procedures share the
  existing control records. Popup-menu procedures load their `MENU`, retain a
  popup data handle, and expose one-based selections through the same guest
  control value used by `GetCtlValue`/`SetCtlValue`. Native popup controls preserve
  disabled items and separators, return their selection before modal filters
  run, and support a resource-specified title width. Hierarchical popup controls
  and custom control procedures remain unsupported and fail explicitly.
  Filters do not receive idle, arbitrary mouse or individual key events, so this
  is not general Classic modal event dispatch. Caller storage,
  Mixed Mode callbacks and modeless `DialogSelect` are not
  implemented; `UpdateDialog` refreshes all items rather than clipping by its
  supplied region. Parameter substitutions are snapshots at creation.
  The 68k runtime fills the exception vector table (low memory `0x08`-`0xFF`)
  with a stub at `0x2258` instead of leaving it zero, as a real Mac's table is
  never zero. Some 68k code can accidentally read a low vector while
  dereferencing a nil object; a real nonzero table can therefore affect its
  result. With an empty table such a probe incorrectly appears disabled.
  Running the stub (an unhandled CPU
  exception) reports an unsupported trap and stops, so failures stay visible.
  If another 68k app misbehaves like this, first check whether it dereferences
  a nil object and reads undefined low memory.
  A generic configuration-dialog path needs the live item list
  at DialogRecord +156, Get/SetDialogItem, user-item drawing, radio titles/values,
  Get/SetPenState and the TextEdit handle even without an edit item. Its
  These resource shapes bound the shared implementation; no app ID is
  special-cased and no microphone samples are invented.
  Printing Manager `PrGlue` (`0xa8fd`) reads its long selector from the
  Pascal stack, including through callable trap stubs. `PrOpen` and
  `PrintDefault` report unavailable printing with low-memory `PrintErr`
  (`0x944`) set to `iPrAbort` (128); print records remain unchanged.
  `PrValidate`, `PrStlDialog` and `PrJobDialog` likewise set the error and
  return false. `PrError` and `PrSetError` read and write the signed error
  word, and `PrClose` preserves it. Unknown selectors still stop explicitly;
  no printer driver or successful printing is emulated.
  `CountResources` (`0xa99c`) counts matching resource-map entries, not loaded
  handles, across the modeled maps independently of the current file. Empty, compressed and
  unloaded resources count even with `ResLoad` disabled.
  The result occupies the caller's Pascal word slot and clears `ResError`.
  The partial System map has no enumerable cursor catalog, so counting
  Leopard-backed `CURS` resources stops with an explicit diagnostic.
  `GetIndResource` (`0xa99d`) selects open-map entries by signed,
  one-based index in resource-map order, not by resource ID or loaded-handle
  order. Like `CountResources`, it ignores `UseResFile`. It shares handles
  and deferred loading with `GetResource`, including through callable trap
  stubs. Invalid indices and missing types return nil and set `ResError` to
  `resNotFound` (-192); successful lookups clear the error. System cursor
  enumeration remains unavailable rather than treating an index as an ID.
  The fork inspector retains raw resource-name bytes from the resource map,
  checking name offsets and Pascal-string lengths against the map bounds.
  `GetResInfo` (`0xa9a8`) returns the stored ID, type and Pascal name without
  loading data. Unnamed resources return an empty Pascal string, and names
  retain their original bytes rather than being decoded as UTF-8. Output
  words and longs must be aligned; string buffers may be byte-aligned.
  Unregistered or corrupt handles report `resNotFound` without changing the
  output buffers. Deferred resources with a valid empty handle are supported.
  `GetString` (`0xa9ba`) looks up `STR ` resources by signed resource ID using
  the same handles and loading path as `GetResource`. It preserves the raw
  Pascal-string bytes and does not copy an already loaded string. It honors
  `ResLoad`, so unloaded strings can return empty handles for later explicit
  loading. Missing strings return nil with `ResError` set to `resNotFound`
  (-192); successful lookups clear the error. `STR#` lists are distinct
  resources and are not treated as individual strings.
  `OpenResFile` (`0xa997`) resolves raw Classic filename bytes through
  Leopard's `FSMakeFSSpec`, `FSpMakeFSRef` and `FSRefMakePath`, preserving
  MacRoman names and colon paths relative to the application directory.
  The resolved path goes through `Process::host_path` before opening the
  native resource fork read-only; home-directory privacy redirection is not
  bypassed. Native and Leopard errors return -1 with the corresponding
  `ResError`; malformed maps and empty forks are rejected.
  `CreateResFile` (`0xa9b1`) copies and validates the guest Pascal name and
  calls Leopard's `HCreateResFile` with the current default directory, then
  copies Leopard's `ResError` to low memory. Empty names return `bdNamErr`.
  This creates an empty map without disturbing an existing data fork, but does
  not implement Classic `CreateResFile`'s additional poor-man's search-path
  duplicate check.
  Opened maps live in stable records owning their descriptors and resource
  metadata, including valid forks without `CODE`. New files become current
  at the head of the chain; reopening an inode returns its existing reference
  without reselecting or reordering it. `GetResource` searches from the
  current file toward older files, while counting and indexed lookup visit
  every map newest-first regardless of `UseResFile`.
  Resource handles retain their source-file identity, so `HomeResFile` and
  deferred loading or reloading use the owning fork even with overlapping
  IDs. `LoadSeg` still resolves application code. Preload attributes are
  honored when `ResLoad` is enabled. Runtime teardown closes external fork
  descriptors, but not the borrowed application descriptor. `CloseResFile`,
  raw resource-map handles and writes remain unsupported.
  `SetResLoad` (`0xa99b`) reads the first byte of its Pascal Boolean slot,
  ignoring padding, and updates low-memory `ResLoad` (`0xa5e`). Disabled
  lookups return stable empty handles for unloaded resources, including
  application resources and Leopard-backed System cursors; loaded data is
  preserved. Re-enabling loading does not eagerly load resources: the next
  lookup or an explicit `LoadResource` fills the same handle. `LoadResource`
  and `LoadSeg` load independently of `ResLoad`. Compressed resources can be
  found without loading but still fail explicitly when loading is requested.
  `GetToolTrapAddress` and `GetOSTrapAddress` expose callable guest stubs for
  supported traps, and a shared unimplemented address for the rest.
  Legacy `GetTrapAddress` (`0xa046`/`0xa146`) masks its input to nine bits
  and selects the OS table for numbers `0x00`–`0x4f`, `0x54` and `0x57`,
  otherwise the toolbox table, including guest patches. `SetTrapAddress` uses
  the same selection; `SetOSTrapAddress` and `SetToolTrapAddress` patch the
  corresponding per-run table. Patched OS calls preserve dispatcher registers,
  pass the trap word in D1, and set condition codes from D0.w on return;
  saved original stubs support chaining and restoration. Patched toolbox
  A-line calls enter guest handlers with a return address, including auto-pop
  calls. The original `LoadSeg` stub can be tail-chained from a guest patch.
  `FixRatio`, `FixMul`, `Long2Fix` and `Fix2Long` consume their Pascal
  arguments and write their result into the caller's reserved stack slot.
  `HiWord` and `LoWord` return the signed 16-bit halves of a long value through
  the same Pascal result convention, including callable trap forms.
  `classic68k_sane` owns `FP68K`/Pack4 (`0xa9eb`) selector decoding and
  operands, exposing only a memory bridge and per-run environment to the
  runtime. It consumes selector and operand pointers from the Pascal stack.
  Core add, subtract, multiply, divide, remainder, comparisons,
  square root, sign operations and integral rounding use Musashi's existing
  SoftFloat backend, preserving 80-bit precision rather than narrowing through
  ARM64's double-sized `long double`. Conversions handle packed 80-bit and
  padded 96-bit extended values, IEEE single/double and signed integer/comp
  operands. Per-run SANE environments control rounding and precision, retain
  exception flags and support procedure entry/exit and exception queries.
  `FOCLASS` classifies the source without converting or quieting a NaN.
  Decimal records can be converted to single or double precision via macOS's
  numeric conversion routines, with guest rounding and exception flags isolated
  from the host floating-point environment. Other decimal destination formats
  remain unsupported.
  Comparisons set Classic condition codes, including unordered NaNs.
  Remainder uses nearest-even quotient selection and returns its signed low
  seven bits in D0.w, including ratios too large for a host integer.
  Backend rounding, precision and exception globals are restored after each
  trap so SANE cannot change the emulated FPU's state. Unsupported selectors
  and enabled exception halts fail explicitly.
  Application-fork resources use stable guest handles until released; released
  blocks and handles are reused, and CODE resources share storage with the
  segment loader. The implicit application zone reserves master pointers in
  64-entry blocks, initially and on `MoreMasters` or handle exhaustion.
  Reservation is bounded by the fixed handle pool, not a modeled heap zone.
  Allocated handles retain their lock, purgeable and resource flags. Ordinary
  handles, application resources and disposable regions can move during heap
  compaction; unlocked purgeable blocks can be emptied under allocation pressure.
  Pointer allocations, loaded CODE, bridge-owned manager storage and changed
  resources stay pinned. Application and system handles use separate bounded
  arenas; custom zones and zone headers are not modeled.
  `MaxMem` and `MaxMemSys` purge all eligible handles, compact their arenas and
  return the largest allocatable block in D0 with zero additional growth in A0.
  `PurgeSpace` and `PurgeSpaceSys` return total free bytes in D0 and contiguous
  bytes in A0 without touching the stack or purging memory. The application
  query adds unlocked purgeable resource, managed and region allocations to a
  copy of the free list, merging adjacent blocks and the unallocated tail.
  Locked and pinned handles and the separate CODE arena are excluded. System
  queries include system handles and pointers.
  `CompactMem` and `CompactMemSys` move unlocked blocks down within gaps bounded
  by pinned allocations. Overlapping moves use memmove; master pointers and
  runtime ownership metadata are updated together. Free lists include the
  unallocated tail after compaction. Graphics globals and the current stack
  remain protected. The result is returned in D0; A0 and the stack are preserved.
  `MaxBlock` and `MaxBlockSys` use the same compaction plan to report the
  largest obtainable contiguous block, without actually moving or purging
  handles or changing free lists.
  `PurgeMem` and `PurgeMemSys` accept a requested size in D0, returning noErr
  after purging enough eligible blocks to satisfy the request, or memFullErr
  if the heap cannot provide it. They preserve A0 and the stack and set MemErr.
  Purging clears data pointers without recycling master pointers. Resource
  backing is retained: GetResource and LoadResource reload into the same handle,
  including cached Leopard cursor data. EmptyHandle and ReallocateHandle provide
  the ordinary empty-handle lifecycle; reallocation clears lock/purge flags.
  Allocation pressure first compacts, then purges and compacts again before
  reporting exhaustion. Copying and resizing operations protect their source
  handle during recovery so no cached source pointer is moved or purged.
  `NewHandle`, `NewHandleSys`, `DisposeHandle`, `GetHandleSize` and `DetachResource`
  support independently owned handles. `SetHandleSize` preserves the old bytes,
  grows in place when possible, and otherwise moves unlocked ordinary,
  resource and region handles; a locked block that cannot grow in place
  returns `memFullErr`. CODE resources and other manager-owned handles cannot
  be resized. `MoveHHi` cannot move blocks toward the high end of the heap.
  The system arena is bounded storage, not a complete system zone.
  A guest-visible vertical retrace queue supports system-based `VInstall` and
  `VRemove`, zero-phase tasks and approximately 60 Hz callbacks. Guest queue
  edits are validated, including removal of callbacks already pending.
  `classic68k_vbl` owns queue synchronization, link rewriting, installation,
  removal and pending-task cleanup while the runtime remains responsible for
  dispatching due callbacks. Other phases and slot queues are unsupported. The
  CPU runs in supervisor mode for Classic interrupt masking. Both blocks of the legacy `SoundBase` buffer
  start with unsigned 8-bit silence. The standalone runtime captures the first
  even-offset sample write across each VBL callback batch and sends that
  370-sample block to the bootstrap's Core Audio output at 22,200 Hz, starting
  at that write and wrapping within the block. Silent frames are kept for
  timing, and the low-memory volume controls output gain. Synchronous and
  immediate sound-driver volume controls ignore the asynchronous completion
  field, which is not used by those calls. Guest drivers can produce music
  and voice PCM after startup; loading can cause underruns.
  `SysEnvirons` permits its separate effects VBL task to initialize instead
  of taking a legacy fallback with a zero system version. Captured startup
  output correlates above 0.98 with two application voice samples before
  music starts.
  VIA timing, interrupt behavior and general Sound Manager support remain incomplete.
  `CurResFile`, `UseResFile` and `HomeResFile` use a virtual reference for the
  application fork, also exposed through `CurMap` and `CurApRefNum`. With the
  QuickDraw bridge, a partial virtual System resource map contains Leopard's
  monochrome `CURS` resources. Application cursors take precedence until
  `UseResFile(0)` selects the System map. Their bytes are copied into separate
  68k resource handles. `SetCursor` copies the monochrome cursor record to
  low-memory `TheCrsr` without changing the hide/show nesting level. Integrated
  windows and the viewer display monochrome cursors with their hotspots, approximating inverse
  pixels as black. `GetCCursor` materializes the application `crsr` resource or
  Leopard's system cursor into independent 68k cursor, pixmap, pixel and color-table
  handles; `SetCCursor` converts the indexed or direct pixels and mask to a native
  cursor, and `DisposeCCursor` releases those handles. The viewer receives cursor
  shapes through the session control mapping, independently of visibility and pacing.
  Other resource
  forks and System resource types are not provided.
  `GetPicture` resolves application `PICT` resources through the same live
  resource-handle metadata. `BitTst` consumes a pointer and signed 32-bit bit
  number on the Pascal stack, counts bits most-significant first, and returns
  a byte-aligned Pascal Boolean. Negative indexes address preceding bytes.
  `BitAnd` and `BitOr` support direct and callable Pascal trap dispatch.
  `Get1Resource` and `Get1NamedResource` search only the current resource map;
  named lookup compares MacRoman names without case or diacritics.
  `GetCIcon` validates
  the shared `cicn` resource layout and creates independent icon, color-table
  and pixel handles; `DisposeCIcon` releases those owned handles. `PlotCIcon`
  scales the icon mask into the current color port's clipping region and uses
  Leopard CopyBits for its indexed or direct-color pixels.
  `SndSoundManagerVersion` returns the modeled version and `SndChannelStatus`
  reports channel playback. Default output volume starts at full stereo and
  scales sampled Sound Manager channels, but not legacy SoundBase output.
  `ClassicSoundInput` handles the 68k Sound Input dispatch selectors, validates
  packed SPBs and drains a bounded native AudioQueue input buffer on the guest
  execution thread. The capture callback never accesses guest memory.
  The default microphone supports mono/stereo unsigned 8-bit or big-endian
  signed 16-bit PCM at 11.025, 22.05 or 44.1 kHz. Opening/querying a device
  does not request microphone access; recording or enabling level metering
  requests AVFoundation authorization. Denial and hardware/overflow errors
  are reported explicitly. Runtime and launcher privacy descriptions are
  bundled, including an embedded Info.plist for the command-line runtime.
  Synchronous/asynchronous SPB recording supports buffer bounds, duration,
  status, metering, pause/resume and partial stop. Nil-buffer asynchronous
  recording supports metering without writing sample data. Completion routines
  are queued and invoked with their SPB on the guest thread, using the Sound
  Manager callback register/stack preservation path. Integrated modal idle
  servicing drains capture, but completion delivery waits for guest execution
  to resume. Input interrupt routines and direct-to-file recording return
  explicit unsupported errors.
  `SndRecord` presents a single Classic-style panel with Record, Pause/Resume,
  Stop, Play, Save and Cancel controls, input metering, a progress bar and
  elapsed/available time. Preview uses an independent native audio player and
  does not alter guest playback. Recording stops at the supplied buffer limit,
  leaving the panel open for playback, re-recording or saving. It captures up to
  60 seconds of mono 22.05 kHz unsigned 8-bit PCM and constructing a format-1
  `snd ` handle with a standard SoundHeader and offset-based buffer command.
  The panel uses that fixed format rather than the requested initial quality;
  custom modal filters are unsupported. A supplied sound handle retains its
  allocation size: its capacity, less resource/header overhead, bounds recording
  time, and unused sample storage is padded with silence. Only a nil input
  handle receives a newly allocated, recording-sized handle. Cancellation
  leaves supplied handles and their contents unchanged.
  PPC Sound Input wrappers remain unimplemented.
  `Gestalt` recognizes `sysv`, returning `0x0900` as a virtual Mac OS 9
  compatibility target, not a claim that a System file or complete OS 9 APIs
  are present. `mach` reports the virtual New World Mac model (406), rather
  than leaving applications to interpret an undefined result as an older
  machine. `proc` reports the emulated 68020 (3).
  `qd  ` reports `0x0220` when the Leopard Color QuickDraw bridge
  is active and zero for the partial monochrome implementation. Other selectors
  return `gestaltUndefSelectorErr` and are logged.
  `SysEnvirons` accepts record versions 1 and 2 and uses its register ABI
  (D0 version, A0 record). It reports the same virtual `0x0900` system target,
  the emulated 68020 and bridge-backed Color QuickDraw when available.
  Machine, keyboard, AppleTalk and system-volume identifiers remain unknown,
  and FPU support is not advertised. Invalid versions return `envBadVers`
  or `envVersTooBig` without modifying the record.
  `GetZone` returns the current low-memory zone identifier; custom zones
  remain unsupported. `FreeMem` and `FreeMemSys` sum released blocks and
  unallocated arena space, unlike `MaxMem`'s largest immediately allocatable
  block.
  The code and resource arenas are available to their fixed limits from startup,
  so `MaxApplZone` needs no expansion in this model; guest-defined application
  zone headers or heap limits stop explicitly.
  `InitGraf` initializes the 68k QuickDraw globals and points `screenBits` to
  an isolated monochrome guest framebuffer (640x480 without the bridge). Its arrow cursor is an
  approximation; the framebuffer has no viewer or drawing implementation.
  With `COCAINE_CLASSIC_QD_BRIDGE=1` and a Leopard sysroot, a PowerPC
  Python bootstrap loads Leopard's QuickDraw and enters Musashi through a
  one-shot host call in the same process. `InitGraf` creates an 8-bit
  offscreen PowerPC `GWorld` and a 68k-visible screen device, PixMap, color table and pixel
  storage. The bridged screen uses the session's `COCAINE_DISPLAY` dimensions,
  including the normal host-sized default. Larger monochrome and indexed
  framebuffers occupy pinned storage in the CODE arena, outside the application
  heap and SoundBase area; subsequent CODE resources allocate after them.
  Displays whose buffers exhaust that 24-bit arena fail explicitly.
  `Color2Index`, `Index2Color`, `InvertColor`, `RealColor`,
  `SetCPixel` and `GetCPixel` make
  checked PowerPC calls; pixel calls synchronize the addressed byte so that
  direct 68k writes are observed. `SetEntries` applies indexed or sequential
  palette updates through Leopard and synchronizes the resulting color table
  back to 68k memory; existing indexed pixels then use the updated colors.
  The bridge explicitly calls `CTabChanged` and rebuilds the device inverse
  table after updates, so RGB drawing cannot reuse the previous palette's indices.
  It accepts direct edits to the entries being updated. `GetCTSeed` and
  `QDError` call Leopard; `MakeITable(nil, nil, 0)` synchronizes the guest
  device table and rebuilds the current Leopard device's inverse table.
  `ProtectEntry` and `ReserveEntry` call Leopard on the modeled screen device
  and copy the resulting entry flags and table seed back to 68k memory.
  Leopard retains responsibility for client/reservation bits and `QDError`,
  including preserving an earlier error after successful protection changes.
  Other current graphics devices are rejected explicitly for these operations.
  Explicit color tables and inverse-table handles are also supported for
  resolutions 3 through 5, using Leopard to generate the inverse table.
  Application-owned GDevices can be selected and their attributes queried or
  changed, although operations requiring a modeled screen still validate it.
  `GetMaxDevice` returns the single modeled screen device, including for
  off-screen and empty rectangles, as observed in Leopard QuickDraw. Device
  queries can initialize the screen device before an application calls
  `InitGraf`; initializing its graphics port later preserves that device.
  `RGBForeColor` and `RGBBackColor` set the color-port state;
  `GetForeColor` and `GetBackColor` read it.
  Legacy `ForeColor` and `BackColor` preserve the full supplied long in
  monochrome ports. In color ports they translate the eight named Classic
  colors to RGB and resolve the index through Leopard's current color table;
  unnamed values map to black, as in Color QuickDraw.
  `OpenCPort`, `InitCPort` and `CloseCPort` manage a
  full-screen color port with its own PixMap, regions, patterns and GrafVars;
  its PixMap initially shares the screen's color table. A validated
  application-modified 8-bit PixMap can draw into its own pixel storage.
  `OpenPort`, `InitPort` and `ClosePort` manage monochrome ports and their
  clipping regions, but arbitrary monochrome-port drawing remains incomplete.
  Modified port-owned handles
  cannot be reinitialized or closed, and their storage is reused on close.
  The common 68k master-pointer table records the logical size of resource,
  application and manager-owned handles, so `GetHandleSize` works for port
  PixMaps and regions as well as ordinary handles. `RecoverHandle` resolves
  an exact live data pointer through that same table and rejects disposed
  or stale pointers. `HandToHand` copies
  supported handles into independently allocated application handles.
  Disposal invalidates that metadata before the master pointer is reused.
  `SetPort` and `GetPort` access the current QuickDraw port, including
  restoration of a nil port. With the QuickDraw bridge, `InitGraf` creates and
  selects a screen-backed default color port, reused on reinitialization;
  without the bridge the initial port remains nil. `SetPortBits` updates legacy
  monochrome ports; managed color ports retain their IOSurface-backed PixMap.
  With the bridge, `NewCWindow` creates a screen-backed color window from
  direct bounds, title and flags; `GetNewCWindow` and `GetNewWindow` create
  color-capable ports from application `WIND` resources. They require nil
  caller storage and front insertion (or a nil behind pointer for the first
  window). Existing window records and their regions and palettes
  remain live. Visibility subtracts front windows from those behind them.
  Hiding or showing a window preserves its list position; the front visible
  window and clipping are recalculated without reordering hidden windows.
  `SelectWindow` moves the selected window to the front without showing a
  hidden window, recalculates visibility and invalidates newly exposed content.
  `BringToFront` uses the same ordering and exposure path without changing
  highlight or activation state; activation events track selection separately
  from window order. `DragGrayRgn` and `DragTheRgn` track live mouse state in
  the caller's local coordinates, constrain the offset point to the limit
  rectangle, apply horizontal/vertical constraints and cancel outside the
  slop rectangle. In the shared display they XOR a one-pixel region outline
  through Leopard QuickDraw. Integrated presentation instead displays the
  clipped, patterned outline in a transparent, mouse-ignoring native overlay
  above the guest windows, including over the host desktop. The overlay moves
  without modifying retained window pixels and is removed on release,
  cancellation or interrupted execution. The calls return the displacement
  without changing the source region or current port. Direct 68k action procedures run before
  the low-memory `DragHook`; audio refills and VBL tasks remain serviced while
  tracking. `DragTheRgn` uses the low-memory `DragPattern`.
  Manual `CopyBits` tracking through unmanaged screen-backed ports uses the
  same native overlay for full-color drag images. This includes application
  `OpenCPort` ports, not just the Window Manager ports; actual pixel storage
  identifies screen destinations, excluding offscreen surfaces and managed
  window ports. While the mouse is held, clipped copies save underlying pixels
  and derive image coverage from differences against that background. A composite
  copy that restores the old position and draws the new one clears old coverage
  and retains only changed pixels as the silhouette boundary. The presenter
  uses the shared Classic `CalcMask` exterior flood fill to keep enclosed
  interiors opaque even where their colors match the saved background.
  Background connected to the outside stays transparent rather than following
  the image as a rectangular patch.
  Publication waits for display synchronization, not the intermediate restore blit.
  Drawing uses the button state last observed by the guest's mouse/event calls;
  it does not pump host input midway through a blit. The overlay's view uses
  host-area dimensions so scaled guest displays keep drag images aligned.
  Drag bitmaps and native overlay windows are cropped to their covered bounds;
  unchanged images are not rebuilt on every display tick. Palette changes still
  refresh an otherwise stationary drag image.
  Window snapshots use the saved background beneath covered pixels, so drag
  images never enter retained native window backing. Mouse release and runtime
  cleanup remove the overlay; it ignores input and does not change focus.
  Integrated mouse mapping preserves coordinates outside the originating
  view during a drag instead of pinning them to its edges; only the 16-bit
  Classic Point range is saturated. This lets the guest track a drag between
  windows and evaluate its own limiting and slop rectangles.
  `StillDown` peeks for pending mouse-down or mouse-up events without removing
  them. With host input available, it also returns false when the mouse button
  is released, as Leopard does; an empty queue alone does not mean the button
  is held. Without presentation it retains queue-only observation.
  `windowKind` is `userKind` (8), and normal selection
  hilites the selected window. `SetWindowPic` and `GetWindowPic` retain an application-owned
  picture handle. `DisposeWindow` removes a managed window, releases its
  port, regions and automatic palette, preserves the other windows' order,
  and invalidates exposed content. Windows share the full-screen framebuffer;
  independent backing stores and arbitrary window ordering are unsupported.
  `GetGWorld` returns the current port and device; `SetGWorld` with a nil
  port restores the Window Manager's screen port. `GetCWMgrPort` lazily creates
  a persistent screen-backed color manager port with the monochrome manager's
  initial visibility and clip regions, without changing the current port.
  This manager-owned port cannot be closed by the application.
  Generic `ClosePort` recognizes managed color ports and uses the same ownership
  validation and handle cleanup as `CloseCPort`; monochrome ports retain their
  existing cleanup path.
  `NewGWorld` supports 8-bit
  indexed worlds with default or caller-supplied color tables. Their
  guest-side pixels, palette, regions and port state are independent.
  `noNewDevice` attaches an existing modeled graphics device, using its pixel
  depth and color table without modifying or disposing that device.
  Depth zero attaches the screen device and ignores the table and device
  parameters; otherwise the device parameter is ignored unless `noNewDevice`
  is set. `SetGWorld` and `GetGWorldDevice` preserve the attached device identity.
  Owned offscreen devices cannot be disposed while another world borrows them.
  A supplied table is validated against its handle size and the 8-bit depth,
  then copied before allocation can compact the source handle. The world
  retains the exact table size, seed, flags and entries even after the caller
  modifies or disposes the original. Depth zero ignores the table parameter.
  `QDExtensions` is also available through callable trap stubs.
  `HiliteWindow` updates the managed window's highlight flag without changing
  visibility, ordering or activation events. Visibility recalculation preserves
  explicit highlights until the front window changes. Native frame appearance
  still follows host focus rather than this guest flag.
  `SetWTitle` copies the Pascal title into the window's owned title handle and
  updates its native presentation title; `GetWTitle` copies it back to the
  caller. Empty and 255-byte titles are supported. Closing a window disposes
  its title handle, and retained windows keep their independent titles.
  Drawing synchronizes the selected guest surface with a dimension-matched
  Leopard GWorld; switching surfaces preserves guest pixels and palettes,
  including shortened tables with fewer than 256 entries.
  `GetGWorldPixMap`, `GetGWorldDevice`, `LockPixels`, `UnlockPixels`,
  `GetPixBaseAddr` and `DisposeGWorld` cover these worlds. Other depths remain
  unsupported.
  PixMap and device queries, pixel locking and base-address lookup also accept
  managed screen-backed color ports, not just offscreen worlds.
  `DisposeGWorld` still requires an offscreen world. `CopyBits` accepts a
  managed destination's dereferenced PixMap as well as its indirect portBits
  representation, preserving current-port clipping and non-current destination
  bounds through the same copy path.
  All native bridge surfaces select the saved indexed screen GDevice explicitly,
  preventing an offscreen or direct-color device from breaking `SetEntries`.
  `DrawPicture` copies the complete live picture into a temporary Leopard handle,
  draws it with the guest clip and destination rectangle, synchronizes clipped
  pixels back, and disposes the temporary handle.
  `GetFNum`, `RealFont`, `GetFontInfo`, `StringWidth`, `TextWidth`, `DrawString` and `DrawText` use Leopard's
  Font Manager and QuickDraw. `TextFont`, `TextSize`, `TextFace` and `TextMode`
  preserve style in each guest port; metrics and drawing install that style on
  the native GWorld. `SetFontLock` loads and changes the purge state of a valid
  guest `FONT`, `NFNT` or `sfnt` resource named by `FOutFontHandle`, and updates
  `FondState`. Text drawing restores clipping and updates the guest pen
  to the native final position. `DrawText` and `TextWidth` validate their raw
  buffer, signed byte offset and count, then pass the selected bytes to Leopard
  without a Pascal-string length limit.
  The 68k `ScriptUtil` dispatcher supports
  `StyledLineBreak` (`0x821cfffe`) through Leopard's implementation, preserving
  its fixed-point remaining width, break offset and byte-sized Pascal result.
  `DrawJust` (`0x8008001e`) uses Leopard's `DrawJustified` with signed slop
  converted to fixed point and unit scaling. Both accept raw text buffers
  rather than limiting input to Pascal strings; drawing shares the existing
  style, clipping, color and pen synchronization path.
  Other ScriptUtil selectors stop explicitly. Monostyled TextEdit uses the same
  bridge for measurement and drawing; the rest of the Classic text API remains
  incomplete.
  `MoveWindow` preserves local port coordinates by shifting the bitmap origin
  opposite the global movement; a nil window is ignored. Window creation,
  movement and resizing preserve the application's clipping region, which
  starts unrestricted. Visibility alone clips drawing to the window and screen,
  so changing the origin does not mask borders against obsolete local bounds.
  `SizeWindow`, `MoveWindow` and `ShowHide` read Pascal Booleans from the first
  byte of their word-aligned argument slots, ignoring padding.
  Hiding or disposing a window repaints exposed desktop pixels with `DeskPat`
  and invalidates exposed visible-window content. Desktop damage excludes every
  remaining visible window's structure and the menu strip. This uses the same
  monochrome-pattern and native indexed-copy path as `PaintBehind`.
  The window owns a global-coordinate update
  regions: invalidation unions content-clipped local damage, validation removes
  it, and event polling reports pending damage for visible managed windows in
  front-to-back order.
  `BeginUpdate` saves the visible region, intersects it with the damage in
  port coordinates and clears the damage; `EndUpdate` restores visibility,
  including after a port-origin change. Damage accumulated during drawing
  remains pending. Window visibility is clipped to the display below the menu
  bar. Nested updates and window geometry or visibility changes during an
  update are rejected.
  `MoveTo`, `Move`, `GetPen`, `PenSize`, `PenMode`, `PenNormal`, `PenPat`,
  `BackPat`, `HidePen`
  and `ShowPen` maintain pen state for managed color ports. Pen-state
  access, movement, size, mode, normalization and visibility also work on
  managed monochrome ports, including the Window Manager port; `PenPat` and
  `BackPat` also update their inline patterns.
  `GetPenState` and `SetPenState` use the inline eight-byte pattern in a
  monochrome GrafPort rather than a color port's PixPat handle.
  `LineTo` and `Line`
  draw through Leopard's QuickDraw and update the 68k pen position. `FrameRect`,
  their paint, erase, invert and fill variants, and the same variants for
  ovals, rounded rectangles and arcs, plus `PaintRgn`, use Leopard's QuickDraw, passing pen
  size, mode and visibility and
  synchronizing the 8-bit screen around each operation. The monochrome Window
  Manager port uses this same drawing bridge, with its inline pen/background
  patterns and translated legacy foreground/background colors rather than
  CGrafPort PixPat handles and RGB fields. Text and bitmap copies use the same
  color translation. Managed application monochrome GrafPorts use native packed
  1-bit Leopard GWorlds rather than the indexed screen. Each operation validates
  an even, unflagged rowBytes, signed bitmap bounds, and the complete backing
  range in a live pointer, handle, A5 globals, stack or screen allocation.
  Bitmap bounds, portRect, visRgn and clipRgn intersect in guest coordinates;
  the bridge applies the bitmap origin without rewriting the guest records.
  Synchronization copies only active bytes per row and preserves padding and
  unused low bits of an odd-width final byte. CopyBits and text readback merge
  individual clipped bits, so non-byte-aligned clips cannot overwrite neighbors.
  When rows overlap, `EraseRect` processes them in top-down order. Black-on-white
  `srcOr` and `srcBic` text merges the rendered bit changes across aliased rows;
  other drawing operations and text modes still reject this layout.
  The cached offscreen GWorld is keyed by depth as well as size; switching back
  to 8-bit surfaces restores their palette. Guest pixel addresses are never
  retained across operations. SetOrigin shifts bitmap bounds, portRect and
  visibility, leaving the clip and pen alone; coordinate conversion uses the
  bitmap origin. CopyBits supports a current managed monochrome destination,
  but non-current destinations still require a managed color port.
  `classic-monochrome-bitmap` checks routing, live storage and rejected records;
  `classic-monochrome-quickdraw` runs a synthetic resource-fork guest against
  Leopard (both PPC interpreter and JIT), checking packed pixels, odd widths,
  padding, clips, origin changes, overlapping copies, color/mono conversion and
  pixel access without launching a real application or creating a display.
  `SetPortBits` copies a monochrome BitMap without changing portRect or regions;
  subsequent drawing still validates the complete live backing range and stride.
  `MovePortTo` changes bitmap/PixMap bounds relative to portRect, preserving map
  dimensions and leaving portRect and regions untouched.
  `GetPixPat` resolves application and Leopard system `ppat` resources and
  reconstructs the pattern, pixel map, pixel data and optional color table as
  independent guest handles; `DisposePixPat` releases them. Type 0 and
  uncompressed type 1/2 patterns in the supported formats are accepted;
  malformed or unsupported resources stop explicitly. The owned handles are
  pinned and cannot be disposed, emptied or resized individually. `NewPixPat`
  and `MakeRGBPat` snapshot Leopard's actual pattern, map, data and table;
  RGB patterns retain the extra requested-color entry after the dither palette.
  `CopyPixPat` preserves destination handle identity. Pen/background installation
  owns copied child handles, so disposing the source cannot invalidate drawing.
  Resetting or closing the port releases these children. `FillCRgn` and `FillCRect`
  reconstructs the live pixel pattern in Leopard QuickDraw and preserves region
  clipping; monochrome patterns use Leopard `FillRgn`. Indexed patterns without
  a color table use the foreground/background gradient, rejecting unspecified
  8-bit rounding. `PenPixPat` and `BackPixPat` reconstruct and install the copied
  patterns in Leopard before drawing; monochrome restoration clears them.
  Highlighting modes remain unsupported. `OpenRgn` and `CloseRgn`
  use Leopard's QuickDraw recorder; if it reports an empty region after
  drawing, recordings made exclusively from `FrameRect` use the exclusive-or
  of the framed rectangles. Nested outlines preserve holes, disjoint outlines
  remain separate, and repeated outlines cancel. Recordings involving other
  primitives still fall back to approximate draw bounds.
  `OpenPoly` and `ClosePoly` record `LineTo` points in a
  guest polygon handle; `FramePoly` and `PaintPoly` draw the recorded outline or
  fill. Other polygon operations and patterned rendering are unsupported.
  fill operations accept an explicit 8-byte monochrome pattern.
  `SetRect`, `OffsetRect` and `InsetRect` operate on guest rectangles, including
  callable traps; coordinates outside the signed 16-bit range are rejected.
  `EmptyRect` tests signed bounds, including zero or reversed dimensions.
  `NewRgn`, `DisposeRgn`, `CopyRgn`, `SetEmptyRgn`, `SetRectRgn`, `RectRgn`,
  `SectRgn`, `UnionRgn`, `DiffRgn`, `XorRgn`, `OffsetRgn`, `EqualRgn`,
  `PtInRgn`, `RectInRgn` and `EmptyRgn` manage and query 68k region handles.
  Region queries and `EmptyRect` return Pascal Booleans in the first byte of
  the word-aligned return slot.
  Complex regions are validated and converted to normalized bands for set
  operations and hit-testing; offsets outside the signed coordinate range or
  colliding with a complex-region sentinel are rejected. Owned handles grow
  without changing the master pointer. Locked
  handles cannot grow, and other handles cannot be resized. Leopard's PPC
  region representation differs from the 68k format, so those bytes are not
  passed to it directly. `ClipRect`, `SetClip` and `GetClip` manage clipping regions
  for managed color and gray ports. Drawing and `CopyBits` intersect the clipping and
  visible regions with the screen. Lines and shapes rebuild that intersection
  as a Leopard region, temporarily install it on the GWorld, and synchronize
  the screen after drawing. `CopyBits` clips its readback instead, preserving
  Leopard's scaling behavior, then synchronizes the resulting screen back to
  the GWorld. For a different managed color-port destination, it uses that
  port's bounds and the explicit mask instead of the current port's clip, and
  restores the current surface afterward.
  `PortSize` changes only the lower-right corner of the current
  port rectangle, using 16-bit coordinate arithmetic; it does not resize the
  bitmap, window, visible region or clipping region. Drawing intersects that
  rectangle with the bitmap bounds and both regions, including for the
  monochrome Window Manager port and offscreen color worlds. Empty or inverted
  rectangles produce an empty drawing clip. Coordinate conversion and surface
  synchronization continue to use the bitmap origin, not the port rectangle.
  `DrawDialog`, `UpdateDialog` and `ModalDialog` dispatch through the integrated
  native dialog presenter, not the desktop QuickDraw renderer. A missing
  presenter is diagnosed with the required integration setting; it is not
  equivalent to a canceled dialog. The desktop path has no standard-control
  renderer or modal hit tracking and must not synthesize a default item hit.
  Visibility-region changes refresh the native context clip without discarding
  the guest clip or an active update-region clip. `SetCPixel` respects the
  clip; `GetCPixel` reads the pixel regardless of
  clipping, as on Leopard.
  Managed screen-backed color ports support `SetOrigin`, `LocalToGlobal` and
  `GlobalToLocal`. Origin changes shift the port rectangle, PixMap bounds and
  visible region without moving the clip or pen. A port rectangle may differ
  from its full-screen PixMap; coordinate conversion and framebuffer indexing
  use the PixMap origin. Point conversion selects the bounds offset from the
  allocation layout: the guest 32-bit prefix for GWorld PixMaps and the host
  layout for window PixMaps. When a host-layout color port has matching,
  nonzero PixMap bounds and port rectangle, the rectangle supplies the window
  origin. The selected Leopard GWorld follows that origin.
  `CopyBits` supports 1-bit bitmaps, indexed 1-, 2-, 4- and 8-bit PixMaps,
  direct RGB555 and xRGB PixMaps, Boolean transfer modes and
  region masks,
  and the full-screen color port. It marshals the source and the screen to
  Leopard, which performs scaling; copying the source first preserves
  overlapping screen copies. Empty source or destination rectangles are no-ops.
  Indexed PixMaps using the screen color table use
  neutral foreground and background colors to preserve indices; other color
  tables are marshalled into a separate Leopard handle. Equal guest table
  seeds retain index-preserving copies even when RGB entries differ; their
  bridge seeds match the selected destination table. Different guest seeds
  invalidate the source table for palette translation. Other
  transfer modes stop explicitly.
  `InitWindows` and `InitPalettes` initialize the application palette from
  application `pltt` ID 0, or a white-and-black fallback when absent.
  `GetNewCWindow` creates an independent palette from the matching `pltt`
  resource or the current application default. `GetNewPalette` copies a
  resource; `NewPalette`, `SetPalette` and `GetPalette` support explicit
  associations. `SetPalette` reads the Boolean from the first byte of its
  Pascal argument slot and ignores padding; false requests foreground updates,
  while true requests all updates. `NSetPalette` update masks are preserved.
  When palette activation changes the display color table, visible windows
  requesting foreground or background updates invalidate their content; an
  unchanged table does not cause a redraw. `CTab2Palette` resizes the
  destination handle and copies color, usage and tolerance entries from a
  validated color table. Palette
  activation allocates colors on the single indexed display; animation updates
  reserved entries through Leopard's `SetEntries`. Entry and usage access,
  palette-to-table conversion, copying and resizing are also supported.
  `GetCTable` first searches application `clut` resources, then asks Leopard
  for its built-in color and grayscale tables. Each successful call returns
  an independent writable handle, released by `DisposeCTable`; missing IDs
  return nil. Table headers, entry counts and resource handles are checked
  before copying. The temporary Leopard table is disposed after marshaling.
  `PaletteDispatch` selector `0x0a14` (`HasDepth`) queries the modeled main
  display with `gdDevType` and a color/monochrome flag. It returns mode ID
  `0x83` for 8-bit color and zero for unavailable depths or monochrome.
  Its Pascal ABI consumes ten argument bytes and writes a two-byte result;
  direct traps and callable trap stubs use the same path. Invalid devices,
  stacks and unsupported flag selectors stop explicitly.
  This is incomplete: animated or explicit indexed foreground and background
  drawing stops explicitly because Leopard's RGB drawing can choose a different
  duplicate-color index. Palette update flags are stored but do not yet drive
  window updates; color restoration and allocation need further work. System
  palette resources and several PaletteDispatch operations are unavailable.
  These operations require a full-screen color
  port. Directly modified device layouts and color
  tables stop explicitly rather than diverging from the PowerPC world. The previous
  PowerPC world is restored and the temporary world is disposed on exit.
  With `COCAINE_CLASSIC_PRESENT=1`, the bootstrap also loads Leopard
  CoreGraphics and presents the entire session-sized indexed screen. The shared
  viewer applies the same Actual Size, Integer Scale and Fit policies and mouse
  mapping as it does for ordinary Leopard apps. It polls
  68k pixel memory and the palette, converts changed frames to RGB and flushes
  them through the guest window server. Unchanged-screen checks also respect
  the 50 ms presentation interval rather than rescanning the entire screen at
  every emulation safe point. Mouse and keyboard events are forwarded
  through Leopard's Event Manager. Custom cursor shapes, full window
  compositing and window-event routing remain incomplete. General
  drawing and font rendering remain incomplete.
  `COCAINE_CLASSIC_INTEGRATED=1` instead uses the in-process AppKit frontend
  in `src/kernel/classic_integrated.mm`. The runtime publishes window and menu
  snapshots, indexed screen pixels and the palette through
  `ClassicIntegratedPresentation`; Leopard still performs bridged QuickDraw
  drawing. Repeated guest mouse, keyboard and event queries share a native
  event-loop pump at most once per millisecond; queued guest events remain
  immediately available. Window synchronization forces a pump so native
  geometry, focus and drawing transitions are processed before it returns.
  The game's application menu contains Resolution and Integer
  Scaling (1x-5x) submenus and a separate Fit option. Resolution offers guest
  display sizes (with restart confirmation) or view-only sizes, which
  proportionally scale the guest desktop without changing its resolution.
  Numbered scales select exact Mac points per guest pixel, even when the
  scaled guest desktop exceeds the host screen; Fit scales that desktop
  to the available screen area. Switching presentation sizes updates native
  window frames and resize limits without changing guest bounds or mouse
  coordinates. An Interpolation submenu chooses Nearest Neighbor (the default),
  Bilinear, Bicubic (Catmull-Rom), Mitchell-Netravali, Cubic B-Spline or Lanczos.
  Event-driven MTKViews render the current frame directly into their Metal
  drawable using a shared Core Image context, initialized before guest audio
  starts. Display-synchronized presentation is disabled so drawable recycling
  does not hold the emulation thread behind a refresh and miss sound refills;
  the two-drawable limit stays unchanged. MetalKit handles native redraw and
  backing-scale changes without
  running a separate continuous render loop.
  Commands are submitted without waiting for GPU completion or reading the
  enlarged image back to CPU memory. There is no background previous-frame
  renderer or extra frame queue. Lazy NSCIImageRep context creation and even
  persistent-context CGImage readback can stall the emulation thread long
  enough to starve short sound-buffer refills; the software-renderer option
  does not reliably eliminate Metal waits on current macOS.
  Unlike AppKit's unspecified quality levels, the named smooth filters use
  explicit Core Image sampling: linear sampling for bilinear,
  `CIBicubicScaleTransform` with B/C values 0/0.5 (Catmull-Rom), 1/3 and 1/3
  (Mitchell-Netravali), or 1/0 (B-Spline), and `CILanczosScaleTransform`.
  Core Image preserves source color profiles and interpolates in linear light.
  The filtered representation is sized for the drawing context's physical
  pixels; its Core Image graph is cached by source image, output size and
  algorithm. Live presentation stays on the GPU without a second AppKit
  interpolation pass. Premultiplied alpha is preserved for transparent drag
  overlays.
  The choice redraws existing guest windows and drag overlays immediately;
  new windows inherit it and menu rebuilds preserve the checkmark. Drawing
  saves and restores the graphics state so interpolation does not affect
  native controls. A confirmed guest resolution change ends the current run;
  the Classic bridge emits `COCAINE_CLASSIC_RESTART=WIDTHxHEIGHT` and returns
  status 75 to Leopard Python before its exit syscall terminates the host.
  Handling this after `Process::run` is too late: guest exit calls `_exit`
  directly. The GUI launcher validates the request and starts a fresh process
  with `COCAINE_DISPLAY` set, keeping its run and stop controls active. It
  saves the selected resolution per app and reuses it on later launches unless
  an explicit `COCAINE_DISPLAY` is inherited. This
  allows the old session and its daemons to terminate normally. Direct
  command-line launches print the requested display for a manual relaunch.
  The launcher's Run tab preconfigures guest resolution, view-only size,
  numbered scaling or Fit, and all six interpolation algorithms. These use
  compact menu-style pickers in one stack, with a separate Fit button beside
  scaling to avoid long inline option lists. `ClassicAppSettings`
  in `gui/Sources/Model.swift` saves four strings (`guestResolution`,
  `viewResolution`, `scale`, `interpolation`) under `classicAppSettings` in
  the `io.github.cocaine.launcher` preferences domain, keyed by the selected
  app's standardized, symlink-resolved path. Native menu actions update the
  same profile and synchronize before guest exit; the GUI reloads it after
  each run, including resolution restarts. Different apps keep separate
  profiles. Old `classicDisplayResolutions` and global `classicPixelScale`
  values migrate on first save; the old resolution dictionary remains updated.
  Automatic guest resolution clears the saved override. Guest resolution also
  applies to the Classic desktop viewer; the other controls require integrated
  windows. The GUI supplies `COCAINE_DISPLAY`, `COCAINE_VIEWER_SCALE`,
  `COCAINE_CLASSIC_VIEW_SIZE` and `COCAINE_CLASSIC_INTERPOLATION` at launch,
  preserving explicitly inherited environment values. `view` scaling requires
  a supported view size; invalid startup options fail before presentation.
  The host process uses the guest's Launch Services display name and
  Dock icon, restoring both on teardown. Before `NSApplication` initializes,
  the presenter registers the original guest file or app bundle as
  `LSBundlePath`, so the Dock's Show in Finder selects the guest. The process
  still runs the original cocaine executable and keeps its library paths.
  If the guest path is unavailable, registration falls back to a temporary
  guest-named `.app`, removed on teardown.
  The icon is selected using
  the Classic application's `BNDL` and `FREF` resources, with Finder's file
  icon as fallback.
  Classic indexed and monochrome icon resources use their system palettes and
  masks; supported modern `icns` representations are decoded by AppKit.
  Standard title-less dialog styles (`WIND` procIDs 1-3) use
  borderless, non-movable host windows at their guest bounds; document styles
  remain titled. Dialog Manager windows retain a black outline outside their
  content, using a separate frame view so their pixels, native controls and
  mouse coordinates are not inset or scaled to make room for the border.
  Native-to-guest geometry conversion removes this presentation-only border.
  Windows remain independent: the bridge does not infer owners, translate
  display-relative palettes into documents, clip them to document content or
  move them along with another window. With a visible titled document, titleless
  application windows are auxiliary host windows that cannot become key or
  main, but accept the first mouse click and preserve drag coordinates outside
  their bounds. Dialog Manager windows remain key-capable, as do standalone
  titleless applications without a document. Showing auxiliary windows orders
  them without changing focus; when multiple normal windows first appear,
  focus goes to the first eligible window in guest front-to-back order.
  Native resize and zoom controls follow the standard Classic window style:
  no-grow documents and dialog styles do not acquire a host resize handle.
  Each window retains its own displayed content and refreshes
  only guest-visible pixels, preserving contents behind overlapping windows.
  Uninvalidated content is compared and copied by row rather than pixel by
  pixel, keeping periodic window snapshots from consuming audio refill time.
  Resizing preserves the overlapping backing area, and invalid framebuffer
  regions do not overwrite retained content before guest repainting.
  `MoveWindow` copies existing visible mono/indexed pixels overlap-safely,
  repaints exposed areas and invalidates newly visible content, so an app need
  not repaint every static pixel merely because its window moved. Active
  QuickDraw origins remain consistent for subsequent port-local drawing.
  Moving, resizing or disposing an invisible window uncovers nothing and
  must not invalidate another window's content.
  Exposure painting temporarily selects the Window Manager screen port/device
  and restores the application's selected port, device and QuickDraw surface,
  including an active offscreen GWorld. A null application GrafPort is
  preserved without validating it as a drawable port.
  New windows use content-local coordinates, with local (0,0) at the content's
  global top-left. Update checking draws a visible window's `SetWindowPic`
  picture through the shared `DrawPicture` helper instead of returning an
  update event, restoring the application's port and device afterwards.
  Exposure repainting can change the preserved-content list, so movement
  looks up its saved entry again after repainting rather than retaining an
  invalidated iterator.
  The guest desktop and menu strip are not presented as another host window.
  Integrated startup disables both the desktop viewer and the Leopard desktop
  presentation path, even when `COCAINE_CLASSIC_PRESENT=1` is inherited.
  Otherwise the unseen desktop still converts and publishes framebuffer images
  alongside the native windows, competing with guest execution and sound refills.
  A visible non-dialog window covering the guest display switches integrated
  68k presentation to a screen-fitted mode. A black, noninteractive host window
  covers the remaining screen; all guest windows use the same aspect-preserving
  transform, and the covering window has no host title bar. The live menu-bar
  height determines whether the host menu bar remains visible. The Dock is
  hidden during this presentation. On exit, hiding or minimizing the covering
  window, normal windowed geometry, saved scale and host presentation options
  return. Host geometry callbacks are suppressed during presentation changes
  so they do not move or resize guest windows. Changes in the host screen area
  also recompute the presentation without changing guest geometry.
  In the separate desktop viewer, the 68k runtime publishes the same
  display-coverage state through session control. The viewer temporarily
  becomes borderless and fits the composed guest framebuffer to the host
  screen, with black bars as needed. Its guest menu bar stays in that
  framebuffer; host presentation options, window frame, style and the selected
  windowed scale return when the covering window goes away.
  Rows of a window lying under the guest menu bar (the live `MBarHeight`,
  low memory `0xBAA`) are published as the window's `hidden_top` and left out
  of its native frame and image, so a full-screen window shows no blank band;
  mouse positions map back to guest rows below the bar, and a host move of the
  shown part moves the whole guest window by the same amount, hidden rows
  included. Guest-local coordinates are unchanged. Each synchronization also
  restores the guest's window order when the host has raised a window (by a
  click, show or move), reordering windows relative to one another without
  activating them or making them key; minimized windows are skipped, and a
  guest `SelectWindow` changes the order normally.
  Window visible regions are clipped to the guest's `GrayRgn` (low memory
  `0x9EE`), not a fixed band below a 20-row bar: an application that hides the
  menu bar (`MBarHeight` 0 and a full-screen `GrayRgn`) owns the top rows, and
  `DrawMenuBar` then updates menu title positions without drawing over them.
  Moving, resizing, hiding or disposing a window exposes only the part of it
  that was visible (its old visible region in global coordinates), so windows
  in front of it get no update and keep separately drawn content.
  Native menus mirror standard guest labels, enabled state, check marks and
  shortcuts. The host process's Launch Services display name is set to the
  launched application file or bundle name, which supplies the macOS
  application-menu label. This uses private Launch Services entry points;
  failures are logged and leave the original name in place. Guest menu labels
  and selection IDs remain unchanged. Selections return through the existing
  guest event and `MenuSelect` path. AppKit selects after button-up, so the
  bridge clears any retained content-view button-down state and
  queues a synthetic button-down first at guest menu-bar row zero, ahead of any pending
  physical mouse-up. This lets `FindWindow` report `inMenuBar` regardless of
  the preceding content mouse position; the saved native command supplies the
  `MenuSelect` result. Native mouse coordinates are translated back to guest
  coordinates, and keyboard events retain Classic keycodes and modifiers.
  The frontend initializes a regular AppKit application and key/main windows,
  and services its run loop so the native menu bar is available.
  During native menu tracking, a guarded timer services cooperative VBL/audio
  work without rebuilding the open menu. Its stored callback owns both its
  memory bridge and its reentrancy flag; the timer outlives the block that
  installs it. Normal event synchronization does not run the tracking timer.
  Native move and resize requests are coalesced and routed through the same
  core operations as `MoveWindow` and `SizeWindow`, preserving local port
  coordinates and application clipping while updating global bounds and
  invalidating resized content. Guest-driven native geometry changes suppress
  delegate feedback. Requests wait until active window updates and region
  recording finish. A newly created native window receives its mapped guest
  frame immediately, even if its guest bounds never change afterwards.
  Host geometry is constrained to the modeled single
  guest display; resizing changes guest bounds rather than scaling artwork.
  A native close-box click queues a guest mouse-down, identified by `FindWindow`
  as `inGoAway`; `TrackGoAway` reports the completed native click. The guest
  decides whether to hide or dispose the window. Guest-driven disposal or
  hiding does not create another close event.
  Ordinary synchronization and window ordering preserve host minimization;
  guest visibility alone must not repeatedly restore or front a minimized
  native window.
  The launcher exposes this experimental mode as a default-off Run switch;
  disabling it restores the desktop viewer. Ordinary Leopard apps remain on
  the desktop-viewer path, and guest filesystem isolation is unchanged.
  The bootstrap strips Python environment variables and disables bytecode writes.
  The same bootstrap loads CarbonCore for synchronous `GetVol` and `HGetVol`.
  The bridge resolves the application's parent through guest filesystem calls,
  sets it as the default using `HSetVol`, and marshals the volume name and
  reference numbers from `PBHGetVolSync` into validated 68k parameter blocks.
  `PBGetFCBInfo` supports the virtual application resource fork by opening its
  real fork read-only in Leopard, querying its control block and closing it.
  The bridge checks the file identity and translates the virtual reference.
  Other File Manager traps go to Leopard through
  `ClassicFileSystem::call_file_manager`, which copies each argument into a
  reusable mapped transfer region, patches pointers between them, calls the
  named CarbonCore routine with `call_guest_args_checked` and copies outputs
  back. The 68k runtime (`forward_file_block`) copies a parameter block,
  clears its queue header and completion fields, replaces the name, new-name,
  FSSpec and buffer pointers with linked copies, zeroes `ioDirID` for non-H
  calls (except `GetFileInfo`'s file number) and restores those fields after
  the call. Leopard's refnums overlap the resource maps', so each Leopard open
  gets a 68k refnum from 0x2000 up (`open_files`); unknown refnums return
  `rfNumErr` without calling Leopard, and files still open at exit are closed.
  The trap's HFS and async bits come from D1 when the call arrives through a
  trap stub. Async calls run synchronously, then queue their completion
  routine, which the dispatch loop calls between instructions like a VBL task
  with A0 = the block, saving all registers and returning through 0x2208.
  `HighLevelFSDispatch` (0xAA52, selector in D0, 1 = `FSMakeFSSpec` to 15 =
  `FSpExchangeFiles`) pops Pascal arguments; `FSpOpenResFile` uses the
  runtime's own resource maps through `open_resource_fork_spec`, and
  `FSpCreateResFile` stores `ResError` in 0xA60. `FindFolder` is 0xA823 with
  D0 = 0. classic68k.cpp is built without RTTI, so `ClassicFileSystem`'s
  non-pure virtuals are defined inline in the header.
  68k Standard File (0xA9EA selectors 1, 2, 5 and 6) presents macOS open
  and save panels in both presentation modes. In integrated mode, if the guest
  removes its last visible windows before opening a panel, the presenter
  retains non-interactive snapshots of those windows while the guest transitions
  to the panel, and removes them when the panel closes, new windows appear, or
  the guest waits for input. Existing visible or minimized windows are not
  replaced. The selected host folder is checked against guest
  path redirection and system-root write protection, then resolved through
  Leopard `FSPathMakeRef` and `FSGetCatalogInfo`.
  The runtime rechecks the selected file with `PBGetCatInfoSync` and returns
  either an FSSpec or a session-local working-directory reference. The native
  save panel confirms replacements. File types and nested 68k filter
  callbacks are checked after selection; unsupported callback traps fail
  explicitly. Custom selectors and dialog hooks are not implemented.
  Leopard does not export the old working-directory routines. The 68k runtime
  implements `PBOpenWD`, `PBCloseWD` and `PBGetWDInfo` per runtime, resolving
  directories with Leopard's `FSMakeFSSpec` and `PBGetCatInfoSync`. References
  are reused for the same volume, directory and user identifier, and root
  directories return the volume reference. Each new reference is checked
  against mounted Leopard volumes. File parameter blocks, FSSpec calls,
  resource-file specifications and `FindFolder` translate those references
  before calling Leopard; explicit directory IDs override them except in
  `HSetVol`. Volume-info calls return the real volume reference and obtain
  a working directory's valence from its catalog entry. `SetVol` and
  `HSetVol` update Leopard's default directory, and
  `GetVol` and `HGetVol` retain their different working-directory results.
  `_Eject` (`PBEject`, including the `Eject` interface's parameter-block
  trap) resolves the volume through `PBHGetVInfoSync` but never forwards an
  eject or unmount to the host. A resolved host-backed volume returns
  `fBsyErr`; lookup errors are returned unchanged, and a bridge failure
  returns `ioErr`. Async calls still run their completion routine.
  The synthetic `classic-working-directory` test uses real Leopard catalog
  and fork operations in both translated and interpreted modes.
  Paths go through the normal guest path translation, including home privacy.
  `InitFonts` initializes font-related low-memory defaults and an empty
  width-cache handle after `InitGraf`; repeated calls reuse the cache. The
  cache and Window Manager port allocate from the heap's free blocks as well
  as its unused tail, including after `ResrvMem` moves handles upward. It
  warns that no system font is loaded, and font lookup and rendering are not
  implemented without the bridge; the bridge-backed font path is described
  below.
  `InitWindows` builds a monochrome Window Manager port and rectangular
  desktop and clipping regions in guest memory, and paints an approximate
  desktop into the offscreen framebuffer. It preserves the current port and
  reuses the initialized state on repeated calls. Modified screen bitmaps
  are rejected; without the bridge `FrontWindow` supports only an empty window
  list. Without the bridge, window creation and monochrome screen presentation
  remain unsupported.
  `GetNewCWindow` looks up and validates the current application `WIND`
  handle, including guest edits; a missing resource returns nil. `NewCWindow`
  and `NewWindow` (0xA913) copy direct bounds and Pascal title before allocations
  and do not apply resource auto-positioning. `NewWindow` and `GetNewWindow`
  approximate monochrome windows with the color-window path, not a real
  monochrome GrafPort/WindowRecord; code inspecting that layout may fail.
  Window records are 156 bytes; caller storage can be in the A5 world, an
  allocated pointer block, or the live stack, subject to range and overlap
  checks. Nil storage is allocated by the manager. The behind argument places
  a window at the front (-1), back (nil), or immediately behind a managed
  window. `CloseWindow` releases the window's structures but not its record;
  `DisposeWindow` also frees a separately allocated pointer. Creation during
  an update and invalid storage or insertion points stop explicitly.
  The decoder preserves signed bounds, procedure ID, flags, refCon and
  Pascal title. The guest window record exposes visible and go-away flags,
  nextWindow and refCon at their Classic offsets, plus separate structure and
  content region handles in global coordinates. Both currently approximate the
  content rectangle and are updated on moves and resizes; window-definition
  borders and title bars are not modeled. `GetWRefCon` and
  `SetWRefCon` access that same guest field. `NewWindow` and `NewCWindow`
  are also available as callable traps; the resource-based traps are not.
  `PaintBehind` starts at the specified managed window, including a hidden
  starting window's list position, and adds visible damaged content to the
  update regions of it and the windows behind it. It preserves content pixels,
  as required by its temporary clearing of `PaintWhite`, and clips away windows
  in front. A nil starting window paints only the desktop. Desktop painting
  excludes all visible window structures and respects complex gray and visible regions and the
  monochrome desktop pattern. Its manager-owned regions can grow, and it
  copies affected pixels to the 8-bit screen through Leopard.   Window decorations,
  desktop hooks and color desktop patterns are unsupported.
  `PaintOne` shares that damage and pixel-copy path, but paints only the specified
  window or, for a nil window, the desktop. It preserves `SaveUpdate` and
  `PaintWhite`: the former's Boolean byte controls update accumulation, while
  the latter's word controls window-content erasure, not desktop painting.
  It leaves the Window Manager port current and sets its clip region even for
  empty damage. Damaged window frames are rejected.
  For legacy application compatibility, `PaintOne` and `PaintBehind` can read
  a region immediately after `DisposeRgn` while its backing bytes remain free.
  Disposal keeps only the region's allocation metadata, not a live handle.
  Painting decodes the unreclaimed bytes and emits a compatibility warning;
  it does not substitute empty damage. Handle reuse removes this metadata,
  and heap compaction/recovery clears it conservatively before allocations.
  Normal region operations, handle-size queries and repeated disposal still
  reject disposed handles. This tolerance is not a documented Classic API guarantee.
  Both direct and callable `PaintOne` consume the two Pascal long arguments.
  `CalcVisBehind` recalculates the visible region of the single managed window
  from its content region and the gray region, translated to the port's origin.
  It rejects visibility recalculation during `BeginUpdate`; multiple-window
  occlusion is unsupported.
  Menu bars load application `MBAR` and standard `MENU` resources into separate
  guest-visible lists; `NewMenu` creates an initially empty menu, and
  `AppendMenu` adds items using the classic text metacharacters. `DisposeMenu`
  releases menus after removal from the current list. `GetMenu`, `InsertMenu`,
  `DeleteMenu` and `SetMenuBar` manipulate lists, and lookups use menu IDs.
  `DrawMenuBar` renders approximate
  host-font titles into both monochrome and palette-indexed screen buffers.
  `EnableItem`, `DisableItem`, `CheckItem`, `CountMItems` and `GetItem` operate
  on the guest menu records; `MenuKey` matches enabled command keys.
  `CheckItem` reads its Pascal Boolean from the first byte of the aligned
  stack slot, ignoring padding, so both checking and unchecking update the mark.
  With display presentation, `MenuSelect` tracks mouse motion and release,
  draws a temporary menu, switches between menu titles and restores the screen.
  `HiliteMenu` controls the selected title. Hierarchical menus use submenu IDs;
  integrated presentation and desktop tracking support nesting. Menu colors,
  custom definitions and scrolling are unsupported.
  `AppendResMenu` loads and appends alphabetically sorted named resources from
  open maps, excluding names beginning with `.` or `%` and preserving literal
  menu characters. Font types and desk-accessory execution remain unsupported;
  an empty desk-accessory list reports the missing system accessories. TextEdit
  and dialog initialization allocate an empty scrap handle and fixed-capacity
  parameter-string handles.
  `ParamText` copies Pascal strings into those handles; null arguments leave
  existing strings unchanged. Monostyled TextEdit supports basic editing,
  selection including mouse dragging and double-click word selection, scrolling,
  private scrap, wrapping, and drawing with a blinking caret. Double-click word
  boundaries approximate MacRoman; completed mouse motion cannot be reconstructed.
  The typed Scrap Manager supports explicit transfer to and from the
  TextEdit scrap. Integrated presentation shares MacRoman text with the host
  clipboard and other typed records with this bridge; unsupported host formats,
  clipboard races and unrepresentable text return errors. Nonintegrated mode
  requires explicit process-local opt-in, and `UnloadScrap` returns an error.
  `TEStyleNew` creates a styled TextEdit model and `TEDispatch` selector 7
  (`TEStyleInsert`) validates and retains style scraps, adjusting run offsets
  across replacements. Styled display and scrolling reconstruct the text in
  Leopard's own TextEdit using `TEStyleNew`, `TEStyleInsert`, `TESetAlignment`,
  `TEUpdate` and `TEDispose`, preserving font, size, face and RGB color changes.
  TextEdit redraws use the guest port's pen and background patterns. In
  particular, the erase step must not install a solid foreground background
  pattern: subsequent styled drawing would fill blank space with the last
  text run's foreground color.
  The shadow TERec keeps the monostyled layout fields for existing manager
  bookkeeping; direct styled-record access, general styled interaction,
  style-scrap clipboard transfer and hooks remain unsupported. Other
  `TEDispatch` selectors stop explicitly.
  Native EditText fields keep a white background without AppKit's
  inset bezel, with black text and a small system font scaled with the guest
  view. This leaves even an 11-by-15 Classic single-character rectangle usable
  both before and during editing without expanding its guest bounds.
  Host-created push buttons use AppKit views with explicit
  mouse-press feedback. For guest-drawn dialog controls on the IOSurface,
  press feedback and Classic control tracking remain unverified.
  68k `NewControl` (0xA954) creates a 296-byte guest control handle for
  standard button, checkbox, radio and scrollbar procedure IDs, links it into
  its managed window, and preserves its bounds, Pascal title, visibility,
  value range and refCon. Existing control value, title and hilite traps accept
  these handles. `DisposeControl`, `KillControls`, and closing the owner
  release standalone controls; manager-owned control handles are pinned and
  cannot be disposed, emptied or resized directly. Dialog item controls keep
  their existing Dialog Manager ownership. Standalone control creation records
  state only: drawing, input tracking and custom control definitions are not
  implemented, including for controls initially marked visible. Control
  definition/data handles are not populated, reversed value ranges are
  rejected, and an unavailable custom heap zone returns a nil handle with
  `MemError` set.
  Cursor initialization copies the arrow into low memory and resets the cursor
  level. `HideCursor` and `ShowCursor` maintain the nested visibility level and
  signal the viewer through the session control word, or update the native
  integrated windows' cursor rectangles. Windowed presentation applies the
  cursor over guest content; fullscreen also applies it over black margins.
  The native backdrop tracks cursor entry even though it cannot become key,
  and updates a stationary cursor when guest visibility or shape changes. The
  low-latency pacing bit is independent.
  Unsupported text and sound callbacks stop explicitly; general dialogs remain
  incomplete. Integrated monochrome cursors approximate inverse pixels as black.
  `EventAvail` peeks at matching low-level guest queue entries and `GetNextEvent`
  removes them; both validate up to 4096 entries. With presentation enabled,
  they also query Leopard's Event Manager for mouse-down/up, key-down/up and
  auto-key events, translating event timestamps to the 68k tick clock. Null
  events return Leopard's current mouse location and modifiers, and update
  the 68k low-memory mouse location when polled. `Button` and `GetKeys` query
  Leopard's current state; `GetMouse` supports screen-backed color and window
  manager ports and applies the color PixMap origin. These state queries require
  presentation. Integrated mouse modifiers use Classic's active-low button bit:
  clear while pressed, set while released. Integrated `GetKeys` pumps host input
  without consuming guest key events and returns the Classic byte layout, with
  keycode `k` in bit `k % 8` of byte `k / 8` (least-significant bit first).
  Integrated key events translate the host Delete key to Classic backspace
  (`0x08`) and forward Delete to `0x7f`. Generated activation events take
  priority over guest and Leopard input; unobserved front-window changes are
  coalesced approximately. Guest queue entries, including update and activate
  records, take priority over Leopard events; their message fields are copied unchanged.
  The register-based OS traps `OSEventAvail` and `GetOSEvent` use the same
  queue and host input, respectively peeking and consuming, but do not
  synthesize Window Manager updates or activations.
  `WaitNextEvent` consumes matching events through the same path, waiting up to
  the requested tick count or until the mouse leaves its optional global region.
  During the wait it polls input, presents the screen and services guest VBL
  callbacks; no-event returns contain the current null event.
  Event and `Button` Boolean results occupy the first byte of their
  word-aligned Pascal return slot. `Delay` uses the same cooperative waiting
  loop to preserve presentation and VBL/audio servicing. Its raw OS trap
  takes the duration in A0 and returns final ticks in D0; caller glue stores
  D0 through the C/Pascal `finalTicks` pointer in A1.
  Other window-event routing, high-level, desk-accessory and alarm processing
  are missing. `FlushEvents` removes matching low-level guest and presenter
  input up to the stop mask. It treats guest entries as preceding presenter
  entries, so their combined ordering is approximate.
  `SwapMMUMode` exchanges the low-memory mode byte with D0; 24-bit mode masks
  CPU data addresses, but tagged pointers passed directly to traps and tagged
  instruction addresses are not fully supported. Sampled `SndNewChannel`
  channels queue PCM buffer, wait, volume and callback commands; Core Audio
  mixes independent channel playbacks. `initNoInterp` disables interpolation.
  Queued direct 68k callbacks run on the 68k thread after earlier audio completes;
  `SndChannelStatus` reports channel activity and sample times.
  `SndPlayDoubleBuffer` streams two uncompressed PCM buffers through the shared
  host mixer and dispatches direct 68k refill callbacks on the emulation thread
  with the modeled interrupt level raised, restoring the interrupted state afterward.
  The shared double-buffer mixer retains its fractional source position when a
  refill is unavailable, including between render callbacks with no missed output.
  Late refills do not restart the resampling phase or lose high-rate overshoot.
  Streaming interpolation uses the preceding source frame, not a future buffer
  that may not have arrived yet. Otherwise a just-in-time refill can change an
  already-played boundary sample without incrementing the underrun counter.
  The filter has one source frame of history (about 45 microseconds at 22 kHz),
  drained at the final buffer; exact 44.1 kHz playback remains a direct pass-through.
  This does not queue additional sound buffers or smooth over missing audio.
  Due refills run before periodic integrated-window synchronization; geometry,
  periodic presentation and synchronization wait until a doubleback returns, so
  host window work does not interrupt the refill. Long host operations begun before
  a refill becomes due can still delay it.
  `SndDoImmediate` supports quiet, flush, volume and buffer commands.
  `bufferCmd` plays the full sample once, including headers containing instrument
  loop points; those points belong to frequency-command playback, not buffer playback.
  `Gestalt('snd ')` reports stereo mixing, multiple channels and 16-bit output
  when the host PCM callback is installed, and double-buffer support only when
  its output callback is installed. Sound tracing reports channel creation,
  failed commands and decoded PCM frame counts, rates and peaks.
  Double-buffer tracing reports the first two submissions and the first
  non-silent buffer, so a silent music driver can be distinguished from
  one producing source PCM; it does not measure final audible output.
  `COCAINE_CLASSIC_SOUND_TIMING` also reports 68k double-buffer underruns and
  host render timing every 64 completions and when playback stops.
  `underrun_edge_peak` measures transitions into and out of underrun silence,
  distinguishing silent startup starvation from non-silent dropouts.
  Compressed samples, instrument sample loops, most commands and busy non-quiet disposal
  remain unsupported.
  It stops on unsupported traps; `--max-insns` can limit execution.
  It does not call Classix's PPC-oriented APIs.
  Synthetic tests cover segment calls, traps, bounds, and the launch path.
- **The translator.** PowerPC code doesn't normally go through the
  interpreter: it is translated to ARM64, a block at a time, the first time
  it runs (`src/cpu/ppc/ppc_jit.cpp`). A block is a straight run of guest
  instructions, each turned into a few host ones. The nineteen busiest
  guest registers (r0 to r12, r27 to r31 and the condition register) live
  in host registers while translated code runs, and are put back in the
  CPU state on every way out, so the rest of cocaine never sees the
  difference. Blocks jump straight to each other once both exist; a
  return or a call through a pointer finds its block in a table without
  leaving translated code. AltiVec's common instructions (the float
  arithmetic, permutes, merges, splats, loads and stores, conversions,
  compares and the even and odd multiplies that Leopard's drawing lives on) become NEON: a vector register
  is kept byte-reversed, so loaded whole its elements are in reverse order,
  each in host byte order, and element-wise work is the same instruction;
  only what cares where an element sits is renumbered (`vperm` is a `TBL`
  over {b, a} with index `~c & 31`, `lvx` a load and a 16-byte reverse).
  Vector float ops check the FPSCR rounds to nearest, since AltiVec always
  does, and leave the rare other case to the interpreter. The saturating
  adds, subtracts and packs and `vmhaddshs`/`vmhraddshs`/`vmladduhm` (DV and other
  video decoders) are NEON too (`SQADD`/`UQADD`..., the multiply-high ones
  widened to words); each compares its result with the wrapped one to set
  VSCR's SAT bit as the interpreter does (a pack instead widens its result
  back and compares with the source: -256 packed unsigned wraps to the
  same 0 it saturates to). The indexed float update forms
  (`lfsux`, `lfdux`, `stfsux`, `stfdux`), which QuickTime's sample-rate
  converter loops on, are translated: left to the interpreter they kept
  the audio thread busy full time playing DV (48 kHz) movies, and the
  movie clock, which follows the audio, made the video stutter. iMovie HD's
  DV work (thumbnails, preview, export) added `vmsumshm`/`vmsumuhm`
  (`SMULL`/`UMULL` then `ADDP`: a word's two halves are neighbours in host
  order too), `vsro`/`vslo` (a one-register `TBL` over host indexes j ± n;
  indexes past 15 give the zeros shifted in), `vsl`/`vsr` (a guest vector
  read big-endian is the same 128-bit number as its host copy read
  little-endian: each doubleword shifted, plus the other shifted by
  64 - n), the arithmetic shifts, min/max, averages (`URHADD`/`SRHADD`),
  signed unpacks, unsigned compares, and the element stores
  `stvebx`/`stvehx`/`stvewx` (the element at guest offset k is at host
  offset 16 - size - k); before, those went to the interpreter about a
  hundred million times in a minute and a half. `lfs` of an infinity or
  NaN is widened bit by bit in place rather than by the interpreter. Exporting
  a movie showed a different set: the encoder's motion search ran `vsum4ubs`
  through the interpreter about 34 million times a second, with `vsumsws`,
  `vmsummbm`/`vmsumubm`, `vaddcuw`, `vrlw` and the element loads behind it.
  Those are translated too: the sums with pairwise widening adds
  (`UADDLP`/`SADDLP`) and a saturating add, SAT set where the wrapped sum
  differs; `vmsumubm` is one `UDOT`; the rotates are two `USHL`s, the
  right one by n - width. Every other AltiVec instruction followed, since
  any one left to the interpreter costs about fifty times a translated
  one: `mfvscr`/`mtvscr`, `vcmpbfp`, `vmsumuhs`/`vmsumshs` (summed in
  doublewords, then narrowed saturating), the 1-5-5-5 pixel pack and
  unpacks, and `vlogefp`/`vexptefp`. Those two are estimates (the
  architecture promises 1/32), so both the interpreter and the
  translator evaluate the same polynomials (`kVlogCoefficients`,
  `kVexpCoefficients` in ppc.h, fused multiply-adds in the same order),
  within 1.5 ulp of log2 and 1 ulp of exp2; a lane holding a NaN (or for
  log a negative, infinity or denormal) sends the instruction to the
  interpreter. No AltiVec instruction reaches the interpreter now except
  through those rare lanes and the vector float instructions when the
  FPSCR isn't rounding to nearest (the data-stream hints are translated
  as nothing). Floating-point and vector registers live in the PPCState,
  but each block keeps a write-back cache of them in host v7-v31 (the
  entry stub saves d8-d15, the low halves the caller keeps): a
  result goes only to its host register, marked dirty, and is stored when
  the block leaves (`flush()` in `site`, `indirect`, `leave`; `settle()`
  before any call into cocaine), when its slot is taken for another
  register, or before code that uses the PPCState's copy itself
  (`clean()`: element loads and stores, `stfiwx`, `mtfsf`). Pending SAT
  is ORed into v5 and folded into VSCR the same way (and before
  `mfvscr`/`mtvscr`). A rare case's trip to the interpreter stores what
  was dirty at its branch, then reloads the cache on the way back. A
  fault finds the dirty registers from `Block::notes` (where each slot's
  register was dirty, by host code offset) and the fault's NEON state, in
  `ppc_jit_fault`. Instructions read their operands from the cache
  registers and make their results in place (`vsrc`/`vdst`, sources first
  since vd may be one of them; `two()` re-aims an ARM instruction's
  register fields), so `vminub` is one `UMIN`; slots an instruction is
  using are pinned so taking a slot for another register can't evict
  them. `lvx`/`stvx` turn a vector round with one `TBL` against
  `kDescending15`, kept in v6 once a block needs it. Blocks run to 128
  guest instructions, so the cache lasts through the encoder's long
  unrolled loops. The encoder's 16x16 SAD routine went from 44 to 27 ns a
  call; vImage's blur and scaling ran a third faster than with no cache,
  and a scalar float chain like Core Audio's converter 22% (against 6-10%
  for vImage and 1.4 times for the float chain with the earlier
  write-through cache, which stored every result). `COCAINE_JIT_CACHE=0`
  turns the cache off (every read loads, every write stores).
  A block that branches back to its own start is translated a second
  time as a loop (`loop_plan`, `loop_head`, `back_edge`): the registers
  the first translation cached are loaded once before the loop's head,
  those it wrote counted dirty from the start, and the branch back takes
  its length off the countdown and goes round with the cache as it was,
  storing only what the head doesn't count dirty; with the countdown gone
  it stores everything and leaves. A scalar float filter loop like Core
  Audio's ran 35% faster; vImage's hot conversion loop uses about 30
  vector registers and is longer than a block, so it isn't helped.
  `COCAINE_JIT_LOOPS=0` turns this off.
  `COCAINE_JIT_DUMP` writes the ARM code made for a guest range; random
  AltiVec and float sequences, some in counted `bdnz` loops, run
  translated and interpreted and compared, are how this was checked.
  r27 and r28 have x22 and x21 (a branch through a register reads the
  block table's address from `PPCState::jit_table` and makes the code
  address with `adrp`; Python's interpreter ran 3% faster). r13-r26 have
  no host registers (none are left): a block that uses one at least four
  times and never uses some register that has one is translated again
  with the two swapped (`swap_plan`, `Block::swaps`): the first lives in
  the second's host register, swapped back at every way out and around
  every call, and `ppc_jit_fault` undoes it. That measured as neither
  faster nor slower here (L1 loads are cheap); `COCAINE_JIT_SWAPS=0`
  turns it off. Compares make their CR field without XER's summary
  overflow until some thread sets it (`so_seen`: checked in `ppc_run`
  and after each interpreter step; `mtxer` goes to the interpreter
  until then), when every translation is dropped and remade with it:
  that load was a tenth of Python's time. A `bc` straight after its
  compare branches on the host's flags, and so does a `bclr`/`bcctr`
  without a link (its condition is tested before LR is loaded). And when
  that branch is the field's only reader, the compare doesn't make the
  CR field at all (six instructions: `crf`'s `may_skip`, `cr_skip`): the
  field must be set again before anything reads it on both ways out of the
  branch, looking only in the compare's own page (whose change drops the
  block), or meet a call or return first and be one the calling convention
  doesn't keep (cr0, cr5-cr7; not cr1, whose bit 6 compilers set for a
  callee with a variable argument list). Unknown instructions count as
  reads. If the next instruction doesn't take the flags after all, the
  translator stops with an internal error rather than run on. 4-8% of
  Python; `COCAINE_JIT_CR=0` turns it off. A `divw` by 0, or of the most negative
  number by -1, gives what a G4 does (0 or -1 by the dividend's sign) by
  two conditional selects after ARM's divide, where it used to go to the
  interpreter. A `bl` becomes a host `bl` and
  pushes (return address, host code after it) on a 64-entry ring in the
  PPCState; a `blr` to the top entry's address is a host `ret`, which
  the CPU's return predictor gets right (string-heavy Python 9% faster);
  anything else goes through the table. The code after the `bl` only
  goes on to the return address, so a stale entry that matches is still
  right; the cache is emptied before the call, since that code runs
  after the callee. `COCAINE_JIT_RETURNS=0` turns it off. (A first ring
  made Intel code 3-5% slower; the one added on 2026-12-15, with the
  countdown in a register, made it about 3% faster.)
  Counting showed translated PowerPC code starting a block about every 4-5
  host cycles, and one extra taken host branch per block start made Python
  25% slower, so the 2026-12-15 round cut taken branches and per-block work
  (the Python benchmark went from about 6.7 s to 5.4 s). Since then the code
  after a `bl` continues in the same block, where the callee's `ret` lands,
  instead of jumping on to another block; it begins with a nop that becomes
  a jump to a table-lookup stub when the block is dropped, since the ring
  may still point there (`go_on`, `Block::conts`; `COCAINE_JIT_CONTINUE=0`).
  A `bctrl` is a host `blr` that pushes the ring too (`call_indirect`). A
  block starts with `tbnz x24,#63` to an exit stub just before it, then a
  plain `sub`; links for jumps to later guest addresses enter after the
  check, because only backward jumps, calls and jumps through registers can
  form a loop. A conditional branch with nothing to store on the way out
  branches to its jump in the cold code when taken and falls through when
  not; linking re-aims the `b.cond`/`cbz` at the target itself when it is
  within a megabyte (`taken_branch`, `Site::cond`; `COCAINE_JIT_LAYOUT=0`).
  The architecture only promises that B, BL and NOP can be rewritten while
  another core runs them; this is one aligned word write and a cache flush,
  as LuaJIT does, and the Intel translator does the same
  (`COCAINE_JIT_CONDSITES=0`). A compare's branch may come up to 8
  instructions later, past instructions whose translations leave flags and
  CR alone (`flag_safe`); `ppc_jit_fault` rebuilds a field left unmade from
  the host flags (`Block::flag_notes`). The CR and carry look-ahead may read
  other pages the host can read, and the block is then also dropped when
  those change (`may_look`, `Block::pages`). XER's carry is made only when
  something may read it before it is set again or a call or return comes
  (`ca_dead`; `COCAINE_JIT_CARRY=0`). Comm page inline calls store and
  reload only r0 and r2-r12, in pairs, which is all an inline call may use
  (`ppc_jit.h`). `lmw`/`stmw` move register pairs with `ldp`/`stp`.
  `bcl 20,31,$+4` only sets LR, and the `mflr` after it becomes a constant.
  `bctr`/`blr` straight after `mtctr`/`mtlr` use the register rather than
  reload. `rlwinm`/`rlwimi` become a single `ubfx`/`ubfiz`/`bfi`/`bfxil`
  where the bits move as one run. Register swaps are now made only for
  blocks translated as loops.
  The
  comm page's `bzero`, `bcopy` and `memmove` run in place from
  translated code on both CPUs (`ppc_jit_inline_call`,
  `x86_jit_inline_call`) instead of leaving it: 23 to 6 ns a small copy
  on PowerPC, 80 to 19 on Intel. Translating costs about 1.3 us a block
  (a whole PowerPC GUI session spends about 76 ms), so translations aren't
  kept on disk. Measure with `COCAINE_JIT_STATS=<seconds>` before
  adding more, or, in a launcher-run session, with `kill -INFO`: the
  always-on counts of instructions handed to the interpreter go to stderr
  and are appended to the thread dump. The common FPSCR
  save and restore instructions are translated too; a restore that changes
  rounding goes through the interpreter to update the host's rounding mode.
  Anything else rare (the remaining AltiVec, the odder floating point, traps) is done by
  calling the interpreter for that one instruction, which is what keeps
  the translator small and lets it be checked: the same tests run both ways and must agree bit for bit. When
  guest memory holding code is unmapped, mapped over, or flushed by the
  guest's own "I have written code here" call, the blocks from it are
  dropped. A forked child keeps its parent's translations.
- **The Intel translator** (`src/cpu/x86/x86_jit.cpp`) is built the same
  way, with two differences that x86 forces. Its flags: nearly every x86
  instruction sets six of them and nearly nobody reads them. The
  translator looks ahead, and where the flags are about to be overwritten
  unread it emits the bare operation. Where a compare (or any arithmetic)
  has a conditional jump, set or move close behind, the pair becomes ARM's
  own: a flag-setting ARM instruction and a branch on ARM's flags, with
  the x86 condition turned into the ARM one that means the same after
  that kind of instruction (ARM's carry is upside down after a
  subtraction; a byte-sized compare is done at the top of the register so
  that ARM's flags come out as an 8-bit operation's). And where the
  guest's flags might still be wanted later, the instruction leaves a
  note in the guest's state (which operation, on what) in place of
  working them out; the flags are worked out from the note only if
  something does read them, and always before anything outside translated
  code looks.

  Working the flags out from a note is a host call, and on 2026-12-13 it
  was a tenth of Python's time; most of them are now avoided:
  - The look-ahead stops at a `call`, `ret` or jump through a register
    with the flags dead: the calling convention passes none, and a
    switch's cases and tail calls start afresh. (A test that reads a
    carry at a function's entry gets the wrong one; compiled code never
    does.)
  - `inc` and `dec` keep the carry, so the flags before them were worked
    out whenever any flag after might be read. Now only if the carry might
    be (`carry_dead_from`, which follows branches that read other flags):
    Python's reference counts are `incl`/`decl` on memory.
  - A compare and its branch can be up to 8 instructions apart (compilers
    put moves between), and a block may run up to 8 past its 32 while
    ARM's flags hold a compare's answer, so the two aren't split.
  - A branch, set or move that can't use ARM's flags (one starting a
    block, reached by a jump) redoes the noted 32-bit compare, subtract or
    test on ARM (`cond_bit`) instead of working every flag out.
  - Shifts and rotates by `cl` with their flags dead, and 32-bit rotates,
    are ARM's own shifts (both take the count modulo 32). A shl, shr or
    sar by a constant whose flags may be read leaves a note of its own
    (`kLazyShift`: by a count other than 0, they are the shift's alone),
    and a 32-bit one tests its result for a jz or js close behind
    (`kZSCls`, ARM's zero and sign flags only).
  - `adc`, `sbb`, and an `inc` or `dec` whose carry may be read, take just
    the carry from the note (`carry_bit`: a compare, subtract or add of
    any size, a logic operation, or an inc or dec, whose carry is already
    in eflags), into CY (x15); anything else is worked out first. adc and
    sbb are then ARM adds and subtracts, and their note takes the carry in
    from eflags, where it is put for them. Until 2026-12-13 these and the
    shifts called the interpreter's routines: 8 million times in two
    rounds of the Python benchmark.
  Together with results loaded or computed straight into the guest's
  register (`ea`'s destination, `addr` for a plain `[reg]`), a Python
  benchmark went from 10.6 s to 6.3 s. `COCAINE_JIT_STATS` lists the
  places flags are still worked out, with the bytes there.
  Since 2026-12-15 most per-block and per-access costs are gone. The countdown lives in
  x29 (shifted up 12 bits) rather than the X86State, and is counted and
  checked only on the ways out that can close a loop: backward jumps and
  calls, `ret`, jumps and calls through a register, and before the
  interpreter (`COCAINE_JIT_BUDGET=1` checks every block as before; `icount`
  and `--max-insns` count less as a result). A guest `call` pushes its
  return address and the host code after a host `bl` onto a 64-entry ring
  (`X86State::jit_ring`, its top in x29's low bits), so a `ret` to the
  address on top is a host `ret` the return predictor gets right; anything
  else goes through the block table, reached by `adrp` (`start` maps it
  right after the code) (`COCAINE_JIT_RETURNS=0`). A forward conditional
  jump is one `b.cond`, patched straight to its target when within a
  megabyte (`Site::cond_at`, `COCAINE_JIT_CONDSITES=0`). An operand
  `[reg+disp]` with a displacement under 4 KB goes through a slot (x9-x11)
  holding guest memory plus that register plus a bias, so later accesses
  on the same base are one instruction; a slot is forgotten when its
  register is written or anything is called (`slot_access`,
  `COCAINE_JIT_SLOTS=0`). The bias is chosen whenever the displacement
  doesn't fit an offset form as it is (an unaligned `0xc07(%ebx)` in
  `_ssl.so` once loaded the wrong word). A slot's address doesn't wrap at
  4 GB, which differs from Intel only in the first or last 4 KB, where
  both fault. Arithmetic writes straight into the guest register, `cmp`
  with a small negative constant becomes `cmn`, a push is two instructions
  (esp moves first, so a fault during one reports esp 4 lower), `call` to
  the next instruction (`call; pop ebx`) no longer ends the block,
  `bsf`/`bsr` before a `jz` or `cmovz` read ARM's flags, and 16-bit
  `inc`/`dec`, `cwde` and `cld` are translated. The Python benchmark went
  from about 6.6 s to 5.1 s.

  And its code changes without notice (the stubs for
  calling other libraries are rewritten in place on first use), so code in
  memory the guest can write is translated an instruction at a time, and
  each such block first checks that the bytes it was made from are still
  there.

  Floating point is translated too. The SSE registers stay in the guest's
  state; each instruction loads what it needs, does the work with the
  Mac's own floating point or vector instruction, and stores the result.
  That covers arithmetic on one number or all of them at once, compares,
  conversions, moves, shuffles, the bitwise instructions and the plainer
  integer vector ones. Where x86 and ARM give different answers, the
  translated code notices and lets the interpreter do that one instruction:
  a result that is not a number (the two disagree about which one), and a
  conversion to an integer that doesn't fit. The Mac's rounding mode is set
  to the guest's while translated code runs. x87 keeps its exact 80-bit
  registers, and the interpreter's routine still does the arithmetic, but
  translated code calls it and carries on, where at first each x87
  instruction ended the block. What still ends a block and goes to the
  interpreter one instruction at a time: MMX, string moves, the rarer
  16-bit forms, and the rarer SSE instructions.
- **System libraries.** Old apps need Cocoa, Carbon, QuickTime and the rest in
  PowerPC and 32-bit form, and modern macOS ships none of that. cocaine runs
  Apple's own old libraries, from a Mac OS X install you supply, as guest
  code. Guest paths under `/System`, `/usr`, `/Library` and friends are
  redirected into that system root; everything else is this Mac's own files.
  PowerPC PEF executables are passed to Leopard's `LaunchCFMApp`. Imported
  AppleDouble sidecars supply missing Finder metadata and read-only resource
  forks without changing the imported files. The imported root and its parent
  use guest volume root ID 2, as do the parent IDs of its immediate children,
  so Carbon and Launch Services can resolve paths without walking into the
  imported folder's host parent.
  `setattrlist` translates 32-bit timestamps and byte order when Carbon sets
  folder dates and Finder metadata together.
  A Cocoa Save onto an existing file ends in Carbon's `FSPathReplaceObject`,
  which asks `access_extended` whether the old file may be written (several
  questions in one call; each file's go to this Mac's own `accessx_np` with
  the name translated) and then hands the new file the old one's dates,
  permissions and access control list with `setattrlist`. The list travels
  as a file security record, the same shape on both sides, with its numbers
  turned round for PowerPC in both `getattrlist` and `setattrlist`.
  Volume enumeration uses the imported root's backing volume, including its
  actual read-only status, and adds browsable host mounts under `/Volumes`.
  Carbon's `/.vol/<device>/@` and root folder ID 2 resolve those mounts.
  The guest root's object and volume names are `Macintosh HD`, not the
  imported folder's name; other mounted volumes keep their own names.
  IOKit identifies mounted disk images and optical media by BSD device name
  and presents a minimal CD media ancestor with the `Whole` property, for
  installers that check for a disc. This does not emulate disc commands.
- **Fake kernel.** `src/kernel` stands in for what sits underneath those
  libraries:
  - BSD system calls. The host is Darwin too, so most map onto the same host
    call after translating the calling convention, structure layouts and (for
    PowerPC) byte order. `exit` ends the host process from whichever guest
    thread called it, after reporting statistics and flushing host output.
    Sockets pass through to the host, including `FIONBIO` and
    `SIOCGIFFLAGS` with guest byte order translated. For PowerPC, ordinary
    reads and writes on routing sockets translate the route header and
    native-order sockaddr fields; descriptor inspection also handles
    duplicated and inherited sockets. Since guest configd runs without network
    plug-ins, a read-only open of a missing guest `/var/run/resolv.conf` gets
    an unlinked, read-only snapshot of the host's file. Existing guest
    configuration wins; other operations never redirect to the host file.
    The named CPU, bus and time-base frequency sysctls return 64-bit values,
    while their legacy numeric MIBs return 32-bit values, as on Leopard.
    An int asked for into an 8-byte buffer comes back as 64 bits, as the
    kernel's `sysctl_io_number` does: QuickTime's AltiVec H.264 decoder
    reads `hw.cachelinesize` so, and given 4 bytes it read the zero high
    half on PowerPC, aligned its buffers to 0 and crashed on every H.264
    movie.
    Waiting for the main thread to notice an exit flag left GameRanger's Quit
    hung when its main thread was blocked in a Mach receive.
    `F_PREALLOCATE` translates the guest's 32-bit
    `fstore_t` to the host structure and returns the bytes allocated.
    registration tools can use it to initialize preference files.
    Where today's kernel answers differently, cocaine
    answers as Leopard's did: `kevent` reports a failed change with flags
    `EV_ERROR` alone, where this Mac keeps the change's own flags too, and
    libevent (in Transmission) took the difference for a broken kqueue and
    fell back to `poll`, which cocaine didn't have yet; it hung before
    showing a window.
  - Mach traps and messages. Most kernel services on Mac OS X are messages to
    kernel ports; cocaine keeps its own port table and answers the messages
    programs really send.
  - The comm page: routines such as `memcpy` and the clock that the kernel
    maps at fixed addresses. cocaine supplies its own, most of them one
    "host call" that runs the routine as native code.

- **Mach ports and sessions.** Every port a guest names is a real port of
  the host process running it, under the same name. This Mac's own kernel
  therefore does the hard parts of Mach for the guests: queueing, moving
  port rights between processes, port sets, semaphores, timers, and noticing
  when a port dies. Guest messages are laid out for a 32-bit machine (and in
  PowerPC byte order half the time), so each one travels inside a host
  message that carries its port rights and out-of-line memory as host
  descriptors (`src/kernel/tunnel.h`). The kernel's own objects (task,
  thread, host, clock) are ports cocaine holds the receiving end of; what a
  guest sends them is answered in place. IOKit requests answered in place
  consume moved port rights but leave copied rights with the sender; losing
  the task right prevents the window server from replacing resized backing
  stores. The session server records each
  process's guest task port at handoff or join, using the host-stamped
  sender PID for joins. `task_for_pid` can look up those ports within the
  session, never host task ports; dead ports are discarded. Fork waits for
  the child's port to be registered before returning to the parent.
- **Work queues.** Leopard's `pthread_workqueue` (Intel Foundation's
  `NSOperationQueue` runs on it; iCal needs it) keeps its queues in the C
  library and hands runnable items to the kernel (`workq_ops`, in
  `src/kernel/threads.cpp`). Each item gets a thread started at the
  routine `bsdthread_register` named, with the registers xnu's
  `setup_wqthread` sets; a thread done with its item parks in
  `THREAD_RETURN` until the next one, which it starts with `reuse` set.
  There is no concurrency limit: the C library decides what is runnable.
- **Checks Apple's Intel programs make of the machine.** iCal looks up
  `IODeviceTree:/efi` and, if it isn't there, waits forever on a condition
  nobody signals; IOKit (`src/kernel/iokit.cpp`) answers that path for
  Intel guests with an empty entry. `mach_vm_allocate`/`mach_vm_map` with
  "anywhere" ignore the address passed in, as Leopard's kernel does: Core
  Animation passes one it never set, often above 4 GB.
- **The session server.** `launchd` is the directory of system services on a
  real Mac. cocaine's stand-in (`src/session/`) is a small native program,
  one per run, started the first time a guest needs it and ended when the
  run's first program ends. It reads the job descriptions in the system root
  to learn which daemon provides which service, hands out service ports, and
  starts Apple's real daemon behind a port, as a guest, when the first
  message arrives for it. Only daemons known to work are on call (`notifyd`,
  `DirectoryService`, `dirhelper`, `securityd`, `coreservicesd`, `pboard`, `configd`
  (without its plug-ins, `-b`, and in the foreground, `-d`), and
  `WindowServer`, `ATSServer`, `loginwindow` and `hidd`, the last four for Intel
  programs only where the keys to them have been supplied). Each starts in
  the guest's `/`, as launchd starts daemons;
  `COCAINE_DAEMONS=all`, or a
  comma-separated list of job labels, tries others. Daemons are told they are
  root, and their messages are stamped as root's, because both they and
  their clients check. A daemon can collect its ports either of the two ways
  `launchd` offers: by name over Mach, or by asking on the socket every job
  is started with. Pasteboard lookups wait until `pboard` checks in, because
  its clients need the shared memory it creates during startup. The guest
  viewer bridges plain text, RTF, HTML, TIFF/PNG/JPEG images and file URLs between the guest pasteboard and the macOS general
  pasteboard (`src/viewer/clipboard.mm` and `clipboard_guest.py`); the
  Leopard Python 2.5 helper reads and writes public and legacy flavors.
  It polls for guest changes, and imports host changes before forwarding
  viewer input. Shared files are referenced directly after matching their
  full device and inode numbers in both views; inaccessible host files are
  copied into a private temporary directory. Staged folders reject absolute
  and parent-relative symbolic links, which could escape that directory.
  Temporary copies are normally removed when the viewer ends unless a guest exports
  one back to macOS; those are retained so the host clipboard remains usable,
  and their location is logged. The bridge starts only with a viewer.
  With `-v` cocaine says where
  the session's log is; it holds what the server did, what the daemons printed, and everything any
  guest sent to `syslog`, which is often the only place a daemon explains
  itself.
- **The desktop and the menu bar.** The Dock, which draws Leopard's desktop
  picture, can't be started (apps can't start other apps yet), so cocaine
  draws one itself from inside loginwindow once the session is ready: a
  desktop-level window that ignores the mouse, with `COCAINE_WALLPAPER` (or
  `images/linen.jpeg`) drawn to fill it (`src/kernel/wallpaper.cpp`). The
  bundled image is exposed at `/.cocaine/linen.jpeg` so it remains accessible
  even when the checkout is under the host's private Library folder. The
  Apple menu's logo is swapped for a pile of powder in a copy of CoreUI's art
  file that guests are shown instead of Apple's (`src/session/art.cpp`).
  Closing the viewer window ends the whole run. SKILL.md has the details.
- **Windows.** The window server is Apple's, run as a guest like the other
  daemons. A real Mac has it up, and a login session set up by `loginwindow`,
  long before any app starts, and apps depend on that order: one that
  registers with the window server before the login window has finished is
  told it is the app in front, then quietly isn't, and never sees a key. So
  for a program with windows (one in an `.app`, or linking Cocoa or Carbon)
  the session server starts the window server at once and holds the
  program's service lookups until the login window has put itself in front,
  which that process's cocaine reports. Any other session leaves the window
  server alone until something asks for it. The window server draws into a
  "VirtualDisplay" of its own making; checked CoreGraphics patches for the
  original release and 10.5.6 set its size. Its cocaine copies whatever changes
  there into a small shared file, checking up to 250 times a second, and starts
  `cocaine --view` on it. The original guest executable travels as a host-only
  option through the session server and window server to the viewer. Before
  AppKit starts or the icon is loaded, the viewer registers the guest file or
  enclosing app bundle with Launch Services and then applies its icon, so the Dock name and Show in
  Finder refer to the guest rather than cocaine. The Classix InterfaceLib
  reads the host-only path from the launcher's environment (excluded from the
  guest environment) and passes it to its separate InterfaceLibHead, which loads the shared
  host identity helper before creating its AppKit application. The head's
  path and arguments are worked out before `fork` and the child only `exec`s
  (`cmake/ClassixInterfaceHostDelegate.cmake`): Classix asked CoreFoundation
  for the path in the child, which crashed ("multi-threaded process forked")
  whenever another thread held a lock it needed, a third of `classix-dialog`
  runs on 2026-12-15, and the parent then read a closed pipe. Guest application
  icons are read directly from the bundle's `CFBundleIconFile` when available;
  the icon is reapplied to the Dock tile after AppKit finishes launching.
  Classic resource-fork icons
  are decoded; otherwise Finder's icon is used. Before initializing AppKit,
  the Classix head replaces its in-memory bundle name and display name with
  the guest identity; the helper's on-disk bundle is unchanged. After loading
  its menu nib, it names the application menu before launch finalization and
  saves that menu as the base used by subsequent menu resets.
  cocaine hooks the window server's own
  `CGXUpdateDisplay` (a private CoreGraphics function, on both CPUs): when
  it returns, the screen holds a whole picture, and what changed is copied
  to the viewer then, on the window server's thread, before the next update
  can start, so a window halfway through being redrawn is never shown torn.
  On the checked 10.5.6 PowerPC CoreGraphics, a second hook tracks virtual
  display mode changes, including dimensions and row stride; RGB555 pixels
  are expanded to the viewer's 32-bit format. Its mode table also gets real
  640x480 RGB555 and 32-bit modes, reusing two unsupported indexed-color
  slots while keeping the existing true-color modes. The first three
  entries must stay 1x1 placeholders: the driver treats them specially.
  The checked PowerPC DrawSprocket has a depth-search loop that advances
  by two entries. With just 16/32-bit modes at a resolution, it skips the
  requested 32-bit mode and returns 16-bit; Marble Blast then fails to
  reserve the display and crashes after discarding its textures. A checked
  in-memory instruction patch makes that loop visit every entry, leaving
  Apple's files on disk untouched. Marble Blast can switch to DrawSprocket
  fullscreen and back without changing the host display.
  Without real 640x480 modes, DrawSprocket chooses 800x600 for a 640x480
  request and apps such as Ghost Recon draw their menus into a corner.
  These checked in-memory patches are not game-specific and leave viewport
  and scissor semantics alone. The shared file holds the
  current dimensions with its frame sequence, and has room for modes that
  fit the window server's shared framebuffer, including 16-bit modes expanded
  to 32 bits. Before guest code starts, `configure_host_display` selects the
  largest conventional resolution fitting the host screen's available logical
  points, with room for the viewer frame (1280x800 without a screen), unless
  `COCAINE_DISPLAY` or a game default already chose one. That size is exported
  in the environment so all session processes agree. Leopard's
  `AppleDisplayScaleFactor` defaults to 1 regardless of resolution;
  `COCAINE_UI_SCALE` explicitly opts into its unfinished enlarged drawing.
  The viewer defaults to one guest pixel per host logical point, fitting down
  if necessary. Its View menu (Command-1/2/3) selects Actual Size, Integer Scale
  or Fit, also selectable with `COCAINE_VIEWER_SCALE=actual|integer|fit`.
  Integer Scale uses the largest whole physical-pixel multiplier that fits;
  below one physical pixel it falls back to proportional downscaling. Fit
  uses the whole available rectangle without changing aspect ratio. A
  separate picture layer leaves black borders where needed; input uses that
  layer's rectangle, not the whole window. Border clicks are ignored, but
  button releases still reach the guest. Whole-pixel enlargement uses nearest
  filtering; fractional enlargement is linear. Layout and filters update
  when the window is resized or its backing scale changes, without switching
  the guest mode. Moving to another screen reapplies the selected sizing
  policy to that screen's available space. A guest mode change resizes the
  viewer to the selected presentation size on its current screen. Explicit legacy
  `COCAINE_VIEWER_DOUBLE=0|1` still requests one or two physical pixels per
  guest pixel unless `COCAINE_VIEWER_SCALE` is set or a View menu mode is chosen.
  The launcher starts Ghost Recon Demo with an 800x600 display, unless an
  explicit `COCAINE_DISPLAY` is inherited, retaining the older compatibility
  default while the guest can now switch to its exact 640x480 menu mode. It also
  sets `COCAINE_VIEWER_DOUBLE=1` unless inherited, to show each guest pixel
  twice as wide and high where the screen has room.
  A polling copier stands down while the hook is active and resumes if it
  stops reporting updates: some games change the display without calling
  `CGXUpdateDisplay`. Those fallback copies can show a partially drawn frame.
  Scripted screenshots read the published file without forcing a refresh,
  so they test what the viewer can actually see. The file's frame
  number is odd while a picture is being written, so the viewer never takes
  a half-written one. The viewer is a plain macOS window that hands each new picture
  to its layer, so this Mac's graphics hardware does the scaling
  (`src/viewer/`), and sends mouse and keys back down a pipe. Leopard's
  window server holds every screen update for the display's next refresh,
  or for an eighth of a second where a display can't say when that is, as
  this one can't; the session server switches that off in the system root's
  window server preferences, which is the difference between a button
  taking 145 ms to react and 15. Mouse and keys are written into the input system's
  shared event queue (`post_input_event` in `src/kernel/iokit.cpp`), where
  the window server finds them as it would on real hardware. Its wake-up
  notification is nonblocking: a full notification port already holds a
  wake-up, so it must not stall later input. The window server decides
  which app gets what. Keyboard presses, releases, repeats and modifier
  changes retain the guest's cursor position: host key events can report
  `(0, 0)` and must not move a captured game's camera. The viewer sends the
  Mac's own measure of each movement with it, scaled to the current guest
  display and viewer size.
  When a game captures the pointer for camera controls, its movement instead
  stays in host points, so resizing the viewer does not change camera
  sensitivity. When the window server moves the pointer itself
  (`IOHIDSetMouseLocation`, input method 4: two 16-bit numbers and a
  process id), the pointer stays there and, for a second and a half,
  moves by the mouse's movement from there instead of following the Mac's
  pointer, as on real hardware; a program doing that again and again (a
  game that recentres a hidden pointer) has the viewer hide the Mac's
  pointer and hold it still (`pointer_held` in the display file).
  Command-Option-M also toggles capture manually; the viewer tells the input
  system when capture changes, and releases it when the window loses focus.
  `COCAINE_INTEGRATED=1` (the launcher's "Integrate windows with macOS"
  switch for Leopard PowerPC and 32-bit Intel programs) replaces the desktop
  window with macOS-integrated windows (`src/viewer/integrate.mm`): each
  guest window is its own native window, and the guest's composed desktop is
  never shown. The pixels come from the window's own backing store, the
  memory Leopard's controls were drawn into, published by the program that
  owns it (`src/kernel/window_bridge.cpp`, hooked into every guest process's
  CoreGraphics only in this mode). Window flushes end in one of two places:
  the local `__CGSFlushWindowRegion(connection, record, region)`
  (`CGSFlushWindow`, `CGSFlushWindowContentRegion`; the hook list lets that
  one local symbol through, like `VFBSelectMode`) or `CGSDeviceSynchronize`
  (a window context's `CGContextFlush`: Cocoa's `flushWindow` and OpenGL's
  `present_surface`), whose device keeps the window record at +0x14.
  `CGSFlushWindowList` locks each listed window's backing store with
  `CGSLockWindowBackingStore`. The client window record has the same layout
  on both CPUs: window id +0x18, display +0x34 (non-zero when the window
  draws straight to the display, which is not published), float bounds
  +0x58..+0x64, row bytes +0xa8 and the pixels' address +0xb0, read directly
  because flush callers may hold the window's lock. A window drawing
  straight to the display publishes a header only, flagged direct, and the
  viewer crops its rectangle from the composed display file. After each flush the
  pixels are copied tightly into `<session>/window-<id>` (a 64-byte
  `IntegratedSurfaceHeader`, magic "CWIN": a seqlock sequence, size, guest
  position, big-endian flag for PowerPC's A R G B, owner pid, and once
  described its frame: `IntegratedWindowFrame` bits, title-bar height and
  parent window), grown by
  writing a new file over the name and marking the old one retired.
  `CGSMoveWindow` updates the position at once and `CGSReleaseWindow`
  removes the file; the session also removes leftovers at shutdown.
  The viewer still learns which windows are on screen, their order, levels,
  opacity and titles from a guest Python helper (`src/viewer/windows_guest.py`,
  spawned like the clipboard bridge's) watching Leopard's public
  `CGWindowListCopyWindowInfo` and streaming each changed list. It presents
  levels 0-999 except the guest menu bar (24) and status bar (25), which the
  Mac's own menu bar replaces (`integrated_window_presented`, checked by the
  `integrate-records` test), at the guest level's own number (Leopard's and
  the Mac's level numbers agree), one guest pixel to one point. The menu
  bridge's observer describes each of its program's windows after
  publishing menus: Cocoa through `[NSApp windows]`, `styleMask`, `isSheet`,
  `parentWindow`/`attachedSheet` and `frame` against
  `contentRectForFrameRect:` (both struct returns, `objc_msgSend_stret`);
  Carbon through `GetFrontWindowOfClass`/`GetNextWindowOfClass`,
  `HIWindowGetCGWindowID`, attributes, class, `GetSheetWindowParent` and the
  title-bar region against the structure region. The viewer waits up to a
  quarter second after first pixels for that description. A titled window
  that is not a sheet becomes a titled native window (an `NSPanel` utility
  window for utility classes) with the close, minimize and resize controls
  its bits allow, showing the pixels below the guest title bar; others are
  borderless and non-opaque with the premultiplied-alpha image, so rounded
  corners show the Mac desktop, and macOS draws the shadow. Sheets and
  windows with a known parent are child windows placed where the guest has
  them relative to it. A new window goes where the guest has it relative to
  an overlapping window of the same program, wherever the Mac has that one,
  else at its guest position: the guest display is the main screen's size
  (`configure_host_display` defaults `COCAINE_DISPLAY` to it in this mode)
  and lies one to one over it. A native close button sends
  `{kIntegratedClose, window, 0}` (Cocoa `performClose:`, Carbon a
  `kEventWindowClose` event); user moves and resizes send `kIntegratedMove`
  (`setFrameTopLeftPoint:`, `MoveWindowStructure`) and `kIntegratedResize`
  (`setFrame:display:` keeping the top, `SetWindowBounds`), at most 30 a
  second, positions clamped inside the guest display below its menu bar, and
  the native window takes the guest's new size when it is drawn, except in a
  live resize. During a live resize only moves are sent: the last picture
  (a sublayer filling the view, nearest-neighbour at 1:1, linear when
  scaled) is stretched to the window, as the desktop viewer scales the
  display, and the size is sent when the user lets go. Asking at every step
  made OpenGL games rebuild their drawable continuously and the picture
  lagged the frame. Input returns down the ordinary pipe in guest display
  coordinates worked out from the guest window's own position plus the
  point within the native window, scaled back to the picture while it is
  stretched (and the title-bar height when the Mac's replaced it), clamped
  only to the guest display: a drag past the window's edge must reach the
  guest, or a window without the Mac's resize control (resized by its own
  grow box, as GL Golf's game panel is) could only grow by the distance
  the last redraw allowed, trailing the mouse; movement carries the mouse's deltas too (`more` 1). When a
  mouse drag makes the guest move its window
  (its published or listed position changes), the viewer sends the guest a
  mouse-up where the drag began, which puts the guest's window back, and
  hands the drag to macOS with `performWindowDragWithEvent:`; guest moves
  are ignored until the guest window is back (1.5 s at most), then the
  native window's new place is sent. Moves the guest makes itself
  (centring a dialog) move the native window as far. The guest's position
  arrives from both the published pixels (at once) and the window list (a
  guest helper, a tenth of a second or more behind a busy program), so
  every place asked of the guest in the last two seconds is remembered: a
  report of any of them, from either source in any order, only means the
  guest did as asked, and it is taken to be at the last place asked. While
  the person is moving the native window (half a second since its last
  move) guest reports don't move it. Before, the lagging list's older places
  looked like the guest moving back, and QuickTime Player's window jumped
  back and forth while dragged.
  Because the native arrangement can differ from the guest's, a click whose
  guest point another same-or-lower-level guest window covers first sends
  the owner `{kIntegratedOrderFront, window, 0}` on its menu input socket
  (Cocoa `orderFront:`, Carbon `SelectWindow`, else `CGSOrderWindow`) and
  holds input until the list shows the window uncovered (0.35 s at most).
  Window order follows the guest's front to back without taking other apps'
  places while inactive; the frontmost ordinary window is made key. Quit (or
  the viewer's stdout closing) ends the run with the same kind-0 record as
  closing the desktop viewer window. When a window of level 1000 or more
  covers the whole guest display (the shield window of `CGDisplayCapture`,
  `integrated_display_captured`), the viewer hides the guest's windows and
  shows the composed display aspect-fit in a borderless window over the main
  screen, with the Dock and menu bar hidden, until it goes. Full screen
  without capture (QuickTime's, Cocoa's `enterFullScreenMode:`) goes through
  Carbon's `SetSystemUIMode`: the menu bridge reads `GetSystemUIMode` with
  each walk and publishes mode and options on the menu snapshot's `S` line
  (`S revision active mode options`; the last two may be missing), and the
  viewer's `updatePresentation` maps the active program's mode to
  `NSApp.presentationOptions` (content modes hide the Dock, all modes the
  menu bar too, "suppressed" ones and `kUIOptionAutoShowMenuBar` as
  auto-hide). Process-switch and force-quit options are not passed on. While the
  display file's `pointer_held` is recent and a guest window is key, the
  Mac pointer is hidden, held still and dissociated, as in the desktop
  viewer, and `kViewerCaptureChanged` tells the guest.
  Standard menus use an in-process bridge (`src/kernel/menu_bridge.cpp`),
  not guest accessibility: Leopard's AX API can be disabled. An opt-in hook
  preserves `CFRunLoopGetCurrent` and installs a main-thread observer in the
  guest's actual common run-loop modes. The observer reads Cocoa's `NSApp`
  and `NSMenu` tree through guest Objective-C calls, or Carbon's documented
  `GetMenuBar` handle layout and menu query APIs. Data exports such as
  `NSApp` and `kCFRunLoopCommonModes` are resolved separately from function
  exports, so they are never patched as code. The observer fires every
  run-loop turn (every frame during QuickTime playback), so it describes
  windows at most every 100 ms and walks the menus no sooner than 50 times
  the last walk took (100 ms to 2 s: Cocoa's walk validates every item and
  costs QuickTime tens of milliseconds); viewer requests are still handled
  every turn, and a request walks both at once. `guest_symbol` caches
  found names: before both, the walk's linear export searches took about 97%
  of QuickTime's main thread, where it also decodes video. Cocoa `update` performs normal
  item validation. Labels, enabled state, marks, separators, command keys
  and hierarchical menus are published atomically in session-scoped
  `menus-<pid>` files with revision numbers and base64 UTF-8 titles. The
  viewer picks a live active guest's snapshot and constructs native AppKit
  menus, retaining the launched app's host identity; until a tree exists
  only the host Quit menu is there. Native tracking does not rebuild open
  menus.
  Selections travel through a private session UNIX datagram socket and carry
  the snapshot revision and item identity; stale requests are rejected.
  A guest `CFFileDescriptor` run-loop source wakes even an idle app, without
  a synthetic click or command key. Cocoa uses the guest application's
  `sendAction:to:from:` responder routing; Carbon uses `ProcessHICommand`
  with the original MenuRef and item index. Quit therefore follows the
  guest's normal termination path when mirrored. The session removes menu
  files and sockets at shutdown. Custom drawing, on-open population and
  legacy `MenuSelect`-only dispatch remain unsupported.
  `leopard-menu-ppc` and `leopard-menu-i386` run a real guest Cocoa menu fixture
  without a host viewer, checking hierarchy, disabled/check state, shortcut,
  stale selection rejection and socket-driven Quit from an idle run loop.
  `leopard-menu-carbon-ppc` and `leopard-menu-carbon-i386` exercise the same
  path through Carbon menus and an installed HICommand event handler.
  `leopard-window-ppc` and `leopard-window-i386` open a titled red Cocoa
  window in a real guest and check its published `window-<id>` file: owner,
  byte order, size including the title bar, position, content pixels and
  its described frame (titled, closable, resizable, title-bar height), then
  move and resize it through the request socket.
  Losing the keyboard also tells the guest that no modifier key is held: a
  Command key still down when another program takes the keys is let go where
  the viewer can't see it.
- **Open and save panels.** A guest's open or save panel is this Mac's file
  picker. Leopard's own can't be built here: creating one loads its file
  browser and sidebar, which start a thread that wants Disk Arbitration and
  the Finder's services, and the program dies before the panel shows.
  Getting it past that (the first try, 2026-11-20) left the program's window
  server traffic in a state its other dialogs never recovered from. So the
  panel is never built. When AppKit is mapped, cocaine takes over some of
  NSSavePanel's methods (`src/kernel/panels.cpp`; NSOpenPanel only forwards
  to them):
  - Two steps of the init are skipped: `_initContentView` (the nibs and the
    browser) and `_initPanelCommon` (the sidebar and the layout). The rest
    of Apple's init runs, so the app holds a real NSSavePanel, with no
    window behind it. That init sets every default through the public
    setters, which is where cocaine's copy of the settings gets them.
  - The settings that lived in the browser or the nib's controls are kept
    by cocaine, by panel: multiple selection, files, folders, aliases,
    packages, the starting folder, the prompt, the message, the name
    field's label, the hidden extension and the accessory view (retained,
    never shown). The rest (title, allowed and required types, delegate)
    stay in the panel and are asked for when it runs. The record goes when
    the panel does: cocaine puts a method of its own in front of
    NSSavePanel's `dealloc` (the runtime's `method_setImplementation`, which
    hands back Apple's to call afterwards).
  - Every way of running a panel ends in three methods.
    `runModalForDirectory:file:types:` asks the helper below and waits, on
    the calling thread; the app's other threads carry on, so a pulsing
    button keeps pulsing. The sheet and modeless ones must return before
    they answer, so they have the main thread's run loop call a method
    cocaine adds to the class, `-_cocainePickNow:`, in the default, modal
    and tracking modes. It asks the helper, calls the app's did-end method
    with the code and the context, and posts one application-defined event:
    an app that stops its modal session from that method counts on an event
    coming round for the session to notice.
  - `filename`, `URL`, `directory` and the method behind `filenames` and
    `URLs` answer from what the helper sent back.
  - Carbon's Navigation Services is built on the same panels in Leopard.
    Its six `_NSNavCreate...Dialog` functions in AppKit answer "cancelled"
    (-128) for now.

  Objective-C methods aren't exported, so the reader of a library's symbols
  (`read_exports` in `hooks.cpp`) also takes local ones named like
  `-[NSSavePanel filename]`: only those a library's list asks for (AppKit
  has 24,000), and without the category, which another build may have moved
  a method out of. AppKit is taken over whole or not at all: if one method
  is missing or there twice, none is planted and a warning names it.
  A handler runs as the guest's own thread, and the guest code it calls can
  throw past it (Leopard's exceptions are longjmps), never to return: so no
  lock is held across a guest call, and the app's did-end method is called
  last, with the answer already stored. The wait for the helper is `poll`
  in 100 ms slices: a signal for the guest interrupts it without reading as
  an answer (its handler runs once the panel has answered), and the process
  ending is noticed and takes the helper along. One request is out at a
  time; a second thread's panel waits its turn. The helper is started with
  `posix_spawn`, with descriptor 3, default signals and nothing else of the
  guest's; the kernel lock is held from making the socket pair to closing
  the helper's end, so a guest thread forking meanwhile can't carry a copy
  off. `COCAINE_GUEST_PANELS=1` takes nothing over.
- **The file picker's helper.** This Mac's open and save panels are shown
  for a guest by a process of their own, `cocaine --pick --session <name>`
  (`src/viewer/picker.mm`): this Mac's AppKit can't run inside a process
  holding a guest, and the viewer belongs to the window server's process,
  which the asking app has no line to. The guest's cocaine process starts
  the helper with one end of a socket pair as descriptor 3, writes one
  request (`key=value` fields ended by zero bytes, `picker.h`) and reads
  one reply; the helper ends itself, panel and all, when that socket hangs
  up or its parent goes. The panel is given no types: Leopard's lists mix
  extensions, quoted HFS codes and type identifiers, and this Mac's type
  table reads some extensions differently (jpg as jpeg), so the helper greys
  files out itself and adds a saved name's required extension the way
  Leopard's OK button did. Every pick is checked before the panel closes, so
  the panel can say why and stay open: the guest is handed the path this
  Mac's kernel gives back for the file (links followed, the stored spelling
  of accents and case), with the system root's prefix taken off, and only if
  that path read as a guest's path leads to the same file. That is the guest
  side's own translation (`guest_to_host_path` and `host_to_guest_path` in
  `src/kernel/paths.cpp`, which `Process::host_path` forwards to; the check
  is `guest_path_for_pick`), so the real Library, home dot-files, links into
  either, this Mac's system folders and new names in the system root's
  `/Applications` are refused, as are disks the guest's volume list doesn't
  hold and this Mac's top-level folders picked as folders. While the panel
  is up the helper's process number sits in
  `<DARWIN_USER_TEMP_DIR>cocaine-picker-<root pid>`; the viewer finds the
  root in the display file's header, looks about eight times a second, and
  while that process lives sends the guest no presses, movement or scrolling
  (the asking app is waiting and would act on them all afterwards), only
  keys and buttons let go. A click on the viewer then brings the panel to
  the front, since the viewer's window can cover it. Runs with no viewer or
  with a script never show a panel: the helper answers cancel, or what the
  `COCAINE_PICK_*` variables say (debugging.md).
- **Games: OpenGL and OpenAL.** Leopard's OpenGL drives graphics cards no
  Apple Silicon Mac has, and run as guest code it finds no renderer at all:
  every call quietly does nothing (Marble Blast crashed several calls
  later, on a camera matrix OpenGL never filled in). So when a guest maps
  the code of libGL, libGLU, AGL, the CGL framework or an OpenAL framework (its own bundled copy
  counts), cocaine reads the library's exported symbols and writes a host
  call over the first instruction of each function it supplies
  (`src/kernel/hooks.cpp`). Whoever calls it, the game or another library,
  lands in native code that reads the arguments the PowerPC way (integers
  in r3-r10, floats in f1-f13, the rest on the stack) and makes the call on
  the Mac's own library (`src/gl/gl.cpp`, `src/al/al.cpp`). Functions of
  those libraries that aren't done yet say so once and return 0. Hook
  dispatch copies names only for those warnings; implemented calls take the
  handler and any saved original together under the hook lock. Byte
  order is the work: values in registers need nothing, but matrices,
  vertex and index arrays, glGet answers and 16-bit sound samples are
  big-endian in guest memory and get swapped on the way through. Intel
  games' 16-bit samples usually aren't, but the OpenAL that early universal
  games bundled kept PowerPC's order on Intel too (Marble Blast Gold's
  declares its input big-endian), so for Intel guests each buffer is read
  both ways and whichever is smooth rather than noise wins. A streamed
  source that runs dry while the game still means it to play (Marble
  Blast's music, when its main loop stalls during a window drag) is
  reported as playing and started again when buffers arrive, as the
  OpenAL of the time behaved; this Mac's stops it, and the game took that
  for the end of the track. Pixel
  data needs no copy, because the host's swap-bytes pixel setting is kept
  the opposite of the guest's. Vertex arrays are noted when the guest
  points at them and converted at each draw. Packed PowerPC arrays are
  byte-swapped in vector-sized blocks; strided arrays are copied and
  swapped component by component, while Intel arrays need no swap.
  ARB assembly program uploads, environment parameters and generic vertex
  arrays pass through for Halo Demo; enabled attributes retain their own
  pointers and normalization and are converted at each draw. The attribute
  limit is discovered when a context first becomes current, even if a
  drawable has already created its framebuffer. In fixed-function draws the
  host uses conventional arrays, with generic attribute zero supplying
  position only when no conventional position array is enabled. With a
  vertex program enabled, an invalid stale generic array is ignored if
  the program doesn't reference it, without requiring a conventional
  replacement. Invalid arrays referenced by the program still reject the
  draw and log their pointer, vertex range and vertex-program state.
  Rectangle textures, framebuffer-to-texture copies, blend equations and
  four-component texture coordinates pass through. With
  `COCAINE_GL_LEGACY_TEXTURE_FILTER=1`, newly bound 2D texture names start
  with linear minification rather than OpenGL's mipmapped default. Explicit
  minification and magnification filters, rebinding existing textures and
  other texture targets are unchanged. DXT 2D textures additionally clamp
  their maximum mip level to the contiguous, correctly sized and formatted
  chain supplied by the guest. Uploads and base/maximum-level changes
  recompute this range, retaining the guest's requested maximum as an upper
  bound so later uploads can extend the chain. Range bookkeeping is shared
  by sharing contexts and discarded when texture names are deleted.
  Uncompressed replacements restore the requested maximum. This fixes
  Halo's dark smoke blocks without dropping its mipmapped particle filters.
  The launcher enables this for PowerPC and 32-bit Intel programs named
  `Halo` or `Halo Demo`, including app bundles and universal binaries,
  unless the environment already sets the flag. The tested PowerPC PEF
  Demo's generated radar texture has no mipmaps and never sets its
  minification filter, producing a white square with the standard default.
  3D texture uploads honor
  the guest's unpack state and byte order. The host's ARB vertex and fragment
  program extensions are advertised for Halo, although some of their entry
  points are not yet implemented.
  Each guest OpenGL context
  draws into an offscreen framebuffer on the Mac's GPU, with a second color
  attachment for one auxiliary buffer. AGL renderer
  queries describe the host's renderers for the virtual main display;
  pixel formats hold host CGL formats, though requested attributes are not
  yet enforced. `aglGetVersion` calls the guest's own implementation so
  applications see the AGL library's version rather than an unfilled answer;
  `aglGetDrawable` returns the guest port previously set on that context.
  Stellarium's immediate-mode RGB float colors, double-vector vertices,
  double/integer texture coordinates, line stippling, light queries and
  texture readback also go to the host. Vector values and light results
  use the guest's byte order; texture readback honors its pixel pack state.
  At
  `aglSwapBuffers` cocaine reads the frame back through a per-context pixel
  pack buffer, letting the GPU untile and convert the pixels rather than
  doing that work on the CPU. The buffer is resized with the drawable and
  mapped immediately for the current frame, without adding a frame of latency;
  the guest's pixel pack state is restored afterwards. cocaine copies it into the
  game window's own pixels, converting to RGB555 for a 16-bit QuickDraw
  pixmap, then marks the window changed and has the
  guest's QuickDraw flush it, the way a game that drew in software did. The
  window server, the viewer and window moves then need nothing new. Cocoa's
  NSOpenGLView uses CGL instead: cocaine takes over CGL context creation,
  connects the offscreen framebuffer to the window server's surface bounds,
  and at `CGLFlushDrawable` draws the read-back pixels into the guest window
  through its CoreGraphics window context. Leopard's private CGL parameter
  1236 holds an opaque guest word per context, so Preview can retrieve it
  without passing a synthetic context handle into Leopard's CGL code.
  A guest context's handle is a real `CGLContextObj` in guest memory: the
  renderer word (the handle again), then the whole `GLIFunctionDispatch`
  table (`src/gl/gli_dispatch.h`, generated from the SDK's `gliDispatch.h`;
  Apple only appended to it, so Leopard's table is its start), then two
  zero private words. Code built with CGLMacro.h calls through that table
  without a current context: QuickTime's video output (QTKit's visual
  context) asks `get_string` for the vendor of each virtual screen. Each
  entry is a native function that drops the renderer argument, makes that
  context current for the call, and runs the handler of the gl function of
  the same name (with `ARB`/`EXT` tried after), or says once that it isn't
  done. Objects of destroyed contexts are reused. Because Leopard's own CGL
  functions would read the missing private part, the remaining context
  calls are taken over too: virtual screen (only screen 0), lock/unlock,
  enable/disable/is-enabled (options ignored), retain count and pixel
  format (0 once the format is destroyed: contexts don't retain theirs).
  GL Golf uses this path and GLU's
  quadrics, mipmaps, and perspective functions. Chess also uses GLU's camera
  and disk functions: these run on the host because Leopard's `gluLookAt`
  expects a guest OpenGL context, and quadric handles refer to host objects.
  CGL fullscreen contexts use
  the captured guest display's dimensions and borrowed
  `CGDisplayGetDrawingContext` instead, drawing the same read-back image at
  the display's origin. Clearing or replacing the drawable leaves fullscreen;
  no host display is captured or switched. Postal 2 uses this path, together
  with scissor clipping, color material and range-indexed drawing (which
  shares the ordinary indexed draw's guest-array conversion).
  ARB texture compression and S3TC are offered when the host supports them.
  Compressed uploads, updates and readback use the core and ARB entry points;
  their blocks have a fixed byte layout and are not swapped for PowerPC.
  Without S3TC, Postal 2's renderer skips the highest mip of compressed
  textures even for fonts: its 256x256 DXT5 font atlases became 128x128.
  Passing compression through preserves their full source resolution.
  AGL and CGL presentation is capped at 120 frames a second by default to
  reduce latency for app-drawn cursors; `COCAINE_GL_FPS` overrides it,
  including `60` for the former limit and `0` for no limit. By default the
  pacing wait precedes presentation. View > Low Latency opts into presenting
  first and waiting before the swap returns, so a game can sample newer input
  before drawing; it does not change the frame cap. The viewer and guest
  processes share a session-scoped control file, so the menu takes effect
  during a run. `COCAINE_GL_LOW_LATENCY=1` enables it initially and still
  works without a session.
  Before starting guest code, Snes9x HQ! gets a default `COCAINE_UI_SCALE=1`:
  its game window is partly off-screen at 2x. It uses a 1280x800 guest
  display and doubled viewer pixels to keep menus large. Programs linked to
  SDL 1.2 also get a default `COCAINE_UI_SCALE=1`. SDL's old QuickDraw driver
  locates its software pixels by subtracting a view's point frame from its
  window's pixel frame.
  At 2x that puts Postal 2's warning bitmap 385 rows into the backing store,
  while its flush covers the first 384 rows: a blank part of the window.
  Keeping these programs at 1x makes the coordinates agree, without changing
  other programs' usual scaling. Postal 2 defaults to a 1024x768 guest display
  and doubled viewer pixels instead of Leopard's unfinished 2x drawing:
  its menu is larger without breaking the software warning screen. This
  applies to both bundle and executable launches, including the launcher.
  These game defaults are retained while applications are tested with the
  general 1x policy. Explicit `COCAINE_UI_SCALE`, `COCAINE_DISPLAY` and
  `COCAINE_VIEWER_DOUBLE` still take precedence over game defaults;
  `COCAINE_VIEWER_SCALE` overrides the viewer's legacy doubling setting.
  CGL pixel format requests,
  like AGL's, are not yet enforced. Those
  QuickDraw calls are guest functions, run from native code
  (`Process::call_guest`): a fresh stack frame, a return address that
  holds a "come back" host call, and the CPU loop run until it hits it.
- **Sound.** Everything a Mac program does with sound ends up at Core
  Audio's hardware layer (`AudioHardware...`, `AudioDevice...`,
  `AudioStream...`, `AudioObject...`), and Leopard's version needs drivers
  and a daemon cocaine doesn't have, so it finds no devices. cocaine takes
  that layer over, on both CPUs, and offers one device of its own,
  "cocaine output": stereo, 32-bit float, 44.1 kHz (`src/audio/`). When the
  device starts, a guest thread (made with the guest's own `pthread_create`,
  running a native function cocaine plants for it) calls the guest's IO
  procedures a buffer at a time and puts what they write into a ring, which
  a native output unit plays; the ring is kept a few buffers ahead, which
  paces the guest. Three buffers (about 35 ms) at first, for games' sake;
  each time the speakers run dry the native side counts the frames they
  went without, and the worker adds enough buffers to have covered that
  gap, up to about 150 ms, dropping one again after a minute without.
  QuickTime's own output never had a gap; its thread just stalls for up to
  50 ms now and then (decoders starting, video), and with 35 ms queued that
  was heard as choppy sound. The worker's host thread runs at
  user-interactive QoS. The times the guest is told count what is queued,
  so a longer lead doesn't upset audio-video sync. The guest's Component Manager finds no components under
  cocaine either, so the output units (AUHAL, default and system output)
  are done the same way, on the same thread: their render callbacks are
  called for the format the guest set (16- or 32-bit, either byte order,
  interleaved or not, resampled if the rate differs). When a guest connects
  an upstream audio unit instead of setting a callback, the worker pulls
  it with the guest's `AudioUnitRender` in the source's output format.
  Leopard's speech synthesizer uses this path; without it speech stayed busy
  forever and Chess could spin waiting for an announcement. Requests for any
  other kind of component go on to the guest's own Component Manager. Calls
  on those other units (QuickTime's matrix mixer and time-pitch unit) go
  to their own code, `AudioUnitSetParameter` included: its float argument
  is passed on with `call_guest_args`. Swallowing it left QuickTime's mixer
  at zero volume, so movies played in silence. Like AUHAL, the output unit
  answers a property it doesn't have with its device's (QuickTime asks the
  unit for the device's latency, safety offset and buffer size). The
  times the guest is told are what matters most: a sample's host time is
  when it will really be heard, measured on the guest's clock (which ticks
  in nanoseconds), from an anchor moved every turn. Get that wrong and VLC,
  thinking every buffer late, plays silence. Leopard's AudioFile reader
  rejects MIDI files used by NSSound (for example GL Golf's music). When it
  rejects a callback-backed MIDI file, `src/audio/midi.cpp` reads the
  sequence with the Mac's MusicSequence, renders it on demand through the
  Mac's DLS synthesizer, and gives the guest a seekable PCM WAVE through
  AudioFile callbacks. NSSound still controls playback and looping; other
  file types stay with Leopard's AudioFile reader.
- **Calling on, and passing on.** Taking over works on Intel guests too:
  the host call is `int 0xFE` and its number, arguments come off the stack,
  and the function returns by popping its return address. A function taken
  over can keep the guest's own version callable: its first instructions
  are copied out, followed by a jump to the rest, so a handler can pass on
  the calls it doesn't handle itself.
- **Atomic instructions.** An Intel `lock` instruction (and `xchg`) has to be
  atomic against every access to its operand, including plain stores from
  other threads, and not only against other locked instructions. The
  interpreter reads the operand once, holds the write back, and puts it in
  with a real compare-and-swap; if another thread changed the operand
  meanwhile, the instruction runs again. (At first they only took one
  process-wide lock, so a plain store landing in the middle, such as a
  spinlock's release, was lost; faster translated code made that common
  enough to crash Intel VLC about one run in three.)
- **Security's module directory.** `/var/tmp/mds` is Leopard's, not this
  Mac's `/var/tmp` (kept per session: see the next item): securityd (told it is root) builds the
  system databases in `mds/system`, and each user's program copies them to
  `mds/<uid>`. Leopard's MDS client refuses system databases not owned by
  root ("MDS Error: bad system DB file"), loads no certificate modules,
  and code-signature checks then crash (QuickTime Player's DRM helper,
  calling `CFRetain` on a missing `SecTrust`). So `stat`, `lstat` and
  `fstat` show files the user owns under `mds/system` as root's to every
  guest (`Process::shown_as_root`), as they already are to root daemons.
- **Each session's own per-boot folders.** A real Mac has one securityd,
  one syslogd and one of each daemon, and they treat `/var/run` and
  `/var/tmp/mds` as theirs alone: pid files, syslog's socket, and the module
  databases securityd deletes and rewrites at every start. Every cocaine
  session runs its own set of daemons, so two sessions sharing the system
  root's copies broke each other: one securityd opened `mdsDirectory.db`
  while another had it deleted, threw, and aborted, then Launch Services
  aborted in every program of that session; and syslog lines landed in
  whichever session bound the socket last. So both folders are kept per
  session in this Mac's temporary folder, `cocaine-run-<pid of the session's
  first process>/run` and `/mds` (`set_session_files`, kernel/paths.cpp):
  `guest_to_host_path` sends paths there once they resolve under
  `/private/var/run` or `/private/var/tmp/mds`, and `host_to_guest_path`
  maps them back. `mds` is made mode 1777 as Leopard has it (securityd
  rejects it otherwise). The session server binds syslog in its folder and
  removes the folder when the session ends, and also any left by sessions
  whose first process is gone. The system root's own copies are no longer
  used.
- **The person running cocaine.** The system root has its own list of
  users, which doesn't include you. The first time a session starts, the
  server adds a record for the current user (name, numbers, home folder) to
  the directory daemon's files in the system root, and programs that read
  `/etc/passwd` directly are shown a copy with a line for you.
- **Your home folder, minus its Library.** Old programs see your real home
  folder, so they can open your documents. They do not see its `Library`
  or its dot-files: those are where programs keep settings, caches and
  keychains, under names that haven't changed in twenty years, and an old
  program let loose there reads settings it can't parse and writes over
  the ones a current program of the same name uses. The guest system has
  its own, in the system root at the same path
  (`sysroots/10.5/Users/<you>/Library`).

# Named POSIX semaphores

Named POSIX semaphores pass through to the host with names hashed from the
guest system root, user and guest name, keeping them separate from native
applications. Guest semaphore handles are tracked before operations are
forwarded, including after descriptor duplication and fork.

# Asynchronous file I/O

`aio_read`, `aio_write`, `aio_fsync`, `aio_error`, `aio_return`,
`aio_suspend`, `aio_cancel` and `lio_listio` (BSD 313-320, 421) pass through
to the host's (src/kernel/aio.cpp). QuickTime reads movie data this way, and
got ENOSYS before. The host kernel never gets guest memory: each guest
48-byte control block gets a host `aiocb` and a bounce buffer owned by the
process's `AioTable` (src/kernel/aio.h), keyed by guest address. A write's
data is copied in at submission; a read's is copied out when the guest is
first told the request finished (`aio_error`, `aio_return`, `aio_suspend`,
`lio_listio`'s wait), with the guest buffer checked again then, so a buffer
unmapped meanwhile gives EFAULT. Finishing collects the host request at once.
Submission and bookkeeping happen under the table's lock (also taken across
fork); only waits happen outside it, in 50 ms slices, on requests kept alive
by `shared_ptr`. `lio_listio` submits with `LIO_NOWAIT` under the lock and
waits itself for `LIO_WAIT`; a block listed twice, or resubmitted while
running, is EINVAL. Notification by signal is refused with ENOTSUP, since the
host would signal before the data reached the guest. A forked child drops its
parent's requests; destroying the table cancels and waits for running ones,
and host `_exit`/`execve` do the same in the host kernel. Up to 256 MB of
bounce buffers may be outstanding (EAGAIN beyond, unless nothing else is);
they are allocated with `malloc` only after that check, under the lock
(the kernel builds without exceptions), and a failed allocation is EAGAIN
with nothing submitted or replaced.
Tested by `tests/guest/aio.py`.

# Classix QuickTime helper

QuickTime uses a dedicated persistent instance of the Leopard filesystem
helper (`classix_quicktime_guest.py`, embedded in `classic_filesystem_guest.py`).
`ClassixFilesystemClient::quicktime_request` uses its framed,
descriptor-passing transport. Its file, movie and controller identifiers name
objects held by the helper, not guest or host pointers. It opens a duplicate of
an authorized descriptor via `/dev/fd` and retains it until both the movie file
and every movie made from it are closed. It creates a 32-bit GWorld for each
movie. A frame is snapshotted and then read in bounded chunks.
`tests/classix-quicktime-helper.py`
exercises a real movie, descriptor lifetime, controllers, errors and advancing
pixels without modifying the media.

The CFM resolver gives QuickTimeLib the same InterfaceLib globals as the
application. `classix_quicktime.cpp` opens FSSpecs using File Manager's
sandbox and sharing rules, maps guest movie/controller tokens to helper IDs,
captures the current destination port, and snapshots and draws the helper's
GWorld when `MoviesTask` or `UpdateMovie` runs. Drawing uses
`ClassixPortDrawing` and the normal dirty-region publication. Explicit
`SetMovieGWorld` supports registered ports and a null device; a non-null
device returns unimplemented. At resolver teardown controllers, movies,
files and their tokens are released in order; a failed teardown destroys the
dedicated helper without affecting the filesystem service. Unsupported exports
are not advertised. `tests/classix-quicktime-bridge.cpp` exercises FSSpec access,
early file closure, controller lifetime, offscreen drawing, image orientation,
advancing pixels on an offset port and helper-failure cleanup.
