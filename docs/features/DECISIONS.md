# Feature and fix decisions (user)

Read with `widescreen.md`, `alt_tab.md`, `controls.md` in this directory: these answer their open questions.

## 2026-11-13

**The deliverable**: "x64 + with alt-tab fixed + widescreen fixed (and modern resolutions added!) + WASD controls".

**Build target**: x64 only; no 32-bit modern stepping stone ("Yeah fuck that, let's do x64"). The first run and
all testing are `pirates64.exe`.

**Packaging**: "a quick drop into game dir kinda deal": the release is unpacked into the player's existing
install and run from there; it uses that install's assets. **Flat, straight into the game's root folder**: no
subfolder, no launcher ("this shit is confusing and that's a kludge solution. Cut it. Let's just drop into the
folder, I don't care if it messes up the original"). DXVK's DLL is then renamed so the original keeps working
("we could just rename the d3d9 dll so we're nice to the og game"): it ships as `d3d9x64.dll`, which the modern
x64 build imports through its own import library (`third_party/d3d9x64/d3d9x64.def`). `Config.ini` is written in
the game folder (fallback: the original's My Games location, as `Config64.ini`); saves stay in My Games. The PDB
ships ("Yes we can ship the pdb"; `--no-pdb` leaves it out).

**The release artefact**: one self-contained `.7z` with every dependency in it ("has all the dlls / deps / miles
shit in it, extract into game folder, launch pirates64, play"), produced by `build.py` as in the user's other
projects. Implemented in as2's shape: `python build.py -b` builds and packs `release/Pirates64.7z`; plain
`python build.py` packs what is built; `--dev` only builds
(`checks/lanes/packaging.md`).

**Features are built now**, alongside the build and quality work, not after the first run ("Why don't we do the
three features now? Overlapping the other crap so we're done faster").

**Widescreen**
- Any aspect ratio, ultrawide included; no 16:9 bool ("it should work with all aspect ratios / ultrawide").
- Authored 4:3 scenes on wide displays: cap the aspect per scene. Yes.
- Pillarbox bars: black. Yes.
- HUD anchored to screen edges: later, not in the first deliverable. **Superseded the same day** after he played at
  2560x1440: "we really gotta fix the UI aspect ratio, especially the floating elements on the sailing view.
  1. city names aren't on the edges (they're 4:3). 2. the wheel / visual numpad aren't on the edge. shit like that".
  Edge-anchored groups go to the real edges; centred elements stay; one `Config.ini` key, `[Modern] HudAnchor`
  (1 default, 0 the centred 4:3 HUD).
- In black-barred scenes the HUD sits "at the edge of visible, so if it's black-barred then yes, inside the scene".
- Ultrawide: "Capping at 16:9 makes sense": the HUD panels anchor to a centred 16:9 box on screens wider than 16:9.
  The off-screen city names point at the world and use the true screen border.
- The world map page: "Wider IMO": a wider view of the sea on a wide screen, not a 4:3 parchment with bars.
  **Parked** later the same day: "IDK about the map, to be honest. I really just want to finish this up and test".
  The code stays behind `WIDESCREEN_WIDE_MAP` (render/Widescreen.h), off: the map page is the centred 4:3 chart.
- Authored scenes: first "I wouldn't widen those" (4:3 with bars), then, after seeing the uncapped shipwright dock,
  "what's wrong with keeping shit like this 16:9? I don't see any problems there", and finally "Just make all that
  3d crap 16:9 who cares": every authored 3D set (town scenes, duels, dance, cutscenes, the shipwright) is shown up
  to 16:9, a centred 16:9 picture with black bars on a wider screen. The per-scene cap table is dropped. 2D
  paintings and movies keep their 4:3 bars; the sailing / battle / sneak views stay full width at any aspect.
- The keypad's labels over its icons are the original's look (the render oracle: identical to 0.1 px): unchanged.

**Alt-tab / display**
- Ship DXVK's `d3d9.dll` beside the exe ("slapping DXVK on it and calling it a day"); no D3D9Ex, no DX11.
  Shipped as `d3d9x64.dll` (Packaging above).
- d3d9 is linked statically in the modern build ("do it properly for our modern build"). On x64 the import is
  `d3d9x64.dll` (DXVK), so there is no fallback to the system copy: without a Vulkan 1.4 driver the game does not
  start its renderer.
- Gamma slider where the gamma ramp cannot work (windowed / borderless): disable it. No gamma render pass.
- While the window is not focused: keep drawing normally ("Keep drawing at 60fps who cares"): no throttle, no
  stop. (The original pauses game time and audio on deactivate: that stays.)
- Cursor clipped to the window: on by default ("this is an immersive game"), with an ini setting to turn it off.
- An application manifest ("declare DPI crap, segmentheap and so on"): per-monitor v2 DPI awareness, the segment
  heap, Windows 10 / 11 as the supported OS, long paths, asInvoker (`pirates.manifest`). No UTF-8 code page: the
  game's strings stay ANSI.
- Which monitor ("Monitor choosing config should be added yes"): `[Modern] Monitor` (0 primary, N the N-th: primary
  first, then left to right, top to bottom); also an options-page row when there is more than one, after a restart.
- A resizable window ("window resize would be nice. Make it a thing"): in windowed mode the back buffer follows the
  window's size when a drag ends or it is maximised; the size is saved as the resolution; minimum 640 x 480. The game
  is frozen during the drag.

**Crash reports** ("dump the stacktrace too"): a minidump and a text report (exception, registers, the crashing
thread's symbolised call stack from the shipped PDB, modules, system, build id) beside the exe, or in %TEMP%, then a
message box naming them (`platform/CrashHandler.cpp`).

**Icon and version** ("time to fix"): the original's icon as a file in the repo, not extracted at build time ("fragile.
Grab the icon": `src/res/pirates.ico`); a version resource whose text carries the build id `<date>-<commit>` as the
release archive is named (`src/res/pirates.rc`, `tools/modern/stamp_version.ps1`).

**Settings in the options page** (the config-only ones: `ClipCursor`, the gameplay fixes): "If it's easy to build
it in the UI do it, if not, config will do for now". Built: a "Confine Mouse to Window" check box in Video
Settings, and a "Gameplay Fixes..." row opening a message-box list that toggles each fix (no new widget code).
Both apply at once and are written to `Config.ini` when the page closes.

**WASD on the map**: W A S D scroll and E / Q zoom the pause menu's map page ("if it's hard we can cut it but
that'd be nice"); built as a `[Map]` group the map page applies itself in the WASD scheme.

**Controls**
- A numpadless WASD scheme, toggleable, numpad remains the default. The proposed layout is accepted, including
  quick save on Shift+K and arrival load on Shift+R.
- Enter on leave-only screens (2026-11-13), after players reported the screen "freezing" when talking to the
  barmaids (the villain summary her rumours open closes only on Escape or the sword, never on Enter, as in the
  original): "Enter should close appropriate dialogs yes." Built under `PIRATES_MODERN` for the screens whose only
  action is to leave them (`checks/dismiss_keys.tsv`; `docs/features/controls.md`, "What dismisses what").

**Fixes to the original's bugs** (three classes; `STYLE.md` has the rule, `changelog.txt` lists every one)
- Invisible fixes (crashes, out-of-bounds, leaks): always on.
- Fixes that change only what is seen or heard: always on ("all of them should be fixed").
- Fixes that change how the game plays: **on by default, each with its own `Config.ini` key to turn it off**
  ("we do on by default, but having options to turn shit off would be nice"): `<Key> = 0` in the `[Fixes]` group
  gives the original's behaviour back at that one place. Each documented in `changelog.txt` through the
  `/changelog` skill, with its key.
- Sneak music timers: fix (always on). World generation's dead treasure-temple branch: fix (a gameplay
  fix: on, with a key). The distance function's wrong branch: fix (the same); **dropped** later the same day, below.
- `SurfDistance`: stays a toggle, like the other gameplay fixes ("Could make it a toggle, whatever"); confirmed after
  the bug-fix audit: "Leave it as a toggle, the sound might be unfamiliar for people".
- The duel riposte's two difficulty tests: do not fix. The escort copying the flagship's battle damage: leave
  ("seems intended").

**After the bug-fix audit** (checks/bugfix_audit.tsv; NOTES 2026-11-13, "user decisions on fixes")
- The distance function's read past the sine table (`GetAxisAlignedDistance`, core/Angles.cpp): "Mathematically
  right lol. Could be a toggle". A gameplay fix, `SineTableEnd`, on by default: the last table step (the last 0.35
  degrees before a cardinal heading) interpolates to the sine of a quarter turn, smooth, and exactly the length at
  the cardinal heading. `SineTableEnd = 0` gives the original's arithmetic back as it is before any sound has played
  (the int past the table read as 0: a sawtooth of +/-0.8%, exact at the cardinal by accident; the original drifts
  with a sound counter once sounds have played, which nothing reproduces). Replaces the lead's provisional "A,
  reproduce" in every build.
- The distance function's wrong branch, `AxisDistance`: "OK, I agree": **dropped** (enum, key, options line,
  changelog bullet). Measured to do nothing: every caller folds the heading into the first quarter turn, so the
  branch it fixed is never reached (worldgen, monthly, save and 5 sailing scripts identical with it on). A stale
  `AxisDistance` line in a `Config.ini` is ignored.
- Treasure temples, `TreasureTemples`: "Yes on by default". Kept on. The path it switches on was read end to end:
  the temple's flat ground is rebuilt after a save and reload (the audit's worry did not hold); a temple could land
  on a town's own cell, now prevented (NOTES). Its look in game is for the user's test.
