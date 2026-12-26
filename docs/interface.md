# Interface

How the screens and the driving display look and behave, and how to add to them. The code is the module
`HoamatUI`; it reads saves and settings from `HoamatSave`, never the other way round.

## Idea

Quiet, warm and dark, like a hut at dusk. One accent colour: the red of the peaks when the sun has gone.
South Tyrol shows in what is drawn, not in decoration:

- The skyline of the title is the real one, Schlern, Rosengarten and Latemar, calculated from the terrain.
- Loading and saving draw the line of the same ridge.
- Police attention is a chain of fires on a ridge, like the mountain fires in June: one more for every step, small
  ones when nobody sees the player any more.
- The engine speed fills the torque curve of the vehicle, which looks like a hill.
- After an arrest or an accident comes a bill, on paper.
- Places and streets have their German and Italian name, as on the signs.

No carved wood, no edelweiss, no fake handwriting, no real coats of arms or police emblems.

## Colours

Defined once in `HoamatUi::Colours()`, normal and with high contrast. The contrast is against panel, card and hovered card.

| Name | Normal | High contrast | For | Contrast |
|---|---|---|---|---|
| Panel | `#1B1917` 94 % | `#0B0A09` | panels, questions | |
| Rail | `#141311` 96 % | `#000000` | side rail and footer of the map | |
| Plate | `#141311` 82 % | `#000000` | driving display over the game | |
| Card, Hover | `#2A2724`, `#37332F` | `#1C1A18`, `#37332F` | rows and buttons | |
| Text | `#EDE9E1` | `#FFFFFF` | text, focus ring | 14.5 / 12.3 / 10.3 |
| Soft | `#D5CEC2` | `#FFFFFF` | second line, hints | 11.2 / 9.5 / 8.0 |
| Muted | `#A9A398` | `#D6D0C4` | labels | 7.0 / 5.9 / 5.0 |
| Accent | `#D4895F` | `#F0A274` | what is chosen or changed | 6.3 / 5.3 / 4.5 |
| Gold | `#E0B45C` | `#FFD075` | look out: steep, half damaged | 9.1 / 7.7 / 6.5 |
| Good, Bad | `#9DB87A`, `#E58A76` | `#BBE08C`, `#FF9F8A` | money in and out, health | 8.0 / 6.8 / 5.7, 6.9 / 5.8 / 4.9 |

Text needs at least 4.5 to 1 on everything it can stand on. No meaning by colour alone: damage is also a thicker line,
a hidden player also has smaller fires and other words, a switch also says on or off.

## Text

Roboto, which comes with the engine; numbers in its narrow bold cut, so that they do not jump. Sizes are in points at a
height of 1080.

| Size | For |
|---|---|
| 14 | headings of groups, in capitals and the accent colour |
| 16 | labels, dates |
| 18 | driving display, footer |
| 20 | everything else |
| 24 | menus, titles of panels |
| 34, light | title of a screen |
| 46, 84 | gear, speed |

Nothing below 14: from a sofa three metres away that is the smallest that can be read. A text that is too long wraps.
Only in the driving display it shrinks, by a fifth at most. Every text is a key in `Content/Hoamat/UI/text.json` with
German, Italian and English; no words in the code. Buttons say what happens ("Delete", not "OK").

## Space

- Made for 1920 x 1080 and scaled by the smaller of height / 1080 and width / 1440, times the setting "size of the interface".
  Wider pictures get more room, not larger things.
- Edge of a screen 88 to the sides and 52 above; footer 84 high. Driving display 48 and 44 plus the setting "screen margin".
- Steps of 4: 4, 8, 12, 20, 28, 42. Corners 4.
- A row that can be chosen is at least 50 high.

## Focus

- Exactly one item has the focus, always, also with the mouse. It shows a light ring of 3 around the item and a lighter
  background; menu entries have the accent bar on the left instead.
- What is chosen (tab, vehicle, place) has the accent bar and stays visible when the focus is elsewhere.
- Coming back to a screen, the focus is where it was. A question starts on the harmless answer.
- Disabled rows keep their place and can have the focus; the text beside them says which setting they need.

