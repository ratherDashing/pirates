Sid Meier's Pirates! - 64-bit rebuild
Build {DATE}, {COMMIT}

What this is
------------
A rebuild of Sid Meier's Pirates! (2004) from reconstructed source, as a 64-bit Windows program. It plays the
game from your own copy: it needs an installed Pirates! (GOG, Steam or the retail CD version) and uses that
install's game data. It adds widescreen and modern resolutions, instant alt-tab, an optional WASD control scheme
and fixes for bugs of the original. pirates64_changelog.txt lists every difference from the original.

Install
-------
Unpack the whole archive into your Pirates! folder, the one that holds Pirates!.exe and the Assets folder.
Then run pirates64.exe from there. The original Pirates!.exe beside it keeps working as before.

Graphics: DXVK and Vulkan
-------------------------
d3d9x64.dll is DXVK {DXVK_VERSION}, which runs the game's Direct3D 9 on Vulkan. It needs a graphics card and an
up-to-date driver with Vulkan 1.4 support; there is no fallback to Windows' own Direct3D 9. If the game says
"Unable to initialize DirectX", update your graphics driver. If Windows says d3d9x64.dll was not found, unpack
the archive again: the game cannot start without that file.

Steam
-----
With Steam running, pirates64.exe shows on Steam as Sid Meier's Pirates! however you start it: your friends see you
playing it, the play time counts toward it, and the overlay (Shift+Tab) and F12 screenshots work. This needs the game
in your Steam account; a GOG or disc copy simply runs without it. SteamPresence = 0 in the [Modern] group of
Config.ini turns it off. To start the game from your Steam library, choose "Add a Game" > "Add a Non-Steam Game...",
browse to pirates64.exe in your Pirates! folder and add it; it still shows as Sid Meier's Pirates!.

Settings and saves
------------------
- Settings: Config.ini in the Pirates! folder, written by the game on its first run with every setting in it.
  The first time, it copies your settings from the original's Config.ini (Documents\My Games\<name of your
  Pirates! folder>\Config.ini) when there is one. If the Pirates! folder cannot be written to (for example
  under Program Files), the settings go to Config64.ini in that My Games folder instead.
- Saved games, the Hall of Fame and KeyMap.ini stay where the original keeps them, in
  Documents\My Games\<name of your Pirates! folder>\. Your existing careers load, and the original can load
  saves made with this version.
- The WASD controls: Options, "Controls: Numpad / WASD" (or ControlScheme = 1 in the [Modern] group of
  Config.ini). Their keys are in KeyMap_WASD.ini in the Pirates! folder. To change them, copy that file into
  the My Games folder above and edit the copy: the game reads the My Games copy when there is one. The number
  pad and the arrow keys keep working with WASD on. On the pause menu's map page, W A S D scroll and E / Q zoom.
- Controllers (Xbox, PlayStation, Switch Pro and most others) work without setup, plugged in before or during
  the game. Options, "Controller Layout" shows what each button does in every scene, and a bar along the bottom
  of the screen shows it while you play with the controller. Names (your captain's, a ship's) are picked from a
  grid of letters with the controller, or typed on a keyboard. Options, "Controls and Timing" has the rest,
  also in the [Modern] group of Config.ini: GamepadDeadZone (0 to 0.9; 0.2 by default) is how far a stick must
  move before it counts (raise it for a drifting stick); GamepadDeadZoneShape 1 (Radial, the default) measures
  it round the stick's centre, 0 per axis as the original did (its default dead zone is 0.375); Vibration = 0
  turns rumble off and VibrationStrength (0 to 100, in percent) sets how strong it is; GamepadNintendoLayout = 1
  makes a Switch pad's A confirm and B go back by their labels (0, the default, goes by position, as on an Xbox
  pad); DuelChordTime (70, in milliseconds, up to 250; 0 for none) is how far apart a button and a direction
  may be pressed in a duel and still make one move. Gamepad = 0 (Config.ini only) ignores controllers.
- For screens or headphones that lag: Options, "Controls and Timing", "Dance Timing" and "Duel Timing"
  (DanceLeniency and DuelLeniency in the [Modern] group of Config.ini: 0 Original, the default, 1 Relaxed,
  2 Very Relaxed). Relaxed dance timing widens the flourish's window and judges the steps later; relaxed duel
  timing lets a late parry, duck or jump still count.