- Terrain streaming cells: "How about we make it done properly? i.e. no races and no memory leaks". The cell pool's
  entries are reused without a data race between the streaming thread and the main thread (`PIRATES_BUGFIX`,
  terrain/LandscapeStreaming.cpp; NOTES has the threads and locks). Invisible: no changelog bullet.
- The spyglass picture's lighting in message boxes (one light, not one more every frame): "Keep our fix yes. Could
  be a setting idk". Kept, always on; no setting for now. A setting giving the original's brighter look back is a
  possible later option.
- The main menu's version line with the build id ("Version 1.0.2.0 (date-commit)"): "Yes it's fine". Kept.
- `SurfDistance`: "Leave it as a toggle, the sound might be unfamiliar for people". Kept as a gameplay-fix toggle,
  on by default.
- A second new career in one session keeping the first world's flat spots (levelled ground under every village,
  mission, haven and settlement, and temple): "That's not something we should replicate". Fixed, always on
  (`PIRATES_BUGFIX`, sailing/WorldLocations.cpp InitializeWorld): a new world's flat spots start empty, as in a fresh
  process. The levelled ground also reaches play near a stale spot (land battle and landing-party ground heights);
  the first career of a session is untouched (NOTES 2026-11-13, "flat spots on a second new career").
- The terrains still loaded when the next career starts (they stay loaded through the main menu) keeping the old
  world's levelled ground and missing the new world's: "Flat spots: yes reload". Fixed, always on (`PIRATES_BUGFIX`,
  terrain/LandscapeConfig.cpp UnloadTerrains, called by InitializeWorld and by PrepareTerrains when a load replaces
  the list): they are dropped and read from their files again when streamed in, so the ground is the same as in a
  fresh process. The places' flat spots that a load rebuilds half a cell off (and the three extra ones for the fixed
  places) were not asked to change and stay as the original has them (NOTES 2026-11-13, "flat spots: loaded terrains
  read again").

**Screen captures and scene fades** (after playing 0.1.1 at 2560x1440)
- The 1024x1024 screen-copy target: "Yes that could be fixed". Frame captures (the scene cross-fade, the SNAP
  pictures, the villain-quest snapshot) are taken at the back buffer's size under `PIRATES_MODERN` (an engine
  allowance for non-power-of-two render targets, docs/engine_changes.md 17); the 512x512 glow and reflection targets
  stay as they are.
