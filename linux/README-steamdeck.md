# Pirates64 on a Steam Deck

The native Linux build (the AppImage), played with the Deck's own controls. Lines marked *(unverified)* were written
from Valve's and SDL's documentation and source, not checked on a Deck.

## Setting up

1. In Desktop Mode, put `Pirates64-<build>-x86_64.AppImage` somewhere that stays (`~/Applications`), and make it
   executable (Dolphin: Properties, Permissions; or `chmod +x`).
2. Run it once there. It needs your own copy of Sid Meier's Pirates! (the folder that holds `Assets`): it finds a
   Steam install by itself (`steamapps/common/Sid Meier's Pirates!`, also on the SD card), otherwise it asks for the
   folder, or pass `--game-dir DIR`. The choice is remembered.
3. In Steam: Games, "Add a Non-Steam Game to My Library...", Browse, and pick the AppImage.
4. **Do not force a compatibility tool.** In the shortcut's Properties, Compatibility, leave "Force the use of a
   specific Steam Play compatibility tool" off: this is a Linux program, Proton cannot run it.
5. Back in Gaming Mode it is under Library, Non-Steam.

The game takes the screen's size (1280 x 800 on the Deck's own screen) and fills the 16:10 screen: the menus stay a
4:3 page in the middle, the scenes use the whole width.

## Controls

The game reads the pad itself (SDL) and names the Deck's buttons in its prompts: A B X Y, L1 R1 L2 R2, View, Menu.
Options, Controller Layout shows what every button does in each scene, on a drawing of the Deck.

- **Steam Input layout: the plain "Gamepad" template** (controller icon on the game's page, the layout's name,
  Templates). The templates with a trackpad as mouse ("Gamepad with Mouse Trackpad") or as a second stick ("Gamepad
  with Joystick Trackpad") also work; the mouse works beside the pad in every menu, and mouse movement alone does not
  switch the prompts to the keyboard's. *(Template names as of late 2026, unverified; any layout that sends a
  standard gamepad will do.)*
- **Leave Steam Input on.** Started from Steam, the game sees Steam's virtual pad, and Steam tells it (through SDL)
  that the pad behind it is the Deck. Started from a terminal in Desktop Mode without Steam's environment, the pad
  may show as an Xbox pad: the buttons are the same, only the pictures differ.
- **Back grips (L4 L5 R4 R5).** Steam's virtual pad does not pass them to a game, so bind them in the layout to
  keys. These match what the game does with a pad's paddles when it reads one directly (the default "Numpad" control
  scheme's keys; with the WASD scheme the quick save is Shift+K):

  | grip | bind to | does (at sea and on land) |
  |---|---|---|
  | R4 | Shift+S | quick save (also View + L1) |
  | L4 | F6 | the map (also View) |
  | R5 | H | show / hide the keypad overlay (also L3) |
  | L5 | P | pause (also d-pad left at sea) |

  Quick load is View + R1 (Shift+L on a keyboard): better left off a grip, which a hand shifting its hold presses.
  A key sent this way makes the prompts the keyboard's until the next pad button.
- **Typing a name** (the new game's captain and ship): the game shows its own letter grid for the pad (d-pad and A;
  X deletes, Y changes case, Menu is done). Steam + X brings up Steam's on-screen keyboard instead, and what it
  types is taken as well.

## Checking what the game detected

Set the shortcut's launch options to

    PIRATES64_DEBUG=1 %command% 2> /home/deck/pirates64.log

and look for the `GamePad` lines in the file after pressing a button, e.g.

    GamePad[0] glyphs: Steam (Steam Deck, SDL type steam, real type ..., usb 28de:1205, SteamDeck=1)

"glyphs: Steam" is the Deck's set. The game takes a pad for the Deck's when SDL reports a Steam controller, when
its USB ids are the Deck's (28de:1205), or when Steam has set `SteamDeck=1` and the pad is Steam's virtual pad
(28de:11ff) or reads as an Xbox 360 pad. A pad Steam identifies as something else (a DualSense or an Xbox pad on a
docked Deck) gets its own pictures. *(The example line is what the code prints; which of the three rules holds on a
real Deck is unverified. If the line says another family on your Deck, the line itself says why.)*

## Where things are

- `~/.local/share/pirates64/saves/`: saved games, the Hall of Fame, `KeyMap.ini`. `--import-saves DIR` copies saves
  from a Windows or Proton install.
- `~/.local/share/pirates64/Sid Meier's Pirates!/Config.ini`: the settings.
- `--help` lists the AppImage's options; `--readme` says where this file and the licences are.

## Text size

Measured at 1280 x 800 (Valve asks for 9 px at least, 12 px for comfort; the table is in the source tree's
`docs/features/gamepad.md`, "Text at 1280 x 800"). Capitals and digits are 9 px or more everywhere. The menus,
dialogs and town screens are comfortable (14 to 16 px); the smallest are the main menu's copyright notice, the
"(6 months)" notes and the trade screen's goods names (9.5 px capitals, small letters about 6.5 px), and the button
legend is 10.5 px.

## Known limits

- No Steam rich presence or play-time tracking of the original game's Steam entry: Steam sees a shortcut. The
  overlay and screenshots are Gaming Mode's own and work as for any shortcut *(unverified)*.
- Needs a Vulkan 1.4 driver (DXVK). Keep SteamOS up to date; an old SteamOS whose Mesa predates Vulkan 1.4 will not
  start the game *(which SteamOS release first has it: unverified)*.
