# Known gaps

Moved from the README on 2026-11-18. What doesn't work yet, or works only partly, and why. The README keeps a short list of the ones a user would notice.

## Classic

The Classix PPC and standalone 68k paths are separate, incomplete
compatibility implementations, not parts of a Mac OS 9 installation. Mixed
Mode is a limited callback bridge from Classix PPC into the 68k emulator; it
does not combine the two runtimes into one Classic environment. The
[architecture overview](how-it-works.md#classic-execution-paths) distinguishes
these paths from each other and from Blue Box. Application-specific
observations below are evidence from named runs, not guarantees of current
compatibility.

### Blue Box

- The PowerPC Blue Box assists are experimental; no Classic pseudo-kernel or
  Mac OS 9 startup has been tested. The descriptor page is checked on each
  transition rather than wired, interrupt delivery waits for the guest CPU to
  return to the kernel, and the saved MSR models only the assist's bits.

### Classix PPC

- Classix PPC display-mode switching supports common resolutions and the
  original desktop size only at 8-bit indexed depth; other modes and depths
  are rejected. Screen-port drawing without a covering window cannot trigger fullscreen:
  the screen compositor only publishes into visible managed windows.
- The opt-in Classix CFM path is incomplete, not a Mac OS 9 runtime.
  PPC toolbox
  trap-address lookup recognizes only
  `SetRect`, `OffsetRect`, and application-installed patches; other traps
  share an explicitly unimplemented target. OS trap lookup only remembers
  patches (unpatched OS traps read as 0).
  Direct Finder
  launching through Leopard's `LaunchCFMApp` cannot resolve `InterfaceLib`;
  use the Cocaine launcher's Classix path instead.
  PPC `MaxMem` does not purge or compact: it reports an immediate,
  conservative guest-address-space snapshot with zero growth, not Classic
  heap-zone capacity. Allocation can still fail if mappings change or host
  resources are exhausted.
  PPC sound-file playback supports uncompressed samples, but compressed codecs
  and asynchronous completion callbacks are not implemented.
  PPC handle purgeability flags are tracked, but marked blocks are not
  physically purged under memory pressure.
  PPC Memory Manager and resource blocks share reusable heap regions, but the
  system and application zones, Classic block headers and separate master
  pointer pools are not modeled, and handles do not relocate during compaction.
  PPC `Munger` cannot relocate handles whose data is separately owned by
  another manager.
  PPC `MemError` tracks `Munger` failures and selected Memory Manager calls,
  not the full Classic Memory Manager error state.
  Classix alias records and Finder alias files use Leopard and need paths
  visible to the guest; resolved targets and each link in a chain must pass
  host privacy and filesystem checks. Growing an updated alias record requires a
  Classix-owned handle.
  Persistent HFS CNIDs are not kept. A checked
  directory can move into private home before `openat`, and checking a
  descriptor again cannot prevent that access.
  MathLib's extended-precision, long-double and floating-point environment
  functions remain incomplete,
  and it rejects the uninitialized `_FE_DFL_ENV` import.
  PPC `GetMemFragment` supports only a subset of PEF relocations and exports;
  it cannot load a previously unloaded dependency. Initializer and connection semantics have only
  limited synthetic coverage. Alias records use Leopard.
  Every InterfaceLib stub Classix left goes through
  `classix_toolbox`. These managers are deliberately left unimplemented and
  answer as a Mac without them would (`unimpErr`, or 0 for calls that return
  a value), logging the name once: FSM, AppleTalk, Terminals, Connections,
  Slots, MIDI, FileTransfers, Editions, Printing, PPCToolbox,
  CommResources, DatabaseAccess, TextServices, SCSI, FileMapping, ENET,
  DiskInit, Dictionary, AVLTree, Serial, CTBUtilities and ATA (about 560
  calls).   Among the implemented ones, balloon help is always off; popup
  menus and icon callbacks are unsupported. PPC LDEFs are unsupported. Appended menu
  items Classix stores separately can't be edited; resource-type enumeration
  covers only known and already-seen types, and changing a resource's ID
  returns `unimpErr`; styled TextEdit text is flattened; high-level (Apple)
  events can't reach Classix's event loop and the `Launch*` calls return
  -600; MACE compression and expansion produce silence and recording returns
  errors. Leopard's `System/Library/CFMSupport` (CarbonLib, StdCLib, the
  stub libraries) can't stand in for InterfaceLib: those PEF stubs only
  resolve inside `LaunchCFMApp` against Mach-O Carbon, not in Classix's VM.
  Classic StdCLib is also unavailable: a genuine OS 9 System file contains
  its PEF fragment, but it imports `PrivateInterfaceLib` as well as
  InterfaceLib and MathLib. Its private imports are `GetEmulatorRegister`,
  `SetEmulatorRegister`, and `LMGetHpChk`; none resolve from the existing
  InterfaceLib. Supplying that fragment alone fails to link.
  Its initialization and termination entry points also require correct CFM
  lifecycle semantics; the present VM runs initializers with application
  arguments, in library-name order, ignores their results and does not run
  the collected terminators. A CFM initializer instead takes a guest pointer
  to a `CFragInitBlock` and returns an OSErr; a nonzero result fails the
  closure. The block holds context, closure and connection IDs, a locator,
  a Pascal library-name pointer and a reserved word. `GetMemFragment`
  constructs a memory-locator block, but its context and closure IDs are
  zero; that separate path does not fix startup library initialization.
  The genuine OS 9 MathLib in
  the same System file imports `MathLibGlobals`; Classix's native MathLib
  does not implement StdCLib's `dec2numl` and `num2decl` imports.
  PPC `TETextBox` uses MacRoman and
  left-to-right default alignment, and inherits the existing TextEdit
  limitations for font faces, text modes and line measurement.
  Classic localized
  date parsing, formatting, date caches and
  toggling remain unimplemented;
  clock changes are per Classix instance rather than system-wide. Classix
  also does not yet emulate PPC floating-point exception state. PPC
  `GetNewDialog` supports standard text and button items, PICT items through
  the partial PICT decoder, monochrome ICON items, and PPC user items, but not
  color icons, caller-supplied storage or other item types.   `SetDialogItem` only supports PPC user items.
  `SetDialogItemText`
  updates text items created by `GetNewDialog`, not embedded control handles.
  Missing image resources are logged and
  left empty. `SetDialogDefaultItem` supports push buttons and their native
  default appearance. `ModalDialog` handles standard control clicks, default
  and cancel keys and PPC filters. Edit-field input, focus and selection are
  synchronized through native fields but limited to 255-byte MacRoman text;
  larger TextEdit records, styled text and input-method composition are not
  supported. Modeless dialog event dispatch and movable-modal interactions are unsupported, and
  `GetStdFilterProc` returns nil. `UpdateDialog` refreshes the entire
  dialog rather than clipping to the supplied region. `Alert` uses resource
  bounds rather than optional auto-positioning and lacks alert color tables
  and custom error sounds. `ParamText` substitutions are fixed at dialog
  creation, not refreshed in already-open dialogs. `StopAlert`, `NoteAlert`
  and `CautionAlert` enter the same ALRT path, but do not add Classic's
  standard icon/sound behavior. Other Dialog Manager operations and modeless
  event dispatch remain incomplete. Apple Event
  handlers can be registered, looked up and removed, but events are not
  delivered and the system table is per process rather than system-wide.
  QuickDraw `BackPat` and palette-based `PmBackColor` are unimplemented.
  Pixel-pattern support is partial: RGB patterns and non-rectangle drawing
  with color pixel patterns are unsupported. Missing palette entries whose
  interpolated 8-bit color depends on unspecified rounding or a singleton
  endpoint fail explicitly.
  PPC color icons support raw indexed and direct-color pixels, masks and
  monochrome fallback. Destination-palette color tables, icon alignment and
  transforms, and masks too complex for a QuickDraw region fail explicitly.
  PPC region recording supports framed rectangles and axis-aligned line
  contours only. Diagonal lines and framed ovals, polygons and rounded
  rectangles stop explicitly during region recording; framed regions remain
  unimplemented. `FrameRoundRect` supports only `patCopy` and its Quartz
  rasterization may differ from QuickDraw. Other drawing
  operations do not all honor pen visibility. Oversized recordings fail
  explicitly instead of returning an empty region and `regionTooBigError`.
  `GetGrayRgn` models one screen; display changes are not tracked.
  PPC `CalcVisBehind` and `PaintBehind` retain hidden starting windows in the
  Classic front-to-back list. Desktop hooks and a shifted Window Manager port are
  unsupported. Standard windows use host-frame rectangles for occlusion.
  The PPC Color Manager remains partial: `GetSubTable`, `RealColor`, and
  `SetDepth` are unimplemented, and general handle resizing and locking are
  unsupported. Indexed conversion rejects an all-reserved grayscale table.
  Inverse table generation and built-in color tables require the Leopard
  Python and QuickDraw libraries in the configured system root.
  PPC ColorPicker conversions require Leopard Python and CommonPanels;
  `GetColor` uses a native color panel rather than the Classic dialog.
  PPC FixMath transcendental and floating-point conversions and `Wide*`
  operations require that helper and Leopard CarbonCore.
  `RGBBackColor` does not support monochrome ports.
  PPC screen color ports created by `OpenCPort` do not expose their host
  surface pixels through the guest PixMap's `baseAddr`; direct pixel access
  and `InitCPort` remain unsupported.
  The `ceil` bridge and guest allocator remain experimental.
  - Sound: compressed formats and recording are unsupported. Experimental
    uncompressed `SndPlayDoubleBuffer` services doublebacks at bounded PPC
    interpreter polls, native returns, and event, Delay, channel-status and
    direct MakeITable helper-wait safe points. Long
    native calls without an explicit safe point can starve the stream.
    `gestaltSoundAttr` reports stereo
    and 16-bit audio but not play-from-disk or multichannel capability.
    PPC Sound Input wrappers report no hardware.
    MIDI lookup alone does not play music; guest drivers or a
    supported sound API are required. Unit coverage exercises channel
    disposal, but end-to-end guest-driver teardown remains unverified.
    `SetSoundVol` scales output linearly from 0 to 7.
    VIA timers and interrupts are not emulated.
  - Windows and drawing: PPC WindowRecord `nextWindow` does not follow Cocoa
    window order. `CalcVis` exposes rectangular bounds without subtracting overlapping
    windows; update-region handles expose only bounding rectangles. Classic
    title-bar control boxes on striped frames are missing. Some applications still fail
    to show their main content.
    PICT decoding supports indexed PackBits but not its region clip or other
    PICT formats; PPC `CopyBits` supports only unmasked `srcCopy` from registered
    port bitmaps or tracked GWorld PixMaps to the current port. Palette
    animation, toolbar refresh, main-window placement, and unavailable-control
    dimming work in SimCity 2000.
    There is only one display;
    screen-port compositing excludes desktop pixels and other applications.
    Window PixMaps expose an indexed snapshot of visible managed windows;
    untracked colors are approximated, desktop and other applications are not
    represented, and direct writes synchronize only at selected API boundaries.
    Gray-port region handles and custom `SetPortBits` bitmaps are unsupported.
  - Controls, text and regions: guest button highlighting is not synchronized
    with host appearance, and some Control Manager calls remain incomplete.
    Complex `ScrollRect` exposed regions are approximated by a bounding box;
    region disposal and clipping remain incomplete. Fixed PixMaps stay locked
    and cannot be made purgeable. Styled host text rendering is missing;
    TextEdit double-click selection and partial redraws still need GUI checks.
  - Files and resources: `FindFolder` maps to the guest volume root.
    `FSMakeFSSpec` supports application-relative paths and assigned directory
    IDs, parent traversal above the application folder and absolute
    `Macintosh HD:` paths, but not null names or other volume names. The PPC
    picker follows accessible symlinks and Finder aliases but rejects
    invisible files and names that cannot fit a Classic 31-byte filename.
    `FSpCreateResFile` treats the system script as Roman;
    current-font script selection is unsupported. Resource-file opens support
    these same directories;
    cross-process access arbitration and repeated-open reference reuse are
    unsupported. Data-fork writes also work in accessible host folders.
    Link-count checks
    do not protect against a concurrent hostile host process changing links.
    `FSpDelete` open-file checks are per process and its pathname checks cannot prevent
    races with a hostile host process.
    Direct `FSRead` and `FSWrite` of resource forks remain unsupported.
    The Leopard-backed Classix filesystem service handles data-fork transfers,
    resizing and lengths, sound-file reads, FCB fork lengths, Finder metadata,
    catalog dates and fork sizes, directory enumeration, the application's
    resource fork, opened resource forks and resource updates. Write-only
    transfers and data lengths use guest POSIX calls on the passed descriptor;
    Leopard's `FSGetForkSize` and `FSGetCatalogInfo` give incorrect sizes and
    dates for nodes opened through `/dev/fd`. Catalog metadata therefore needs
    the node's own path and falls back to the descriptor's host metadata when
    Leopard cannot see that path.
    PPC `PBGetFCBInfoSync` tracks the application, resource and opened data forks;
    its physical EOF is approximated by the logical fork size.
    `PBGetCatInfoSync` cannot represent metadata outside Classic size and
    timestamp ranges. Many other file operations and directories are
    unsupported. Resource updates use per-app overlays or resource-fork
    xattrs; application-level save persistence across relaunch still needs
    verification.
  - The menu-bar handle path, window title and lifecycle changes, activation
    globals and common single-precision PPC operations still need broader GUI
    validation. Full application compatibility is not established.