- Told that town card -> tavern / shipwright / merchant is a hard cut in the original too: "Add them anyway yes".
  `PIRATES_MODERN` scene fades with the original's own cross-fade, 1 s, both ways, only where the original has no
  fade (the governor keeps its 2 s); `[Modern] SceneFades` (1 default, 0 the original's cuts).
- Later the same day: "These fades are *way* too slow (the ones we've added). Make them really quick. Even the
  governor speech fade is way faster than these". Scene fades last 0.25 s; the original's own fades keep theirs.

**WASD keypad faces without digits** (2026-11-13)
- After the outlined labels over the painted digits: "ship an alternate set of 'clean' buttons ... which you obtain
  by doing a bit of photoshop on the originals ... then we draw the 'clean' digits onto them! (we won't need the
  harsh borders and shit, we can make it look aesthetic like the originals?)". Built: the eight faces without digits
  ship as `pirates64_assets\keypad_*_wasd.tga` (scripted, `tools/assets/clean_keypad.py`), drawn in the WASD scheme
  only; the bound key in the digit's place, gold with a soft shadow like the digits; the original faces are untouched
  (the numpad scheme and the original exe keep them).
- On the first set: "Almost, the icons w the text overlapping kinda got mangled ngl". The covered icon pixels are
  reconstructed from real art (exact undo of the digit, mirror-image donors), inpainting only for what nothing else
  covers. The look is the user's to sign off before commit.

**Sharp text** (2026-11-13, for 0.2.0; docs/features/fonts.md)
- "if we could somehow make the font sharper"; on the method: "Isn't this a good usecase for good old 'slap it into a
  GAN'? Or just trace it by hand idc."; "We should do the fonts for the release tho."
- Built: the five fonts the game loads ship again at 4x (2x for the 1024-wide ones) as
  `pirates64_assets\fonts\<fnt name>_hd.dds` with mipmaps, made from the original textures by
  `tools/assets/font_hires.py` (GAN upscale of the glyphs' shapes; the main font's shadow and shade re-made from the
  original's; the Capt Kidd gold kept from the original). The layout is the original's to the bit (the .fnt is
  unchanged); a missing file gives the original texture. The candidates (GAN models, potrace trace, GAN + trace) are in
  build/font_hires/; the look is the user's to sign off.
- The user supplied the Captain Kidd TTF (the shareware demo: A-Z, small-capital a-z): used as a reference only, not
  shipped; whether anything rendered from it ships is the user's call.

**Texture filtering** (2026-11-13, for 0.2.0)
- "can we enable 'proper' filtering (you know, use aniso and shit too)? Should be fairly easy to add to stuff aye?"
- On the setting: "Ye we could make it an options thing. Theres a trilinear checkbox in engine but you know thats
  ancient shit. It should be a proper filtering kind of switch yk, choose between all those options".
- Built: anisotropic minification for the world's mipmapped textures in the engine (docs/engine_changes.md 18), not
  DXVK's `d3d9.samplerAnisotropy` (which reaches every sampler: HUD, render targets, the screen flash). Options,
  Video Settings: "Texture Filtering" (Bilinear, Trilinear, Anisotropic 2x / 4x / 8x / 16x, applied at once) replaces
  the Trilinear Filtering check box in the modern build; `[Modern] TextureFiltering` (0, 1, 2, 4, 8, 16), default 16
  also when an older Config.ini says TrilinearFiltering = 0; TrilinearFiltering is still written (0 for Bilinear
  only). The original's switch turned out never to take effect (engine_changes.md 18), so Trilinear is the original's
  look; Bilinear is our choice (one mip level per pixel, POINT mip filter, where the original's dead code would have
  turned mipmaps off): the user's to confirm.

## 2026-11-14: ship hail time

A player (Lock) asked for the ship text at sea to be slowed down, centred below the ship and easier to read on dark ships. User: "Time to make a setting for the length? I think this is the only qol reasonable here imo". Built: `[Modern] ShipHailTime` (percent of the original's 40 frames per line, 100 to 400, default 100) and the options row "Ship Hails" (Normal / Slow / Slower / Slowest = 100 / 150 / 200 / 300). Only the time each line is shown grows; the hail shouts keep their frames and the blank between lines its 13 frames. Position, colour and outline are left as the original's.

## 2026-12-08: names with the controller

The owner plays on a Steam Deck and asked for best-in-class controller support; the names (the captain's, a ship's) were the last thing that needed a keyboard. Built: a letter grid on the name screens while the controller is in use (gamepad.md D59 to D62), and on Linux SDL's text input only during a name entry, so Steam's on-screen keyboard is asked for at the name field and not at launch (D63). `[Modern] SteamKeyboard` (default 1; 0 never asks for the on-screen keyboard) is the switch if Steam's keyboard misbehaves. Not tested on a Deck: nothing depends on Steam's keyboard appearing.

## 2026-12-08: controller bindings and the pad's reading

From the controller research for the Steam Deck ("best in class"). Built (gamepad.md D67 to D79): every keyboard order of the land battle on the pad, with LT as Shift and RT as Ctrl; **retreat on B with a Yes / No question** (the owner's choice; No first); the sea battle's zoom on the triggers and its sails on the d-pad; quick save / quick load on Back held with LB / RB; the dead bindings removed; presses shorter than a frame kept; a radial 0.2 dead zone for steering and walking while menus and the duel keep the old threshold; a rumble strength and short rumbles in the duel, dance, land battle, sneak and at sea; Nintendo pads optionally read by label; paddles and the touchpad's click given defaults; the player's own `gamecontrollerdb.txt` read. Prompts no longer flip to the keyboard's on a mouse move (trackpads and gyro send them): only a key, click or wheel does.

Left for the owner: the helm has three positions a side in the original, so a smaller dead zone does not make steering proportional (a change to the sailing and sea battle code if wanted); no quick load on a paddle and nothing on Share (defaults chosen to be safe); whether Back opening the map on release (the price of the Back chords) feels right on the Deck. None of it has been on a real pad: scripted runs only.

## 2026-12-08: controller settings

The settings the controller work added (the dead zone's size and shape, the rumble's strength, Nintendo pads by label, the dance's and the duel's timing, Linux's Steam keyboard) were globals with no key read and no row. Built (gamepad.md D80 to D83): all read from and written to Config.ini's `[Modern]` group, and a "Controls and Timing" page off the options' main list (the main list's Vibration row moves there; the timing rows are there with the controller off too). An old Config.ini's `GamepadDeadZone = 0.375`, which every file held whether chosen or not, reads as the new 0.2; another value is kept. No descriptions under the rows: the options page has no place for them.