- Linux: SteamKeyboard = 0 in the [Modern] group of Config.ini (or Options, "Controls and Timing", "Steam
  On-screen Keyboard") stops the game asking Steam for its on-screen keyboard at a name field.
- The dance judges your steps on the beat you hear. If it still feels early or late on your speakers or
  headphones, set DanceAudioOffset in the [Modern] group of Config.ini to how much later you hear the music, in
  milliseconds (0 by default, -100 to 500; Bluetooth headphones want around 150 to 250).
- Fixes that change how the game plays are on; each can be turned off in Options, "Gameplay Fixes...", or in
  the [Fixes] group of Config.ini (pirates64_changelog.txt says what each one does).
- The mouse is kept inside the game window in full screen. Options, Video Settings, "Confine Mouse to Window"
  (or ClipCursor = 0 in the [Modern] group of Config.ini) turns that off.
- This version does not register itself for .pirates_savegame files and does not create the Saves / Config /
  KeyMap shortcuts. Set RegisterSaveFiles = 1 or CreateShortcuts = 1 in the [Modern] group of Config.ini if you
  want that.
- With more than one monitor: Options, Video Settings, "Monitor" (or Monitor = N in the [Modern] group of
  Config.ini: 0 or 1 is the primary monitor, 2 and up the others from left to right, then top to bottom). Takes
  effect the next time the game starts.
- On a wide screen the HUD sits at the screen's edges (on screens wider than 16:9, at the edges of a centred
  16:9 area), and the 3D scenes in towns, duels and cutscenes are shown up to 16:9 wide. HudAnchor = 0 in the
  [Modern] group of Config.ini keeps the whole HUD in a centred 4:3 box instead, as the original laid it out.
- In towns the picture cross-fades between the town menu and the tavern, merchant and shipwright, both ways,
  where the original cuts. SceneFades = 0 in the [Modern] group of Config.ini gives the original's cuts.
- Textures are filtered anisotropically (16x) in the 3D world. Options, Video Settings, "Texture Filtering"
  (in place of the original's Trilinear Filtering check box) offers Bilinear, Trilinear and Anisotropic 2x / 4x /
  8x / 16x and applies at once; or TextureFiltering in the [Modern] group of Config.ini: 0 bilinear, 1 trilinear
  (the original's look), 2, 4, 8 or 16 anisotropic. The menus and text are drawn the same in every setting.
- The game runs at any frame rate; the original ran at about 32 frames a second. Options, Video Settings,
  "Vertical Sync" (on by default, in full screen and in a window; or VSync = 0 in the [Modern] group of
  Config.ini) and "Frame Rate Limit" (Unlimited, 30, 60, 90, 120, 144, 165 or 240; or FrameRateLimit = N in the
  [Modern] group, 0 for unlimited, 10 to 1000). Ships, fighters and the clock move at the original's speed at any
  of them.
- The lines other ships hail you with at sea can stay up longer: Options, "Ship Hails" (Normal is the original's
  time; or ShipHailTime = 100 to 400 in the [Modern] group of Config.ini, in percent of it).
- In a window (Display Mode "Window", or WindowMode = 0), drag the window's edges or maximise it: the game takes
  the new size as its resolution once you let go (the picture is frozen while you drag) and remembers it.

If the game crashes
-------------------
It writes two files into the Pirates! folder (or into your %TEMP% folder if the Pirates! folder cannot be
written to) and names them in a message:
    pirates64_crash_<date>_<time>.txt  (what happened, readable)
    pirates64_crash_<date>_<time>.dmp  (a memory dump for debugging)
Send both when you report the crash, with what you were doing. Keep pirates64.pdb beside pirates64.exe: the
report names the code that crashed only with it.

If the game freezes
-------------------
When the picture has not moved for ten seconds the game writes, without stopping:
    pirates64_hang_<date>_<time>.txt  (what every part of the game was doing)
    pirates64_hang_<date>_<time>.dmp
Send both when you report the freeze, with what you were doing, and say whether the sound kept playing.

Uninstall
---------
Delete these from the Pirates! folder:
{FILE_LIST}
    Config.ini  (your settings for this version; the original's own is in My Games and is not touched)
    pirates64_d3d9.log  (DXVK's log, if it wrote one)
    pirates64_crash_*.txt and pirates64_crash_*.dmp  (crash reports, if the game ever wrote one)
    pirates64_hang_*.txt and pirates64_hang_*.dmp  (freeze reports, likewise)

Third-party components and their licences: pirates64_third_party.txt.

Thanks
------
Adam Milazzo (adammil.net) made the Sid Meier's Pirates! Challenge Pack, and the settings under Challenge
Settings are his ideas. Iron-man careers, slower aging, top pirates who never surrender, a crew that wants paying,
Indian, Jesuit and pirate-haven relations, useful disguises and artifacts, and realistic cannonball speed all
come from his pack, which players have enjoyed for years. We rebuilt them inside the game, but the design is his.
His annotated disassembly of the game was also where this rebuild started: many of the names in our source are
the names he gave them. Thank you, Adam.