### Mixed Mode

- Classix supports the observed PPC C-stack `procInfo` `0xC1` callback, not
  other PPC signatures or relative descriptors. Handle disposal only frees
  handles detached through the bridge or created by callback `NewHandle`
  variants, and `RecoverHandle` only supports the
  adjacent master pointer used by catalog allocations. Reads into unmapped
  guest pages still fault; API null pointers and PPC stores through zero
  remain invalid.
- Mixed Mode 68k Sound Manager callbacks share Classix channels for channel
  creation, commands, status and double-buffer playback. Nested 68k-to-PPC
  callbacks are limited. Direct 68k volume changes do not update output gain.
  68k callbacks have a 20-million-instruction limit; long sound callbacks can
  starve cooperative VBL scheduling despite music buffering.
- Custom 68k LDEFs can draw and receive selection, initialization and disposal
  messages, but only a limited set of Toolbox traps is bridged. Custom 68k WDEF
  lifecycle state, tracking/zoom actions and hit testing beyond the host frame
  remain incomplete.
- Mixed Mode alert sound descriptors and dialog callbacks are unsupported.
  Consequently, 68k user-item and modal-filter callbacks are not supported in
  a Classix PPC dialog.
- PPC toolbox trap targets and patches are not connected to standalone 68k trap
  dispatch. The mapped callback bridge also lacks the complete PPC and 68k
  window-record layouts.

### Standalone 68k

- Automatic screen-fitted presentation requires integrated windows; the
  separate desktop viewer does not switch modes based on Classic windows.
- Classic 68k SANE support covers core Pack4 arithmetic and conversions, not
  the complete numerics package. Decimal-to-binary conversion supports single
  and double destinations only; binary-to-decimal, scaling, next-after and
  halt callbacks are unavailable, as are Pack5 transcendental
  operations; unsupported selectors and enabled exception halts fail
  explicitly.
