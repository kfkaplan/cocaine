<h1 align="center">cocaine</h1>

Runs old Mac programs on Apple Silicon Macs - PowerPC apps - the kind Rosetta 1
used to run - and 32 bit Intel apps (the kind macOS dropped in Catalina)

IT IS NOT a virtual machine, and there's no old system to boot... Cocaine loads
the program into an ordinary Mac process, translates its old CPU's code to
ARM64 as it goes, runs Apple's own Mac OS X 10.5 Leopard libraries and system
daemons alongside it, and answers their requests to the old kernel itself.
The guest system's screen appears in a window on your Mac.

![Marble Blast Gold running under cocaine](docs/first-marbleblast.png)

## What works

- **Apps with windows, on both CPUs -** Calculator, VLC 0.9.10, Transmission 1.54 and others run
  on Leopard's own window server, with the mouse, keyboard and scroll wheel.
  Leopard draws at 1x for compatibility; the viewer handles Retina sizing
  without changing the app's coordinates.
  Quitting from a worker thread ends the run even if the main thread is waiting.
- **Games -** Marble Blast Gold (both halves of the universal build) plays at
  60 frames a second with music and sound; GL Golf draws its course.
  Marble Blast can switch to fullscreen and back on 10.5.6 PowerPC, inside
  the guest display.
  Postal 2 draws its startup warning, animated intro and menu, using a
  1024 x 768 display with doubled viewer pixels where they fit. Compressed
  font textures keep their full resolution. Snes9x HQ! displays running game
  graphics with sound; it uses a 1280 x 800 display with doubled viewer pixels
  to keep its menus large and its game window on screen.
  Ghost Recon Demo's menu uses an exact 640 x 480 mode rather than drawing
  into a corner of a larger display (10.5.6 PowerPC).
  The launcher enables legacy texture filtering for PowerPC and 32-bit Intel
  Halo and Halo Demo, fixing unset radar filters and incomplete compressed
  smoke textures; command-line runs can use
  `COCAINE_GL_LEGACY_TEXTURE_FILTER=1`.
  OpenGL and OpenAL calls go to your Mac's own graphics and sound.
  Leopard's PowerPC Chess can play several moves with spoken announcements.
- **Sound -** VLC plays MP3s through your Mac's speakers.
- **Copy and paste -** text, TIFF/PNG/JPEG images and files between the guest
  and macOS while the cocaine window is open, using Leopard's Python 2.5.
  Files already visible to both systems are shared by reference; otherwise a
  temporary copy is made. Staged folders cannot contain absolute or
  parent-relative symbolic links.
- **Mounted disk images -** browsable images mounted under `/Volumes` are
  visible to guests, including to installers that look for a CD.
- **Command line tools, shells and scripting languages -** from Leopard -
  `ls`, `bash`, `zsh`, Python 2.5, Perl, Ruby and the rest.
- **Basic networking -** sockets use the Mac's network. If the guest has no
  resolver configuration, read-only opens use a private snapshot of the Mac's
  `/var/run/resolv.conf`.

The cocaine window follows guest display resolution changes. Its View menu has
Actual Size (one guest pixel per Mac point), Integer Scale (whole screen pixels)
and Fit modes, also on Command-1, Command-2 and Command-3. Resizing the window
doesn't change the guest resolution; unused space is black. Closing it ends the run.

