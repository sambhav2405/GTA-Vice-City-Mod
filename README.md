# GTA Vice City Mod (Ares Mods for GTA V)

Small ScriptHookV mods for **GTA V Story Mode**, with a Vice City style military response.

> This is a mod for GTA V. It does **not** contain the Vice City map or any game files.
> Unofficial fan project, not affiliated with Rockstar Games.

**Story Mode only. Do not use in GTA Online; you can be banned.**

## What you get

| Mod | What it does |
|---|---|
| AresSpawn | **F7** menu: vehicles, weapons, teleport, on/off settings |
| AresHaptics | Controller vibration: car, boost, crash, guns, explosions, heartbeat |
| AresWar | At 5 stars: police and army, tanks and a fighter jet |
| AresLock | Break the window of a locked car and get in |
| AresTraffic | Ordinary drivers also use expensive and muscle cars |

**Beta:** made for GTA V Enhanced 1.0.811.8. These packaged builds have not been play-tested yet.
Legacy edition is not tested.

## Install

You need these first (not included, they are not ours):

1. [ScriptHookV from the official site](http://www.dev-c.com/gtav/scripthookv/). Copy `ScriptHookV.dll` and `dinput8.dll` from its `bin` folder into the game folder.
2. BattlEye turned off (Rockstar Games Launcher settings for the game).
3. An XInput (Xbox style) controller for vibration.

Then:

1. Download `Ares_GTAV_Mods.zip` from [Releases](../../releases/latest) and extract all of it.
2. Close the game and double-click `INSTALL.bat`. If it asks, drag your game folder into the window.
   Windows may warn about a downloaded script. You can open `INSTALL.bat` in Notepad to read it,
   or skip it and copy the files into the folder that has `GTA5_Enhanced.exe` yourself.
3. Start Story Mode and wait about 30 seconds. The mods are on by default; press **F7** for the menu.
4. Turn the game's own controller vibration off, so the two do not mix.

## Buttons

| Key | Action |
|---|---|
| F7 | Open or close the menu |
| Up / Down, Enter, Backspace | Move, select, back |
| Ctrl+F10 | Vibration on/off |
| Ctrl+F9 | Vibration test |
| Ctrl+F2 | Expensive traffic on/off |
| Ctrl+F3 | Fighter jet on/off |
| Ctrl+F5 | Call a military squad now |
| Ctrl+F6 | Window breaking on/off |

Settings are in the `.ini` and `.txt` files next to the mods. `ARES_README.txt` explains them (Hinglish).

## Hinglish me

Releases se zip download karo, extract karo, `INSTALL.bat` chalao. ScriptHookV official site se alag
se dalna padta hai. Game me Story Mode kholo aur **F7** dabao.

## Source

C++ source is in `AresSource/` with build notes in `BUILD.txt`. The `.asi` files are not signed.
Do not turn off your antivirus for them; if in doubt, read the code and build it yourself.

## Remove

Delete the files starting with `Ares` (and `ARES_README.txt`) from the game folder.