- Classic 68k `CODE` resources are identified only in native resource forks
  of files with empty data forks. The opt-in Musashi loader provides bounded
  Memory, Segment, Resource, QuickDraw, Window, Menu, Event, TextEdit, Dialog,
  File, Sound and Gestalt subsets, with the detailed exceptions below. Trap
  lookup exposes callable stubs only for supported traps; restricted callback
  execution does not support patched trap dispatch.
  Sound Gestalt queries report the installed
  PCM and double-buffer output capabilities.
  `CountResources` counts open-map entries without loading them, and
  `GetIndResource` selects them by one-based index regardless of `UseResFile`;
  enumeration of Leopard-backed System cursors is not supported.
  `GetResInfo` reads IDs, types and original byte-string names from resource
  metadata without loading the data, including for empty handles.
  `PrGlue` supports `PrOpen`,
  `PrClose`, `PrError`, `PrSetError`, `PrintDefault`, `PrValidate`, `PrStlDialog`
  and `PrJobDialog` failure paths only: no printer driver is modeled, print
  records are left unchanged and no printing output is produced.
  `OpenResFile` opens native resource forks read-only through Leopard's Classic
  filename resolution, including MacRoman names and relative colon paths.
  `CreateResFile` uses Leopard's `HCreateResFile`; unlike Classic
  `CreateResFile`, it does not check the boot-volume root and System Folder
  along `PBOpenRF`'s poor-man's search path for duplicate resource files.
  New maps become current; duplicate opens preserve the current selection
  and map order. `CloseResFile`, raw map handles and resource-file writes
  remain unsupported. `GetResource` searches the current and older open
  maps and the partial System cursor map. Counting and indexed lookup include
  every open map newest-first. With resource loading disabled, unloaded resources return empty handles;
  explicit `LoadResource` or a lookup after re-enabling loading fills the same
  handle. Compressed resources can be located but cannot be decompressed.
  Unlocked resource handles can move during compaction and reload into the
  same master pointer after purging.
  Resource-file references cover the virtual application fork and a partial
  System map containing only Leopard-backed monochrome cursors; other System
  resources and open files are unavailable through the Resource Manager.
  `GetCTable` separately bridges Leopard's built-in color tables.
  `MoreMasters` reserves fixed-size blocks in an implicit application-zone
  handle pool; allocation accounting covers the fixed arenas, but zone headers
  and custom zones are missing.
  `SetHandleSize` can relocate unlocked ordinary, resource and region handles;
  CODE resources and other manager-owned handles cannot be resized. `MoveHHi`
  cannot relocate handles toward the high end of the heap. The modeled heaps
  compact and purge on allocation pressure; pointers, locked handles, CODE,
  changed resources and bridge-owned manager storage stay pinned. Custom
  zones and grow-zone callbacks remain unavailable. System handles and pointers
  use a separate bounded arena rather than a complete system heap.
  Vertical retrace supports system-queue, zero-phase tasks only;
  legacy SoundBase PCM and volume changes reach Core Audio through the
  bridge, including driver-produced voice effects, but loading can
  cause underruns. Sampled 68k Sound Manager channels support uncompressed
  PCM, double-buffer refill callbacks and a limited command queue; default output
  volume affects sampled channels but not SoundBase. Other synthesizers,
  compressed samples, many commands and complete sound-hardware emulation are missing.
  Double-buffer refills still share the emulation/native-event thread, so host
  stalls can cause occasional short underruns despite continuous resampling.
  68k microphone input uses the host default device after macOS authorization,
  with PCM recording, metering, completion callbacks and pause/resume/stop.
  Only mono/stereo 8/16-bit PCM at 11.025, 22.05 and 44.1 kHz is modeled;
  input interrupt routines, driver-specific device info and direct-to-file
  recording remain unsupported. The Classic-style `SndRecord` panel uses fixed
  mono 22.05 kHz, 8-bit PCM with a 60-second or supplied-buffer limit, ignores
  initial quality/position hints, and is not a pixel-exact recreation of the
  original System dialog. Custom modal filters are unsupported. Completion callbacks wait
  until the guest resumes if capture finishes inside a native modal loop.
  `MaxApplZone` only supports the existing fixed, already-maximized arenas,
  not guest-defined application zones or limits.
  With the Leopard bridge, 68k File Manager traps (parameter-block opens,
  reads, writes, marks, EOF, info, catalog and volume calls, `HFSDispatch`,
  the FSSpec calls of `HighLevelFSDispatch` and `FindFolder`) run on Leopard's
  own File Manager, asynchronous requests included (they complete at once and
  then call their completion routine). `PBGetFCBInfo` by index and the Alias
  Manager's other 0xA823 selectors are not bridged.
  Without the bridge the file traps are stubs. 68k file traps don't go
  through the Classix filesystem service: they run on CarbonCore in the
  guest process, so they see the guest's file system with its home privacy.
  68k `HFSDispatch` working directories are local to the 68k runtime; indexed
  `PBGetWDInfo` does not enumerate working directories from other processes.
  68k `Eject`/`PBEject` cannot eject virtual or host media: a resolved volume
  returns `fBsyErr`, and no host disk is ejected or unmounted.
  Virtual references are checked against mounted volumes when allocated, but
  a volume mounted later could collide with an existing virtual reference.
  Leopard CarbonCore does not export the working-directory routines, so
  the runtime resolves directories through its guest File Manager bridge.
  Apple's
  [working-directory reference documentation](https://dev.os9.ca/techpubs/mac/Files/Files-85.html)
  describes the directory-ID override, and its
  [PBOpenWD documentation](https://dev.os9.ca/techpubs/mac/Files/Files-248.html)
  specifies reuse by directory and user identifier and the root-directory case.
  Non-hierarchical `OpenDF` (`0xA060`, selector `0x1A`) is dispatched separately
  from hierarchical `HOpenDF`, so it cannot forward stale `ioDirID` bytes into
  the Leopard bridge; hierarchical directory IDs remain intact. The
  `classic-runtime-test --open-df-directory` regression covers that boundary.
  `InitGraf` creates QuickDraw globals and an offscreen monochrome framebuffer;
  the optional QuickDraw bridge provides an offscreen 8-bit
  device, color conversion, single-pixel operations and monochrome-to-color
  `CopyBits` backed by a Leopard `GWorld`. It also supports scaled indexed
  1-, 2-, 4- and 8-bit copies with source-palette translation, plus direct
  RGB555 and xRGB sources. These paths support Boolean
  transfer modes and region masks. Pen-state operations, lines and
  rectangle, oval, rounded-rectangle and arc drawing support managed color
  ports with monochrome port patterns and standard Boolean pattern modes;
  fill operations also support explicit monochrome patterns. Color pixel
  patterns and highlighting are unsupported. `GetPixPat` can load supported
  `ppat` resources and `DisposePixPat` releases their reconstructed handles,
  but `PenPixPat`, `BackPixPat` and color-pattern drawing remain unimplemented.
  Region recording uses Leopard's
  recorder, with an exact exclusive-or fallback for `FrameRect` outlines;
  fallback recordings involving other primitives remain approximate.
  Color-port initialization and cleanup are supported for the virtual screen
  and validated application-owned 8-bit surfaces. Monochrome port setup,
  clipping, inline patterns and pen-state access are supported. The monochrome
  Window Manager port supports bridge-backed drawing with its own patterns
  and legacy foreground/background colors. Managed application monochrome
  ports support packed 1-bit drawing with validated live backing storage,
  even rowBytes, bitmap origins, padding and bit-accurate clipping. Unmanaged
  ports and non-current monochrome CopyBits destinations remain unsupported.
  `DrawDialog`, `UpdateDialog` and `ModalDialog` require integrated native
  presentation (`COCAINE_CLASSIC_INTEGRATED=1`); the desktop-viewer path has
  no dialog control renderer or modal interaction backend. Unsupported calls
  fail explicitly rather than returning an invented item selection.
  Resource-backed 68k alerts require integrated presentation and support
  buttons, static text, ICON and PICT items. Alert modal filters use the dialog
  callback path for pending updates and native item activations, not the full
  Classic event stream. Default alerts request the host system sound, but repeated
  requests may overlap. Other 68k Dialog Manager operations remain incomplete.
  Standalone 68k dialogs created through `GetNewDialog` or `NewDialog` support
  push buttons, checkboxes,
  radios, static/edit text, PICTs, monochrome/color ICON items and direct Pascal
  user-item drawing callbacks. Their modal filters receive native item
  activations only, not idle events or the full Classic keyboard/mouse stream.
  Modeless `DialogSelect`, caller-supplied storage and some custom control
  procedures are unsupported. `UpdateDialog` refreshes the entire dialog, and
  `ParamText` changes do not update existing text. Dialog TextEdit records and
  native fields synchronize at selection/modal boundaries, not after arbitrary
  guest TextEdit edits.
  `ProtectEntry` and `ReserveEntry` use Leopard for the modeled screen device;
  applying them to application-owned graphics devices remains unsupported.
  `PortSize` changes any valid current port record without resizing its
  backing surface; supported drawing clips to the port rectangle. Drawing on
  unmanaged ports remains unsupported.
  Managed screen-backed color ports support origin changes and local/global
  conversion, including when their port rectangle differs from PixMap bounds.
  The optional bridge supports resource-backed front-inserted windows with nil
  caller storage, retaining underlying windows and their visible regions.
  They share the framebuffer rather than independent backing stores.
  `SelectWindow` can move a managed window to the front, but arbitrary window
  ordering and background-window event routing remain unsupported. Updates
  and disposal are limited to the frontmost managed window.
  Nested updates and visibility or geometry changes during an update are
  rejected. `PaintBehind` clips damage through the managed window list and
  preserves content pixels; window frames remain unmodeled.
  Region handles support nonrectangular set operations, translation and
  hit-testing, but resizing is limited to owned handles and translations
  beyond representable coordinates are rejected. `ClipRect`, `SetClip` and `GetClip` support
  nonrectangular clipping for shape drawing, `CopyBits` and `SetCPixel`.
  Shape and line clipping is translated into a Leopard region; this does not
  provide window compositing.
  `SetEntries` updates the shared screen palette and accepts direct edits to
  the entries it updates. `MakeITable` also supports validated explicit
  tables and inverse-table handles at resolutions 3 through 5; other direct
  color-table edits remain unsupported.
  Opt-in `COCAINE_CLASSIC_PRESENT=1`
  displays the 8-bit screen and palette via Leopard's window server, but
  general drawing, custom cursor shapes and full Classic window management are incomplete.
  The optional `COCAINE_CLASSIC_INTEGRATED=1` frontend presents supported 68k
  windows and standard menus through AppKit, retaining host backing contents
  across guest occlusion and forwarding mouse and keyboard events. It is not
  full Classic window management: native movement/resizing changes guest
  geometry within the single modeled display. Native close-box clicks reach the
  guest as `inGoAway` events; other window-chrome hit testing remains incomplete.
  Standard title-less dialogs use borderless host windows with a separate
  visible outline. Tool windows remain independent and do not take an open
  document's key or main-window focus. Native activation may briefly change
  stacking until the next synchronization restores the guest's order.
  Window rows under the guest menu bar are not shown.
  Fixed-layout apps need not reflow their artwork
  after resizing; this mode does not scale it instead. Leopard programs have
  their own experimental `COCAINE_INTEGRATED=1` mode: each guest window is a
  native window showing the window's own backing store, with a Mac title
  bar for Cocoa and Carbon windows their program describes as titled. Custom
  windows that draw their own title bars (described as untitled) stay
  borderless and are moved by the guest's drag. Guest positions are kept
  inside the guest display (sized to the Mac's main screen), so a native
  window moved onto another screen or past an edge sits clamped in the
  guest; new windows over it are placed relative to it, but a guest that
  places a window relative to the screen puts it on the main screen.
  Minimizing is the Mac's alone: the guest still thinks the window is
  shown. Windows drawn straight to the display are cropped from the composed
  display, so another guest window overlapping them in the guest shows
  through. A captured display is shown aspect-fit on the main screen only,
  with no scale modes. `aglSetFullScreen` is still unimplemented. It needs
  Leopard's Python 2.5 in the system root for the window list. Guest
  window shadows are macOS's, not Leopard's. Because the guest's arrangement
  can still differ from the Mac's, a click on a part covered in the guest by
  another window first asks the guest to bring the clicked window forward,
  which can delay that click by a few frames. Standard Cocoa and Carbon
  menus are mirrored into the macOS menu bar without guest accessibility
  (Leopard's AX API can return `kAXErrorAPIDisabled`). Custom-drawn menus
  and legacy Carbon apps that handle only `MenuSelect` results rather than
  HICommands are not bridged. Menu changes made only by menu-opening
  delegates and Carbon menu-opening events are not requested yet; ordinary
  Cocoa validation runs before publishing. Apps without a bridged menu tree
  have only the host Quit menu.
  Focused native/runtime regressions cover menu state and selection, input,
  retained content, host geometry and resize update events, close requests,
  guest-driven secondary-window disposal, real bridged window-local drawing
  and automatic window-picture updates,
  and real VBL SoundBase output through the
  stored tracking callback. The callback owns its memory bridge by value to
  avoid a setup-scope lifetime fault.
  The bridged desktop follows the session display size and shared viewer
  scaling instead of being fixed at 640x480. A 2560x1600 regression checks
  screen/device bounds, drawing at the far corner and SoundBase isolation;
  displays exceeding the fixed 24-bit framebuffer arena are rejected.
  Without the bridge, `InitFonts` has no system font or font rendering.
  With the bridge, font lookup, metrics, style changes, `StringWidth`,
  `DrawString`, raw-buffer `DrawText` and application PICT drawing use Leopard's implementations.
  Leopard text drawing does not provide a guest `FOutFontHandle`; `SetFontLock`
  stops unless it names an actual guest font resource.
  ScriptUtil supports `StyledLineBreak` and `DrawJust` using Leopard text layout
  and justified drawing, including raw buffers longer than Pascal strings.
  Other ScriptUtil selectors remain unsupported and stop explicitly.
  Monostyled TextEdit supports basic editing, drawing and drag selection with
  the bridge; double-click word selection approximates MacRoman and already
  completed mouse motion cannot be reconstructed. Styled TextEdit creation,
  style-scrap insertion, drawing and scrolling use Leopard's TextEdit renderer.
  General styled interaction, direct styled-record access, styled clipboard
  transfer, other TEDispatch selectors and hooks remain unsupported. Integrated-mode scrap
  shares MacRoman text with the host and other Classic formats with this bridge.
  Other host formats and disk scrap are unsupported; nonintegrated scrap requires
  an explicit process-local opt-in.
  The remaining Classic text APIs are incomplete.
  `InitWindows` initializes a monochrome port and desktop regions; changed
  screen bitmaps and monochrome presentation are unsupported. Without the
  QuickDraw bridge, `GetNewCWindow` validates application `WIND` resources and
  cannot create a window. With the bridge, screen-backed windows can be
  created from direct `NewCWindow` or `NewWindow` arguments or a `WIND`
  resource, with nil or validated caller-supplied storage and insertion at
  the front, back, or behind a managed window. Caller storage outside the
  A5 world, an allocated pointer block, or the live stack is unsupported;
  caller-supplied dialog records remain unsupported. `NewWindow` and
  `GetNewWindow` use the color-window path; true monochrome window records
  are not implemented.
  68k `NewControl` supports standard button, checkbox, radio and scrollbar
  records but does not draw or track standalone controls. Custom definitions,
  standalone popup controls and direct disposal of dialog-item controls are
  unsupported; `KillControls` cannot remove dialog-item controls.
  Some later ordering and operations on older windows,
  window-local backing, complete visibility/activation behavior and independent
  compositing remain unsupported. Structure and content regions both use the
  content rectangle; window-definition borders and title bars are not modeled.
  `PaintBehind` repaints the exposed desktop and invalidates visible content
  from the specified managed window backward without erasing it; window
  decorations, desktop hooks and color desktop patterns are unsupported.
  `CalcVisBehind` recalculates visibility for the single managed window;
  multiple-window occlusion and recalculation during `BeginUpdate` are unsupported.
  In a headless Leopard PowerPC probe, showing a native `NewCWindow` generated
  activate and update events whose messages were its PowerPC window pointer;
  hiding it generated a deactivation event. Its window regions were in global
  coordinates, while its port bounds were local. Those pointers and regions
  cannot be passed directly to the separate 68k address space.
  Menu bars and mouse tracking use standard application resources and an
  approximate host font. Custom definitions, scrolling menus, menu colors and state changes to
  items above 31 are unsupported.
  `AppendMenu` stores item icon and style metadata but the menu renderer does not
  fully display those attributes.
  `FindWindow` recognizes the menu bar, visible managed window content in
  front-to-back order, and native integrated close-box clicks, but not other
  window chrome.
  `AppendResMenu` handles named resources other than fonts and desk accessories;
  font-specific processing and desk-accessory execution are unsupported.
  `Gestalt` reports a virtual Mac OS 9 target for `sysv`, not an installed
  System file or complete OS 9 compatibility, and a virtual New World Mac
  model (406) for `mach`. PPC Classix reports `0x0220` for its implemented
  Color QuickDraw subset; this does not imply that every QuickDraw routine is
  implemented. The 68k runtime reports `0x0220` only when the Leopard Color
  QuickDraw bridge is active; otherwise it reports the partial monochrome
  implementation. Most other selectors are unsupported.
  TextEdit and Dialog Manager support remain incomplete. Alert dialogs support
  buttons, static text and pictures, but not custom modal filters; the direct
  68k `ErrorSound` callback path is supported. Mixed Mode alert callbacks
  remain a separate limitation.
  68k Standard File supports standard and legacy open/save selectors, but
  custom dialogs and hooks are unavailable. The macOS panel checks Classic
  file types and file-filter callbacks after selection rather than hiding
  ineligible files. File-filter callbacks have the same limited trap support
  as other nested 68k callbacks.
  Cursor hiding and showing and `SetCursor` record updates are supported.
  `HiliteWindow` records guest highlight state without selecting the window;
  native title-bar highlighting still follows host focus.
  Integrated windows and the viewer display monochrome and color shapes, with
  monochrome inverse pixels approximated as black.
  `EventAvail`, `GetNextEvent`, `WaitNextEvent`, `OSEventAvail` and `GetOSEvent` support a bounded low-level guest
  queue, generated window activation and update events and, with
  presentation enabled, Leopard mouse and keyboard events and
  polled state. `GetMouse` only supports screen-backed ports; low-memory mouse
  state is not updated between polls. Activation coalescing is approximate.
  Event ordering across both queues, other
  window event generation and routing, high-level events, desk-accessory processing
  and alarms are missing.
  `FlushEvents` handles both queues, treating guest entries as older than
  presenter input; presenter ordering and arrivals can affect results.
  `SwapMMUMode` masks CPU data accesses in 24-bit mode, but tagged trap
  pointers and instruction addresses are not fully supported. Sound channel
  disposal without `quietNow` is unsupported while busy, and queued commands
  do not block when the channel queue is full. One-shot buffer playback ignores
  instrument loop points. Instrument looping and general
  Sound Manager calls, including `SndPlay`, remain incomplete.
  Releasing changed resources or loaded CODE segments is unsupported. The
  runtime does not implement every Classic startup ABI, automatic data
  initialization path, trap, manager call or UI convention.
  Palette allocation and restoration
  remain incomplete; animated or explicit indexed foreground and background
  drawing stops explicitly. Palette-driven window updates cover changes made
  through palette activation on the modeled display; system palette resources
  are unavailable, and several PaletteDispatch operations remain unsupported.
  Full application and playthrough compatibility is not verified. 8-bit
  `GWorld` allocation and drawing
  are supported with default or custom color tables, but other depths,
  complete font/text support, other window events and full Window
  Manager behavior remain blockers.
  In a headless 1280x1024 cocaine session, Leopard's PowerPC and i386
  QuickDraw both created an 8-bit offscreen `GWorld`, preserved indexed red
  and blue pixels, and copied them correctly to a 32-bit `GWorld`. The main
  display device reported 32-bit depth. Synthetic 68k guests exercise the
  virtual device and synchronize individual red and blue pixels with the
  PowerPC world, translated and interpreted.

### Application-specific evidence

These are point-in-time application checks, not general compatibility
guarantees; the limitations above remain applicable.

#### Snood 2.1 (Classix PPC)

- Snood reached offscreen buffer creation past `RectRgn`. Its fallback 8-bit
  PixMap allocation adds eight bytes to the `NewPtr` result; startup then
  passes that shifted `baseAddr` directly to `DisposePtr`, unlike normal
  teardown, which subtracts eight. PPC `DisposePtr` now rejects this with
  `MemError = memWZErr` without releasing memory, instead of terminating with
  a host exception. This does not repair the application's mismatched
  allocation/disposal, and startup beyond that change remains unverified.
  In the startup trace, `NewPtr(0x1110)` at LR `0x249fc` returned
  `0x5d4b0c`; the add is at PPC `0x24a14`, and the erroneous disposal passes
  `0x5d4b14` at LR `0x2827c`. Normal teardown subtracts eight at `0x25268`
  (code section loaded at `0x9000`).

#### EV Nova 1.0.0 (Classix PPC)

- The game initializes its registration tool on 10.5.6 with
  `F_PREALLOCATE` implemented. The tested installation's unregistered trial
  reports a scenario checksum mismatch; whether the files or the environment
  cause it is not established. Do not bypass the game's registration or
  integrity checks.

#### Escape Velocity (Classix PPC)

- A staged Escape Velocity launch passed its
  initial file lookup, dialogs, `CopyBits`, `GetPixPat`, `GetCIcon`, `p2cstr`,
  `GetEOF`, `EqualString` and `SetFPos`. Its ALRT/DITL trial notice now waits
  for and accepts the user's choice. The user verified the main menu's
  background colors and button-animation placement after the shared
  bitmap-backing and palette-index fixes. The user also verified corrected
  loading colors, acceptable menu responsiveness, audible button sounds and
  working dialog text entry. After audio interpolation corrections the user
  reported clear button sounds. Startup passes `FSpDelete`, a handle tail
  read and PPC `fneg.`. `SFGetFile` now has a Standard File picker
  with synthetic File Manager and native IPC/UI regression coverage. Standard
  File dialog hooks explicitly cancel; custom dialogs remain
  unimplemented. Alias records now use Leopard, but gameplay remains unverified.

#### Additional local application startup checks

- Crystal Quest 2.2.5M (68k) passes dialog/palette initialization,
  `NewPixPat`, `MakeRGBPat`, `MovePortTo`, `FillCRect` and `SetPortBits`.
  It uses a 180-pixel-wide monochrome bitmap with a 22-byte stride, so adjacent
  rows overlap. `EraseRect` and black-on-white `srcOr`/`srcBic` text support
  that layout; other drawing operations remain limited. It next reaches
  `SetFontLock` (`0xa903`), but the Leopard font bridge does not expose a font
  handle whose purge state can be controlled. This is not a boot
  claim.
- Crystal Crazy 1.0.3 reaches `DrawDialog` in desktop mode, which requires
  integrated presentation; an integrated launch previously reached `Eject`
  (`0xa017`). The trap now refuses to eject host-backed volumes, but the
  application has not been rechecked. There is no removable-media backend.
  Mario Teaches Typing 1.3.1's Alert filter now has a shared callback
  implementation, but its integrated interaction remains unverified.
- PPC SimTower passes offscreen `SetPortBits` and several shared WDEF drawing
  operations. Classix models the auxiliary window list using System 7's default
  color table; the original system's user-selected table is unavailable.
  `SetWinColor` updates the shared table and content color, but native standard
  frames do not yet render its frame colors. A headless rerun passes WDEF
  callback `GetMainDevice` (`0xaa2a`), a window-title access, `RectInRgn` and
  `PenSize`. A corrected PPC stack argument and support for a nil dialog item
  list also let it pass a failed `NewDialog`. It remained alive in a 20-second
  headless run; interactive use has not been verified.
  Leopard's PPC HIToolbox exports `GetWindowContentColor` and theme color APIs,
  but not `GetAuxWin` or `SetWinColor`; these APIs do not expose a Classic
  window color table. Broader WDEF compatibility remains incomplete. Terminal
  Velocity Demo's QuickTimeLib imports now have a bridge to the persistent Leopard
  helper, including FSSpec access, movie/controller lifetime and GWorld frame
  publication to the captured Classix port. Real-movie helper and bridge tests
  exercise advancing frames; the application has not been rechecked and its
  staged copy lacks its movie directory. Controller event/actions and QuickTime
  exports beyond the implemented subset remain unsupported, rather than stubs.
- PPC Wolfenstein 3D 1.0.2 advances past a null-window `CalcVis` host crash
  and the callback allocation, stack-overflow, handle-state and resource-release
  blockers. Bounded runs stay alive, but usable UI/input is not verified.
- A local Spaceway 2000 copy exits after a failed resource-file open and a
  missing alert. Its source resource map is zero-filled, so this damaged
  input is not evidence of a working launch or a newly identified runtime bug.
- SimCity 2000 also passes a callback alias collision that shadowed live driver
  code with zero-filled stack memory. Bounded PPC Snood and SimCity launches stay alive, but main-window
  usability and input were not verified in this sweep.

#### Movod II (standalone 68k)

- Movod II's resource map contains both empty `DREL` 0 references and a first
  reference used by Leopard's ID lookup. The inspector now preserves and
  validates the duplicate references in map order instead of rejecting the
  fork for containing them. Its `ModalDialog` path reaches the integrated
  presentation boundary in the desktop mode, where dialog interaction remains
  unavailable; integrated behavior is not established as full gameplay.

#### Asterax (standalone 68k)

- A staged Asterax startup exposed an `OpenDF` argument-boundary problem:
  the non-hierarchical selector forwarded stale `ioDirID` bytes, producing
  `fnfErr` for an existing scores file. A debugger probe that cleared that
  copied field allowed the open, but the subsequent read still failed, so the
  observation did not establish startup compatibility. The dispatch fix is
  covered by a focused directory-ID regression; broader Asterax startup remains
  unverified.

#### MacPlay (standalone 68k)

- Musashi's Darwin `setjmp` saved the signal mask on every single instruction
  step, making MacPlay's intro fades and picture decode about one second
  slower. Building Musashi with `_setjmp`/`_longjmp` removed those per-step
  system calls and avoided a measured roughly 3.5x slowdown. This is a
  performance observation, not a gameplay or full-application compatibility
  claim.

#### Widget Workshop (standalone 68k)

- Widget Workshop 1.0 now initializes its below-A5 globals using `CurStackBase`
  and passes its `Gestalt('proc')`, `HasDepth`, `GetCTable` and `SetPalette`
  setup, Printing Manager initialization, resource counting and deferred
  `GetIndResource` lookup, `GetResInfo`, `GetString`, `OpenResFile` and
  `NewGWorld` with an explicit 8-bit color table. `PaintOne` (`0xa90c`) now
  supports the desktop and modeled single-window content. Widget disposes
  its temporary region immediately before `PaintOne(nil, region)`; shared
  legacy compatibility paints from unreclaimed region bytes with a warning.
  It does not revive the handle or permit use after heap recovery or reuse.
  Widget now boots to its title/menu screen in integrated mode after shared
  `ForeColor`/`BackColor`, screen PixMap access and direct-PixMap destination
  support. `0xa863` is `BackColor`; `ClosePort` is `0xa87d` and was already
  supported. Its startup music plays (see how-it-works, 68k exception
  vectors); gameplay remains unverified; compressed `csnd` resources are
  unavailable. Its configuration dialogs exercise a live item list at
  `DialogRecord +156`, `Get/SetDialogItem`, user-item drawing, radio values and
  the dialog TextEdit handle. The Sound Switch DLOG/DITL pair contains two
  user items and radio groups, while Recorder adds a Record a Sound button.
  These observations motivated shared support; no Widget-specific resource IDs
  or fabricated microphone samples are special-cased.

#### Mario's Game Gallery (standalone 68k)

- Mario's Game Gallery requires Color QuickDraw 1.2 and an 8-bit display.
  Its initial QuickDraw `0x0200` response found the virtual 8-bit device, but
  the application then hit a separate `0x0220` minimum-version check and its
  QuickDraw 1.2 alert. A diagnostic-only forced 1.2 response passed those
  checks and several startup traps, including `PaintBehind`, `CalcVisBehind`
  and restoration of the nil current port, before reaching `GetNewCWindow`
  (`0xaa46`). It requests application `WIND` resource 129 with nil window
  storage and insertion in front; the resource describes an initially
  invisible window. Synthetic bridge tests cover creating and showing that
  kind of screen-backed window, but not the Mario startup path. The runtime
  now reports the bridge-backed version and supports one `WIND`-resource
  window. The latest headless Mario launch passes palette,
  initial window calls, offscreen drawing, window updates and initial menu
  operations, `HideCursor`, `SetHandleSize`, palette conversion and activation,
  `WaitNextEvent`, `GetWRefCon`, `MaxMem`, an empty `CopyBits`, `PaintBehind`,
  `CalcVisBehind`, `InsetRect` and the window-region operation. Mouse clicks,
  cooperative `Delay`, `RecoverHandle` and `SetCursor` now allow selecting
  Checkers and reaching its game intro. `EmptyRect` fixes the subsequent
  startup trap failure; rectangle region recording now preserves the hole
  around the window instead of painting over its background. A bounded
  headless launch verified the intro, team selection, name confirmation and
  complete Checkers board, and an attempted illegal move received the game's
  rejection message without crashing. About-menu opening and click-to-dismiss
  were also verified twice after implementing `BitTst`, resource picture
  lookup/drawing, temporary window lifecycle and QuickDraw font/text calls.
  Go Fish's missing `PurgeSpace`, `CompactMem` and `PurgeMem` entries are now
  handled with the application/system register ABIs. A bounded 88-second
  replay reached the card table, completed the opening turn and received
  a "Go fish!" response to a player card request without crashing.
  `PurgeSpace` includes eligible purgeable allocations without modifying them.
  `CompactMem`, `PurgeMem`, `MaxMem` and allocation pressure now compact/purge
  the modeled heaps while preserving locked and pinned storage.
  A subsequent 90-second replay with these operations enabled verified a player
  card request and transfer (Mario's card count decreased while the player's
  increased), without heap warnings or a crash.
  Mario's MDRV startup path has produced music and voice PCM; loading can still
  cause underruns.
  Window movement now preserves local coordinates, and creation/resizing/movement
  leave application clipping intact. A bounded 35-second replay exercised Hide
  Background and restoration without cropping the artwork; pixel checks verified
  all four border edges, including the previously masked top and left.
  Those border checks did not verify desktop repainting. Hiding and disposing
  windows now repaint exposed desktop pixels; a separate 34-second menu replay
  verified the background changing from black to the gray desktop and back.
  The application retains its static Hide Background label in both states.
  Full gameplay is not verified.


## Other gaps

- Only programs made for Mac OS X 10.5 and earlier run: the guest's
  libraries and dyld are Leopard's. Most 32-bit Intel programs from after
  2009 (StarCraft, Warcraft III's current client, TI Connect, games built
  with GameMaker) need 10.6 or later and carry load commands Leopard's dyld
  stops at (`LC_DYLD_INFO_ONLY`, `LC_LOAD_UPWARD_DYLIB`, `LC_MAIN`). cocaine
  refuses them up front, naming the version from `LC_VERSION_MIN_MACOSX`,
  on stderr and in an alert (`CFUserNotificationDisplayAlert`; none with
  `COCAINE_NO_VIEWER`, so headless runs never wait on it).
- Activity Monitor refuses to start ("incorrect file permissions"): its
  `pmTool` helper must be setuid root, and the process list it would read
  doesn't exist here anyway. Disk Utility opens but its DiskManagementTool
  dies.
- About one run in a hundred, the Intel Python threads test
  (tests/guest/threads.py) hangs with four threads contending for one
  `threading.Lock`. Leopard's pthread mutex hands itself on through
  "owner switching": `pthread_cond_wait` marks the owner -1 and signals
  the mutex's semaphore, which it reads only after releasing the mutex's
  spin lock. In the hang, the next locker waits, spin lock held, on the
  mutex's semaphore (0x5b03), while the thread that released it signalled
  another (0x7203): a wake-up went to the wrong semaphore. Whether a
  translator ordering problem or Leopard's own race, it is not settled.
  `COCAINE_FAULT_MEM=esp:64,@<mutex>:48` with `kill -INFO` shows it.
- Network reachability lookups work for the tested IPv4 and IPv6 addresses
  on both CPUs, but PowerPC route translation only supports lookup writes
  and ordinary reads and writes; other routing messages and APIs are not
  fully translated. A headless PowerPC Safari 3.1.2 startup loaded its error
  page for the default URL; the cause has not been established. The DNS fallback reads the host's
  resolver file on each open, but that file does not describe every macOS
  VPN or split-DNS configuration. It does not make the missing guest file
  visible to `stat`, and old TLS implementations may not work with modern sites.
- Halo Demo's PEF version reaches gameplay with ARB assembly programs and
  generic vertex arrays. Foliage renders after fixing stale vertex attributes,
  and the launcher preset fixes the radar's missing minification filter.
  Preserving the cursor position during keyboard events fixes the camera
  jumps reported when holding a movement key through respawn. The same
  launcher preset fixes dark gun-smoke blocks by limiting compressed
  textures to their supplied mip chain, keeping their mipmapped filters.
  The radar, respawn input and smoke fixes were confirmed after restarting.
  The launcher also enables the preset for full Halo and 32-bit Intel
  Halo/Halo Demo; those versions have not yet been verified in gameplay.
- Ghost Recon Demo's extensionless app bundle is recognized and loads via
  LaunchCFMApp. With volume metadata fixed it gets past its installation
  check and reaches its menu using the AGL and GLU hooks. The checked
  10.5.6 PowerPC virtual display now offers real 640x480 modes at 16 and
  32 bits, so its menu no longer draws into a corner of an 800x600 surface.
  The launcher retains its 800x600 starting display as a compatibility
  default. The user confirmed that gameplay displays after the larger
  mode switch was fixed.
- Leopard's PowerPC Chess accepted several moves with spoken announcements
  and computer replies in a headless check. Pixel-format requests are not
  enforced, and speech recognition could not launch.
- AppleDouble resource forks are exposed read-only from temporary files when
  native metadata is missing. Their file descriptors do not retain the
  original fork's path, and writable sidecar forks are not supported.
- Virtual display mode switching is tracked only for the checked 10.5.6
  PowerPC CoreGraphics implementation. 8-bit modes and modes exceeding the
  window server's shared framebuffer are not supported.
- The viewer follows the guest display, not an individual game's window.
  Ghost Recon Demo's AGL drawable has no associated Carbon window, so it
  must fall back to the display mode rather than a window's bounds.

- Some Mach port rights are never released: rights that arrive with
  requests from other processes, IOKit's registry and iterator ports, and
  the ports of threads that have ended. That only adds up over hours of
  heavy system traffic.

- OpenGL and OpenAL pass through for both CPUs, but only the
  functions used by the games tested so far: much of OpenGL 1.x, some AGL,
  CGL and GLU calls, and OpenAL 1.1's playback calls. Another game will want others, which
  announce themselves on the first call ("... is not passed through to the
  Mac yet"). ARB vertex and fragment programs are advertised for Halo, but
  some of their entry points remain unsupported. AGL and CGL pixel-format requests are logged but not enforced: the
  existing fixed accelerated format is used instead. CGL fullscreen draws
  into the captured guest display (Postal 2's animated intro and menu render).
  AGL fullscreen (`aglSetFullScreen`) isn't done, so AGL games have to
  use a window or DrawSprocket instead. DrawSprocket runs as guest code;
  Ghost Recon Demo uses it to select the virtual display's 640x480 menu
  modes, and Marble Blast Gold can switch to fullscreen and back on the
  checked 10.5.6 PowerPC libraries. Its depth-search loop is corrected in
  memory so 32-bit requests do not select a 16-bit mode.
- Sound comes out of one stereo 44.1 kHz device, with no input. The guest's
  Component Manager finds no components at all under cocaine (why is not
  known yet); the output units are supplied instead, but other components
  (Sound Manager's, QuickTime's codecs) still can't be found.
- OpenGL games are held to 120 frames a second by default (`COCAINE_GL_FPS`). Past
  the screen's refresh, each
  frame only costs power, twice, since the guest's window server composites
  each one. If experimental 2x UI drawing is explicitly enabled, a game's
  window is enlarged by the emulated window server every frame, which was
  most of what it cost while playing
  (about a quarter of a core on PowerPC, two fifths on Intel, for Marble
  Blast's 800 x 600).
- Leopard's 2x drawing was never finished: Carbon programs that don't ask
  for it, Marble Blast among them, are drawn at 1x and enlarged, which looks
  as it did before, only bigger. All programs now default to 1x; viewer-side
  enlargement preserves coordinates but cannot add detail to bitmap artwork
  or fonts. OpenGL still renders at guest drawable resolution, not at a
  separate Retina resolution. SDL 1.2's QuickDraw driver mixes point and pixel
  coordinates at 2x,
  which can leave software windows blank. Forcing COCAINE_UI_SCALE=2 can
  bring this back; the default fixes Postal 2's startup warning. Snes9x HQ!
  uses a 1280x800 display with 1x UI scaling and doubled viewer pixels because
  its game window is partly off-screen at 2x.
  Postal 2 uses a smaller 1024x768 guest display and doubles pixels in the
  viewer instead, enlarging the menu without enabling that broken drawing mode.
- A default button's blue pulse stuttered at 2560 x 1600 with 2x UI drawing: measured
  on 2026-11-20 in VLC's Open Source dialog (PowerPC), the button gets a
  new picture about twice a second, in step with the text cursor's blink,
  where at `COCAINE_DISPLAY=1280x1024` it gets about thirty and pulses
  smoothly. The guest's display memory and the viewer's file agree, so the
  copy to the viewer isn't it; a hook on `CGXFlushWindow` changed nothing.
  The two runs differ in size and in 2x drawing (`COCAINE_UI_SCALE`), which
  weren't told apart; 2x is suspected, with the button redrawn only when the
  main thread next wakes. The default is now 1x on a logical-sized display;
  the original combination has not been rechecked.

- Guest pages are 4 KB and Apple Silicon pages are 16 KB, so guest memory
  protections are tracked but not enforced. The exception is the zero page,
  which is arranged to have a host page to itself: null-pointer accesses
  fault as they should.
- A task port sent to another process can answer some kernel calls, including
  shared-memory mapping and `pid_for_task`, but not all of them (reading
  another process's memory, for example).
- IOKit has almost no devices: most searches come back empty. There is a
  power-management root that never announces sleep or wake, and an input
  system with one mouse and one keyboard's worth of events, fed from the
  viewer. Mounted disk images and optical media have only the minimal CD
  registry entries needed for detection; raw disc commands, eject and media
  notifications are not emulated. No display device: the window server makes
  do with a virtual one.
- The guest's display is one desktop in a host window (a conventional mode
  fitting the host's logical desktop unless `COCAINE_DISPLAY` or a game
  default says otherwise),
  with no pointer of its own drawn on it. Nobody is logged in to the guest
  system: the login window sets the session up and stops there.
- The Intel translator leaves MMX, string moves, 16-bit operands and the
  rarer SSE instructions (packs, saturating arithmetic, shifts by a
  register, the SSE3 extras) to the interpreter (about 65 million
  instructions a second on an M4), so code made mostly of those is no
  faster than before. x87 arithmetic is done in software at its full 80
  bits, so `long double` code gains little from translation. The SSE
  registers are loaded and stored around every instruction that uses
  them, which is most of what a floating point loop now costs.
- Neither translator ever frees what it has translated. Each has room
  for 128 MB of ARM64 code, which is a lot of program; past that, new code
  is interpreted. The less common AltiVec and floating point instructions
  are handed to the interpreter one at a time, so code that is mostly
  those runs no faster than before.
- The viewer's macOS clipboard bridge handles plain text, RTF, HTML,
  TIFF/PNG/JPEG images and file references, not other clipboard formats such
  as RTFD attachments. Staged folders reject
  absolute or parent-relative symbolic links; headless runs have a guest
  pasteboard but no host bridge.
- The daemons start afresh with each run that needs them, which costs a
  second or so every time.
- `task_for_pid` finds guest processes in the same session once they have
  registered their task ports, and accepts only the caller's own task port
  as its first argument. A spawned process may not have registered yet when
  `posix_spawn` returns; an exec replaces its guest task port.
- Each run of cocaine is a session of its own, with its own daemons: two
  apps started separately can't see each other.
- A guest's own crash (a bad memory access, an illegal instruction) always
  ends it with cocaine's report. A handler the guest installed for that is
  not called.
- A signal that lands in the instant between cocaine checking for one and a
  system call starting to block waits until that call returns. `sigsuspend`
  is exempt: it is exact.
- `ps` and `top` don't work (no process list `sysctl`).
- A guest that ends by a signal it sent itself for a crash (`abort`) exits
  with status 128 + the signal number rather than dying by the signal, to
  keep this Mac from writing a crash report about cocaine each time.
- A shared file mapping is really shared when the guest lets the kernel pick
  the address and the file offset is a multiple of 16 KB. Otherwise, and for
  all private mappings, the guest gets its own copy of the file's bytes.
- Memory shared by passing a port can be mapped at an address of the
  guest's choosing only if that address sits the same distance into a host
  page as where it came from (which is how the window server uses it).
- A few Intel system programs (the font server and the login window among
  them) are encrypted on disk, and decrypting them takes keys that come
  from an Intel Mac's hardware (see "What you need" in the README). Without the
  keys those programs can't run and Intel apps get no windows. Their
  PowerPC halves are not encrypted.
- Now and then a system daemon crashes while a session is starting (seen
  once with the Intel directory daemon). It is started again, and nothing
  waits on the window server's session for more than 25 seconds, but the
  cause isn't found.
- x87 arithmetic is exact 80-bit, but its transcendental instructions (`fsin`,
  `fyl2x` and friends) are computed in double precision, so their last few
  bits differ from a real x87.
- Floating point exception flags are not tracked, and neither are the
  flush-to-zero modes of SSE and AltiVec. `rcpps`, `rsqrtps` and AltiVec's
  estimate instructions return exact results where real CPUs approximate.
- The importer skips files that are hard links to other files (manual pages
  and a few tools such as `/bin/ln`), because this folder doesn't allow
  creating hard links.
- Guests can't launch other apps through Launch Services: loginwindow's
  `LSOpenApplication` calls fail with -10827, so there is no Dock, Finder or
  SystemUIServer (on hold, by the user's choice, 2026-11-19). The desktop
  picture the Dock would draw is drawn by cocaine instead.
- Launch Services can't save the user's copy of its database: its `lssave`
  helper can't work out the user's cache folder (the lookup is in
  CarbonCore, not yet understood), so it writes to an empty path plus `~`,
  which lands in the system root as `sysroots/10.5/~`. Harmless: the
  database is built again in memory on each run.
- A few file system calls Leopard's libraries make while saving and copying
  are not there yet. Each is logged once as "unimplemented system call" and
  fails with "not supported".
  - `fsetxattr` (237): `NSString writeToFile:atomically:encoding:error:` and
    TextEdit store a text file's encoding as an extended attribute. The file
    is written without it. Extended attributes are also listed as none and
    read as absent.
  - `chmod_extended` and `fchmod_extended` (282, 283): `copyItemAtPath:`
    uses them to give the copy its source's permissions and access control
    list in one go. The copy is made and has the permissions (checked);
    whether a list on the source reaches it is not checked. The C library's
    `acl_set_file` family is built on them too, so a guest can set a list
    only through `setattrlist`, as Carbon does. The `stat_extended` family
    still reports every file as having no list; `getattrlist` reports the
    real one.
  - `exchangedata` (223): only Carbon's `FSExchangeObjects` uses it, and it
    fails. Cocoa's saves don't need it: they go through
    `FSPathReplaceObject`, which renames. On an APFS disk Carbon answers -50
    by itself without asking the kernel; on HFS+ it asks. Swapping the two
    names (`renamex_np` with `RENAME_SWAP`) would not be the same thing:
    `exchangedata` swaps the contents and leaves each name with its file ID,
    and which file a guest's FSRef names after a swap of names hasn't been
    checked.
- Open and save panels are this Mac's file picker (how-it-works.md, "Open
  and save panels"); Leopard's own is never built. What that leaves out:
  - Carbon file dialogs (Navigation Services) aren't shown. The program is
    told the person cancelled, where it used to die. A stand-in needs the
    reply record built (file references in an Apple event list) and the
    program's event callback called.
  - The panel's delegate isn't asked anything: `panel:shouldShowFilename:`,
    `panel:isValidFilename:` and `panel:userEnteredFilename:confirmed:` are
    never called, so an app that greys files out or checks names itself
    doesn't get to.
  - An accessory view (TextEdit's encoding menu, an export format's
    options) is kept alive but never shown: its controls stay as the app
    left them.
  - iCloud Drive and `~/Library/CloudStorage` can't be picked. They are
    inside the real Library, which guests don't see; the picker says the
    app can't reach that place. Letting those two folders through is a
    small change to `private_home_path` and bends the rule that guests
    never touch the real Library.
  - A disk the guest's volume list doesn't hold (one not under `/Volumes`)
    is refused too, and so is one of this Mac's top-level folders picked as
    a folder.
  - The helper is a child of the guest's process. A guest that waits for
    "any child" could collect it (cocaine then takes it as gone), and a
    guest with a SIGCHLD handler sees one signal more per panel. Leopard's
    Foundation waits for its children by number, so nothing on hand does.
  - The asking thread waits for the answer. Its own signal handlers run
    after the panel answers, and the menu title a key shortcut lights up
    (File, for Command-O) stays lit while a modal panel is up.
  - An app that puts the panel on the screen itself (`makeKeyAndOrderFront:`,
    its own modal session) gets an empty window.
  - Only AppKit 10.5.0's method names are proven. If another build lacks
    one, nothing is taken over, a warning names it, and Leopard's own panel
    is what the app gets: the file browser stays blank and the program dies
    in `DASessionScheduleWithRunLoop` (no disk arbitration daemon).