Integrated Classic 68k apps put Resolution, Integer Scaling (1x–5x), Fit and
Interpolation in the menu named after the game. Resolution offers Guest Display (restarts
the game through the Cocaine launcher, losing unsaved progress) or View Size
Only (changes presentation without changing the guest display). Fit scales
the entire guest desktop to the available screen; numbered scales stay exact.
When a 68k app covers its guest display, integrated mode and the desktop viewer
temporarily fit it to the Mac screen, following the app's menu-bar visibility;
windowed scaling returns when the app uncovers the display. Classix PowerPC
uses its own automatic aspect-fitted presentation with black bars for
display-covering windows; it restores normal placement when they uncover it.
Classix supports Display Manager switches among common resolutions at 8-bit
indexed depth; other depths are unsupported. Direct-to-screen drawing alone
does not trigger fullscreen.
The launcher's Run tab also offers compact dropdowns for guest resolution,
view size, 1x–5x scaling and interpolation, plus a Fit button before launching.
Settings save automatically
for each app; in-game changes are saved too and appear in the launcher when
the run ends. Automatic guest resolution restores the default display size.
Interpolation offers Nearest Neighbor (the default, sharp pixels), Bilinear,
Bicubic (Catmull-Rom), Mitchell-Netravali, Cubic B-Spline and Lanczos.
Changes redraw open windows immediately without changing the guest resolution
or restarting the game. Catmull-Rom and Lanczos are sharper; B-Spline is softer.

## The cocaine app