## Keyboard, mouse and gamepad

| | Keyboard | Gamepad |
|---|---|---|
| Move | arrows | D-pad, left stick |
| Choose | Enter, Space | A / cross |
| Back, close | Escape | B / circle |
| Change a value | left, right | left, right |
| Other tab | Q, E | LB, RB |
| Delete a save, reset a page | Delete | X / square |
| Pause | Escape | Menu |

- Everything works with each of them alone, and one can change at any time. The hints in the footer follow the device that
  was used last, and can be clicked.
- Up and down stay in the list, left and right go to the next column. `FHoamatNav` gives every item its group, row and column.
- On the map and in the photo mode the left stick moves the picture; the D-pad stays with the list.
- Dangerous answers can be set to a long press ("hold to confirm").
- When the gamepad is lost, the game pauses and says so.
- Escape and Menu cannot be given to another control.
- On foot the keys for walking win: D-pad down strolls, and the help is in the pause menu. While driving D-pad down opens the help.
- Walking and driving may use the same key, because only one of them is active. The help shows the keys for what the player does now.

## Motion

A new screen appears in 0.14 seconds; nothing slides or bounces. The light on the peaks of the title takes seven seconds.
The solid line of the ridge counts the steps of loading that are done. The light that runs along it only says that the
game is at work. While a map opens the game stands still, so the movie player of the engine draws the same screen from its own
thread (`HoamatUiLoading`); that screen must not use objects of the game. The editor has no movie player. With "less motion"
there is no light and everything is there at once.

## Sound

Short, dry and quiet, like wood, stone and metal: moving the focus (a finger on wood), choosing (a latch), back (the same, lower),
refused (a dull knock), saved (one stroke of a small bell), attention rises (a distant horn). No sound for hovering with the mouse.

There are no sound files. `Content/Hoamat/UI/sounds.json` describes each sound: `tones` as pitch in hertz, level and the seconds in
which it dies away, `knock` as noise at the start, `volume` and length. The game computes them at the first use. They belong to
the group `interface` (`UHoamatSettingsSubsystem::GetSoundClass`), so the player's volume applies.

## Driving display

Shows only what is needed now. Damage appears from 15 %, money when it changes, handbrake while it is pulled. "Reduced" leaves speed,
gear and warnings; "off" leaves the picture free, only saving still shows.

The systems that own the numbers write them into `UHoamatUiSubsystem::Hud` (health, money, item, damage, fire). Attention
comes from `UHoamatStandingSubsystem`. Messages: `ShowMessage`, end of a chase or an accident: `ShowEnd` with a bill. What a key does here:
`SetPrompt`. Something said nearby: `ShowSubtitle`. A talk: `ShowTalk` for every step, the answer comes through `OnTalkAnswer`; the world
goes on meanwhile, and Escape or B walks away. Where to go: `SetTarget`, a red diamond on both maps; the one
set last also stands at the top left with direction and distance.

## Adding something

- A setting: only an entry in `Content/Hoamat/Save/settings.json` and its texts; the page builds itself.
- A vehicle: nothing. Tractors and scooters are listed in `ui.json` under `vehicleKinds`.
- The character creator is a level with its own screens and keys. `creator` in `ui.json` switches its entry in the title menu on; without
  the level `creatorMap` there is no entry. There the interface is hidden; the level goes back with `UHoamatUiSubsystem::ToTitle`.
- A screen: an entry in `EHoamatScreen`, a function that builds it in `HoamatUiScreens.cpp`, and a line in both parts of
  `HoamatUiTest.cpp`.
- Map, relief and skyline: `python pipeline/build_ui_map.py` after the area has changed. Sources in the credits:
  `python pipeline/build_credits.py` after `CREDITS.md` has changed.

`tools\test-ui.ps1` uses all screens with keyboard, gamepad and mouse and looks for texts that do not fit. With `-Shots` it also
takes a picture of each in German, in Italian at 130 % and in English with high contrast at 1280 × 720; with `-Play` it also starts a
new game in the real world, drives, saves and loads.