[Cocaine.app](https://github.com/sawyerthemiller/cocaine/releases) does the
setting up and running for you, in three tabs

- **Install -** downloads cocaine from GitHub and builds it, checks for
  updates and rebuilds, and imports Leopard from your install DVD image.
- **Keys -** takes the two SMC keys for Intel apps and keeps them in the
  system root, readable only by you.
- **Run -** pick an old app or drop one on it, choose Auto, PowerPC or
  Intel, and run it. Closing its window, or pressing stop, ends it. Kill All
  ends every cocaine process on your Mac. Ghost Recon Demo uses an 800 x 600
  display and doubled viewer pixels where they fit, unless `COCAINE_DISPLAY`
  or `COCAINE_VIEWER_DOUBLE` was set explicitly. OpenGL apps run at up to
  120 frames a second by default to reduce input latency, at the cost of more
  power; `COCAINE_GL_FPS=60` restores the previous limit. For games that work
  well with it, View > Low Latency shows frames before the pacing wait
  instead of after it; it can be changed while the game is running.
  `COCAINE_GL_LOW_LATENCY=1` enables it at startup. Press Command-Option-M in
  the guest window to capture or release the mouse; capture also releases
  when the window loses focus.

For 68k apps, the Run tab also offers **Integrate windows and menus with macOS**.
This experimental mode is off by default; turn it off to return to the desktop
viewer. The macOS application menu uses the launched app's name.
Moving and resizing native windows changes the guest window geometry,
not just image scaling; windows stay within the modeled guest display.
Guest region dragging shows a patterned outline across windows and the desktop,
and supports movement limits and axis constraints; repainting behind managed
windows preserves their content and accounts for occlusion.
Applications that copy drag images through shared screen-backed ports also keep
them above native windows and visible in the gaps, without taking focus.
Standard title-less dialog panels appear without native title bars;
Dialog Manager windows keep a visible outline around their content.
Toolbars remain independent at their guest positions. While a document is open,
titleless application tool windows accept clicks and drags without taking its
keyboard or main-window focus. Native resize controls are only offered for
resizable Classic window styles.
Native close buttons send a Classic close-box event for the guest to handle. Resource-backed
68k alerts, including stop, note and caution alerts, can show pictures, icons, static
text and buttons, use the host system alert sound or call a 68k sound routine.
Alert modal filters receive pending updates and native item activations through
the same callback path as modal dialogs.
68k dialogs created from resources or item lists support buttons, checkboxes, radio buttons, flat
pop-up controls, text entry, pictures, monochrome/color icons and guest-drawn items. Their modal filters receive
pending dialog updates and native item activations, not a full Classic event
stream. 68k sound input and recording use the Mac's default microphone,
with macOS permission.
Dialog color tables set the background; styled static labels retain their
resource-specified fonts and foreground/background colors.
68k monostyled TextEdit supports basic editing, drawing and drag selection;
double-click word selection approximates MacRoman word boundaries. In integrated mode,
the Scrap Manager shares MacRoman text with the host clipboard; other Classic
formats are shared only with this bridge. Styled TextEdit creation, style-scrap
insertion, display and scrolling use Leopard's TextEdit renderer; general styled
editing, direct style-record access and hooks remain unsupported.
TextEdit redraws preserve the port's background pattern and color.
Missing-resource messages can also reflect an application's normal probes for
optional resources; a missing resource does not by itself mean a crash.

For Leopard PowerPC and 32-bit Intel apps, the Run tab offers **Integrate
windows with macOS** instead. This experimental mode is off by default; each
guest window becomes its own Mac window, drawn from the window's own pixels
with no Leopard desktop behind it. Titled windows get real Mac title bars:
close, minimize, zoom and resize go to the guest app, and moving a window
anywhere on your Mac tells the guest, so its dialogs and pop-up menus open
over it. The guest display is sized to your main screen. Sheets ride on
their windows. Games that take the whole screen fill your main screen with
the Dock and menu bar hidden, apps that go full screen (QuickTime Player's
movies) hide the Dock and menu bar as they did in Leopard, and games that
hold the mouse get it held just as in the desktop viewer. Standard guest
menus appear in the macOS menu bar, including submenus, shortcuts and check
marks; selections run the guest's own actions. Apps without a supported menu
tree get only the host Quit command.
The host Dock icon and name follow the launched guest in both modes; the Dock's
Show in Finder selects the original app when it is available.

When it opens it checks GitHub for a newer version of itself and asks before updating

It isn't signed by a registered developer, so the first time, control-click it and choose open (or run `xattr -dr com.apple.quarantine Cocaine.app`) 

It still needs the build tools below. You can build it yourself with `gui/build.sh`.

## What you need

- An Apple Silicon Mac with Xcode's command line tools, CMake and Ninja.
- A **Mac OS X 10.5 Leopard** retail install DVD image. It is universal, so it
  covers PowerPC and Intel at once.
- For **Intel apps with windows**, the two keys from an Intel Mac's SMC
  chip. Apple shipped a few of the Intel system's own programs encrypted,
  and the old kernel decrypted them with keys read from the hardware. Put the
  64 characters (`OSK0` then `OSK1`) in `sysroots/10.5/.cocaine/osk`, or in
  the `COCAINE_OSK` variable. They aren't in this repository and must stay
  out of it. Both keys must be correct: incorrect keys can make Leopard's
  login window and font server crash, leaving a blank screen. PowerPC apps
  need none of this, and a universal app runs its
  PowerPC half unless you ask for `--arch i386`.
- The programs to run. None come with this repository. They must be made
  for Mac OS X 10.5 or earlier - most 32 bit Intel apps from after 2009 need
  10.6 or later, and cocaine says so in a dialog and stops.
- PowerPC Leopard applications are separate from Classic support. Ghost Recon
  Demo reaches gameplay, with mouse capture available. The menu
  can be cropped unless the display starts at 800 x 600. Halo Demo reaches
  gameplay; foliage, radar, gun smoke and held-key camera jumps after respawn
  are fixed.
- **Classic PowerPC (Classix) -** An opt-in build can execute some PEF/CFM
  applications in Classix's own VM and partial InterfaceLib. Its guest
  addresses are mapped into cocaine's `GuestMemory`; it is not the standalone
  68k runtime or a Mac OS 9 installation. Selected Mixed Mode 68k callbacks
  can allocate guest pointers and handles; full Mixed Mode support remains
  incomplete. PPC
  `MaxMem` estimates free guest address space without Classic heap purging or
  compaction. PEF imports of MathLib use a partial implementation with scalar math and decimal
  conversions; long-double and floating-point environments remain incomplete.
  Classic date/time conversion and an instance-local virtual clock are
  supported, but localized date parsing and formatting are not. Resource-backed
  PPC dialogs and ALRT-based alerts can display PICT, monochrome ICON and
  PPC user-drawn items,
  substitute `ParamText` in static text, and mark native
  default buttons; applications can update static and edit-field text, but
  image formats and interactive dialog handling are incomplete; modal buttons
  and default/cancel keys work, as do edit-field selection and MacRoman input
  up to 255 bytes. Windows, menus,
  QuickDraw, TextEdit (including PPC static text boxes), resources and Sound Manager playback have partial
  support; `Gestalt('qd  ')` reports Color QuickDraw 1.2 (`0x0220`) for this
  implemented color subset, not complete routine coverage. Resized PPC windows
  retain full drawing clips; standard grow boxes and scroll bars are interactive,
  but some main content remains blank. PPC pixel patterns
  support resource loading and rectangle drawing, with other shapes incomplete.
  PPC color icons support loading, masked drawing and disposal, but icon
  alignment and transforms remain incomplete.
  PPC keyboard events support Classic arrow-key codes and held-key polling.
  PPC `EqualString` uses Leopard's MacRoman case/diacritic comparison.
  PPC standard open and save use macOS file panels; file types and
  file-filter callbacks are checked after selection. Accessible symlinks and
  Finder aliases are supported by the PPC picker; Classic filename and
  home-privacy restrictions still apply. Custom dialog hooks remain limited.
  Classix alias records and Finder alias files use Leopard.
  PPC rounded-rectangle
  frames support `patCopy` only. Window-list links, memory-loaded PEF fragments,
  hidden-window ordering, Apple Event delivery, multiple displays and broader
  file operations remain incomplete. PPC Color Manager
  support includes inverse tables and palette conversion, but remains incomplete and requires Leopard
  QuickDraw. FixMath supports fixed-point and wide arithmetic, with some
  operations using Leopard CarbonCore. ColorPicker conversions use Leopard
  CommonPanels and its color dialog uses a native panel. PPC region recording
  currently handles rectangles and axis-aligned lines only. Guest-driver audio
  is implemented; the current application evidence remains incomplete.
- **Mixed Mode -** Classix can invoke selected 68k callbacks for such things as
  driver, menu-definition and window-definition code, but it does not provide
  the standalone 68k Toolbox. Callback signatures, reentrancy and nested
  callbacks remain limited.
  Callback stacks accommodate larger driver frames; handle-state changes and
  resource release/reload use the PPC managers. Live guest allocations take
  precedence over 24-bit aliases.
- **Standalone Classic 68k -** `--info` recognizes `CODE` resources in native
  resource forks of files with empty data forks. The launcher runs them in a
  separate Musashi runtime with a private 16 MiB address space; this is not
  Classix and not a Mac OS 9 boot. Some real applications can launch and
  interact, but full gameplay and application compatibility are not verified.
  Shared compatibility includes
  legacy color setters, screen PixMap access and direct-PixMap copies,
  plus warned painting from an immediately disposed, unreclaimed region.
  Resource metadata includes
  the original resource names, and `GetString` supports string-resource lookup.
  68k `CreateResFile` can create resource forks in the current directory, but
  does not yet check the Classic poor-man's search path for duplicates.
  68k `NewWindow` supports caller-supplied records and window-list insertion,
  using an approximate color port rather than a true monochrome port.
  68k `NewControl` records standard control state, but standalone controls
  are not yet drawn or interactive.
  68k modal dialogs require integrated windows; desktop-viewer dialog
  interaction is not implemented. Standard File supports standard and legacy
  open/save selectors, but custom hooks remain unavailable and file-type or
  filter checks happen after selection.
  68k `Eject` refuses to eject host-backed volumes; it never unmounts host disks.
  68k pixel-pattern allocation, RGB conversion, copying, region/rectangle fills
  and pen/background installation use Leopard QuickDraw. Installed patterns own
  their copies; broader color QuickDraw remains incomplete. `MovePortTo` and
  monochrome `SetPortBits` preserve the port's separate rectangle and regions.
  SANE Pack4 supports core arithmetic and conversions with 80-bit precision;
  the full numerics package remains incomplete.
  Classic printing reports an unavailable printer; it cannot produce output.
  Point-in-time Classic application checks are recorded as
  [application-specific evidence](.claude/skills/cocaine/known-gaps.md#application-specific-evidence).
- **Blue Box -** The separate PowerPC kernel assists are experimental. They
  do not supply a Classic pseudo-kernel, a System Folder or a Mac OS 9 runtime.

## Building and running

<details>
<summary>Build and import Leopard</summary>

```bash
cmake -S . -B build -G Ninja
cmake --build build
sh tools/import-sysroot.sh /path/to/leopard-install-dvd.iso
```

</details>

The importer unpacks Leopard into `sysroots/10.5` - run it again over a
system root imported before 2026-12-13 to add the iCal and Java packages
(Photo Booth and anything that sends mail need iCal's DAVKit)

<details>
<summary>Experimental Classix and 68k work</summary>

The optional build fetches Classix and Musashi at pinned revisions. It links
Classix's GPLv3-or-later MathLib, CFM/PEF linker and InterfaceLib, and Musashi's
68k CPU. Review their licenses and corresponding source obligations before
distributing that build. The normal build does not fetch or link them.

```bash
cmake -S . -B build/classix -G Ninja -DCOCAINE_CLASSIX_EXPERIMENT=ON
cmake --build build/classix
ctest --test-dir build/classix --output-on-failure -R '^(classic-|classix-)'
```

With `COCAINE_CLASSIX_MATH=1`, PPC calls to Leopard's `libSystem` `ceil`
go through Classix's MathLib implementation. The optional build also maps
Classix's 32-bit guest addresses into cocaine's 4 GB guest memory.
`--info --sysroot sysroots/10.5 /path/to/program` runs a link-only PEF
relocation probe. The Cocaine launcher uses the optional build and sets
`COCAINE_CLASSIX_PEF=1` for PEF/CFM apps; direct Finder launching through
Leopard's `LaunchCFMApp` cannot resolve Classix's `InterfaceLib`.

The shared InterfaceLib implements portions of the Classic window, event,
menu, QuickDraw, TextEdit, file and resource APIs. Resource updates use
isolated per-app overlays or guest resource forks, not the original app bundle;
persistence across relaunch needs verification. Classic applications can
resolve relative files beside the application, subject to host-home privacy
restrictions. Classix data-fork and sound-file reads, fork lengths, Finder and catalog
metadata, directory enumeration, application and opened resource forks and
resource updates use the Leopard-backed filesystem service. 68k apps run with
the Leopard bridge send their File Manager calls to Leopard's own File
Manager. Classix creates and resolves alias records and Finder alias files
through Leopard; PPC `Munger` also uses Leopard for text replacement. Graphics support includes
indexed PackBits PICTs and unmasked `srcCopy` from registered ports and tracked
GWorlds, including direct access to their indexed pixels and pattern-XOR
rectangle drawing. Window PixMaps expose an indexed snapshot of visible managed windows,
including guest-drawn button feedback; desktop pixels and synchronization
outside selected API calls remain incomplete. Other bitmap sources, PICT
formats, masks, multiple displays and complete region and window management
are unfinished.
Classic PPC desktop windows use the full logical screen area, leaving room for
the menu bar and including the area behind the Dock. Newly created standard
titled windows are kept below any extra host menu-bar height. Cocaine hides the Dock
only while a visible Classic window overlaps it, and shows it again when no
window covers it.

Classix's Sound Manager supports 8-bit and 16-bit sampled playback,
uncompressed sound resources and AIFF files, and tones through Core Audio.
A limited Mixed Mode bridge and cooperative VBL scheduling let
guest 68k drivers produce SoundBase audio; resource lookup alone does not play
music. Compressed Classix formats and PPC recording are unsupported.
Experimental double-buffer
playback refills at interpreter polls and selected safe points, but long native calls
can interrupt it; double-buffer capability is not advertised through Gestalt.
Mixed Mode 68k Sound Manager callbacks use the same channels and mixer as
Classix's PPC Sound Manager, including double-buffer playback.
Guest-driver playback is implemented; live application coverage is recorded
in the Classic evidence section.

`COCAINE_CLASSIC_68K=1 build/classix/cocaine --max-insns 10000 /path/to/program`
experiments with loading 68k `CODE` resources and dispatching a few Classic
traps. `GetResource` can load uncompressed resources from the application's
own fork; `CurResFile`, `UseResFile` and `HomeResFile` support that virtual
resource file and the Leopard-backed system cursors. Other system resource
types and the remaining Resource Manager operations are incomplete.
OS and toolbox trap addresses can be patched and restored, including chaining
to original callable stubs. The runtime uses a 68020 CPU for Classic applications.
With the optional Leopard QuickDraw bridge, `Gestalt` reports Color QuickDraw
1.2 (`0x0220`), and the runtime can create
screen-backed windows from direct arguments or application `WIND` resources.
Windows share the full-screen framebuffer; this is not complete Classic Window Manager
support. Palette colors, driver-produced music and voice effects have limited
application coverage; full gameplay is not verified.
Palette activation and animation are partial; drawing with animated or explicit
palette indexes is not supported.
Offscreen worlds support 8-bit indexed drawing with default or custom color
tables, including attachment to an existing graphics device.
Other depths and many Color QuickDraw operations,
general font and text rendering, complete menu behavior and complete event
processing remain incomplete. The implemented resource-backed dialogs and
alerts require the limitations documented above.
`EventAvail`, `GetNextEvent`, `WaitNextEvent`, `OSEventAvail` and `GetOSEvent`
support a limited guest event queue; Toolbox calls also provide update and
activation events for managed windows. Hierarchical menus support nesting in
integrated and desktop modes. Full event processing is missing.
Mouse-button events and state queries work with presentation enabled.
`Delay` waits cooperatively while presentation and VBL audio continue.
The experimental runtime also provides bounded handles, a limited system
pointer heap and zero-phase vertical retrace tasks. With the bridge, legacy
SoundBase audio plays through Core Audio; loading can cause playback underruns,
and sampled 68k Sound Manager channels play uncompressed PCM, including
double-buffered playback, with sound capabilities reported through `Gestalt`.
Other Sound Manager operations and formats remain incomplete.
68k Sound Input supports microphone PCM capture, level metering, asynchronous
completion, pause, resume and stop. A single Classic-style recording panel
provides a level meter, elapsed/available time, pause/resume and playback before
saving. It returns mono 22.05 kHz,
8-bit sound resources (up to 60 seconds, limited by a supplied recording buffer).
Allow microphone access when macOS
asks; denied access returns an error rather than fabricated audio.
Custom recording filters, input interrupt routines and direct-to-file recording
remain unsupported; PPC Sound Input is not implemented.
Color icon resources can be loaded, plotted through the bridge, and disposed.
The modeled application and system heaps support handle compaction and purging,
including recovery when allocations run out of contiguous space. Locked handles,
pointers and bridge-owned storage stay fixed. Purged resources reload through
their original handles; custom heap zones remain unsupported.
`PurgeSpace` estimates space without purging; `CompactMem`, `PurgeMem` and
`MaxMem` perform their respective memory operations.
`SysEnvirons` reports the partial compatibility target and available CPU/graphics
capabilities; `FreeMem` accounts for the separate application and system arenas.
`BitTst` supports byte-addressed, most-significant-bit-first bit queries.
The default 68k framebuffer is offscreen; general drawing remains incomplete.
Without `--max-insns`, there is no practical instruction limit.

With a Leopard system root, adding `COCAINE_CLASSIC_QD_BRIDGE=1` runs a
PowerPC QuickDraw bootstrap in the same process. Its experimental bridge has
an offscreen 8-bit device and limited color-conversion and single-pixel
operations, color-port initialization and cleanup, `SetEntries` palette
updates with refreshed RGB-to-index lookup, monochrome pen and background patterns, line drawing and basic rectangle, oval, rounded-rectangle
and arc drawing, plus
monochrome, indexed and direct-color `CopyBits` in managed color ports.
The monochrome Window Manager port also supports patterned drawing through
the same bridge, using its own pen, background and legacy colors.
Application-owned 1-bit bitmaps in managed monochrome ports draw through
packed Leopard surfaces, preserving padded rows, clipping and unused bits.
Overlapping rows support `EraseRect` and black-on-white `srcOr`/`srcBic` text;
other drawing on such bitmaps remains unsupported.
`PortSize` changes the current port rectangle without resizing its
pixels or changing its visible and clipping regions.
An 8-bit offscreen `GWorld` has independent pixels, port state and palette;
its PixMap can be locked, accessed, copied and disposed. Managed screen-backed color ports support origin changes and local/global
coordinate conversion. With the bridge, windows can be opened from direct
arguments or resources in front, shown, hidden and dismissed in reverse creation order. Visibility
preserves underlying windows, but they share the full-screen framebuffer rather
than independent backing stores. The bridged 68k desktop uses the same
host-sized display and viewer scaling modes as Leopard apps, rather than a
fixed 640 x 480 screen. Hiding or closing windows repaints the exposed desktop.
The optional integrated mode presents guest windows and menus directly on macOS,
using the app's name and icon when available and leaving the host desktop
visible between windows. The Dock's Show in Finder selects the original app.
It does not provide a complete Classic environment or change guest filesystem
isolation.
Window invalidation,
validation and balanced `BeginUpdate`/`EndUpdate` calls track complex damage
regions and limit drawing during updates.
`GetPicture` and `DrawPicture` load application PICT resources and draw through
Leopard QuickDraw; pictures assigned with `SetWindowPic` draw during update
checking. Font lookup, font metrics, Pascal-string measurement and
Pascal-string or raw-buffer text drawing also use Leopard's fonts and QuickDraw.
ScriptUtil line breaking and justified text drawing use Leopard's text layout.
Standard resource-backed menus support mouse selection, keyboard shortcuts and
item enablement. Hierarchical and scrolling menus and custom definitions
remain unsupported.
Indexed copies preserve indexes for equal color-table seeds and translate
source palettes for different seeds; the supported formats can scale
and use Boolean transfer modes through Leopard QuickDraw. Region handles support
nonrectangular intersection, union, difference and exclusive-or, clipping and
`CopyBits` masks for these drawing operations, as well as region offsets and
hit-testing, plus `EmptyRect` rectangle queries. `OpenRgn` and `CloseRgn` use
Leopard's QuickDraw recorder; if it returns an empty region after drawing,
the fallback combines framed rectangles with exclusive-or, preserving holes.
Recordings involving other primitives still fall back to approximate draw bounds.
By default, adding `COCAINE_CLASSIC_PRESENT=1` presents the session-sized
indexed framebuffer
through Leopard's window server, including direct pixel writes and palette
changes. Mouse and keyboard events and polled input state come from Leopard's
Event Manager; `GetMouse` currently supports screen-backed ports only.
`HideCursor` and `ShowCursor` control the viewer or integrated-window pointer
with balanced nesting. Both presentation modes display monochrome and color custom
cursors; monochrome inverse pixels are approximated as black. Full window compositing
and window-event routing remain incomplete. The bridge also
sends File Manager calls (opening, reading and writing files, catalog and
volume information, FSSpec calls and `FindFolder`) to Leopard's File Manager,
with process-local 68k working-directory references. General drawing
remains incomplete. Point-in-time application observations are kept under
[application-specific evidence](.claude/skills/cocaine/known-gaps.md#application-specific-evidence)
rather than treated as compatibility guarantees.

</details>

Then -

<details>
<summary>Run a program</summary>

```bash
export COCAINE_SYSROOT=$PWD/sysroots/10.5
./build/cocaine sysroots/10.5/Applications/Calculator.app
./build/cocaine "/path/to/Marble Blast Gold.app"
./build/cocaine --arch i386 /path/to/VLC.app
./build/cocaine sysroots/10.5/bin/ls -la /
```

</details>

A window titled "cocaine: Mac OS X 10.5" opens after a few seconds, once
Leopard's window server and login window have started. For an installer that
asks for a CD, mount its disk image on your Mac before running the installer.
Mount the image containing the Mac installer and its files; a different disc
or a Windows-only disc may not contain what the installer needs.

<details>
<summary>Environment variables</summary>

A few settings, as environment variables:

| Variable | What it does |
|---|---|
| `COCAINE_DISPLAY=1280x1024` | the guest's screen size (a conventional resolution fitting your Mac's available logical desktop by default; 1280 x 800 without a screen) |
| `COCAINE_UI_SCALE=2` | opt into Leopard's unfinished enlarged drawing (1 by default; higher values can break old apps) |
| `COCAINE_VIEWER_SCALE=fit` | viewer sizing - `actual` (default), `integer` or `fit`; integrated Classic 68k windows also take `1`-`9` (exact Mac points per guest pixel) or `view` with `COCAINE_CLASSIC_VIEW_SIZE`; Fit scales the entire guest desktop to the screen; doesn't change guest coordinates |
| `COCAINE_CLASSIC_VIEW_SIZE=1280x960` | integrated Classic view-only size; use with `COCAINE_VIEWER_SCALE=view`; doesn't change the guest display |
| `COCAINE_CLASSIC_INTERPOLATION=lanczos` | integrated Classic interpolation - `nearest` (default), `bilinear`, `catmull-rom`, `mitchell`, `bspline` or `lanczos` |
| `COCAINE_INTEGRATED=1` | experimental - show each guest window as its own Mac window instead of the desktop viewer (the launcher's Integrate switch) |
| `COCAINE_GL_FPS=0` | lift the 120 frames a second cap on games; this may use much more CPU and power |
| `COCAINE_GL_LOW_LATENCY=1` | enable View > Low Latency at startup; the usual timing remains the default |
| `COCAINE_WALLPAPER=/path/to/picture.jpg` | the desktop picture, a JPEG or PNG (`images/linen.jpeg` by default - `none` for Leopard's plain grey) |
| `COCAINE_MENU_LOGO=apple` | keep Apple's logo in the menu bar instead of cocaine's |
| `COCAINE_NO_VIEWER=1` | run without the window |

</details>

`cocaine --help` lists the command line options.

## Tests

<details>
<summary>Run the tests</summary>

```bash
ctest --test-dir build --output-on-failure
```

</details>

Each test program runs translated and interpreted, and must match a
reference bit for bit, with a system root imported, real Leopard programs
and apps are tested on both CPUs too.

## Not yet

- Classix QuickTime playback (the bridge is experimental and unverified in an app), and video in VLC.
- File dialogs in Carbon apps - they answer cancel. iCloud Drive can't be picked from.
- The Dock and Finder - apps can't yet start other apps.
- Copy and paste of RTFD attachments and other clipboard formats beyond plain
  text, RTF, HTML, TIFF/PNG/JPEG images and files.
- Some routing socket operations remain unsupported. Safari 3.1.2 starts and
  attempts connections, but its default page failed in an earlier headless test.
  The resolver fallback does not cover all VPN or split-DNS configurations,
  and old browsers may not support modern sites' TLS requirements.
- The tools `ps` and `top`.
- Only one window for the whole guest screen.

<details>
<summary>Under the hood</summary>

The design, the history, every debugging switch and the full list of gaps are in [.claude/skills/cocaine/](.claude/skills/cocaine/SKILL.md)

```
src/cpu/          the PowerPC and Intel translators and interpreters
src/kernel/       the stand-in kernel: system calls, Mach messages, IOKit, signals, paths
src/session/      the stand-in for launchd, which starts Leopard's daemons
src/viewer/       the window showing the guest's screen
src/gl/ src/al/   src/audio/   OpenGL, OpenAL and Core Audio, done by your Mac's own
tools/            the system root importer, and tools for reading Apple's code
gui/              cocaine.app, the launcher (SwiftUI - gui/build.sh)
tests/            test programs and the suite
```

</details>

## License

GPL 3.0 or later - see [LICENSE](LICENSE)

Apple's Leopard files and the apps you run are not part of cocaine - you bring your own
