# Armored Core Gen 1 Trilogy

**The original Armored Core trilogy, running natively on Windows and the AYN Thor, from your own discs.**

*Armored Core* (1997), *Project Phantasma* (1998) and *Master of Arena* (2000, US releases) in one
program with one menu: sharper, smoother, with modern controls, and still the games you remember.

![The menu with all three games](docs/images/menu.jpg)

> **No games are included.** You need your own copies of the American releases, as `.cue` and
> `.bin` files. Please don't ask where to download them.

> ### This would not exist without Re-Armored Core
> **[Re-Armored Core](https://github.com/badbeaver/re-armored-core), by badbeaver and contributors, is the foundation
> of everything here.** They worked out how to bring these games to modern machines at all, and then
> gave their work away for free. If you enjoy this, the first thank-you belongs to them.
> [Visit their project and give it a star](https://github.com/badbeaver/re-armored-core) · [What they made](#thank-you-badbeaver)

## What is this?

These games were written for the PlayStation's processor, which nothing you own today can run
directly. The usual answer is an **emulator**: a program that pretends to be a PlayStation and
translates the game over and over while you play.

This project does it differently. It is a **static recompilation**: the game's own code is read from
your disc and translated once, before the game starts, into code for the processor you have. From then
on the game runs as a native program. Around it is a replacement for the PlayStation's graphics,
sound, controllers and disc drive, written from scratch, and that is what makes the improvements
below possible.

- **It is not a remake or a remaster.** Missions, physics, enemies and parts are the original ones.
- **It is not an emulator**, though the console's hardware is still stood in for.
- **It contains nothing of the games.** Code, music, pictures, even the artwork in the menu come from
  your discs, on your device.

## Your cockpit on the Thor's second screen

![Armored Core on the AYN Thor: the fight on the top screen, and the live map, radar, armour, energy and weapons on the bottom one](docs/images/thor.jpg)

While you fight on the top screen, the Thor's **bottom screen becomes your AC's instrument panel**,
live, in all three games:

- **A map of the level** that turns with you, so ahead is always up
- **Radar on top of it**, with arrows for contacts well above or below you. No cheating: what your
  AC's own radar can't see, this one doesn't show either
- **Armour points**, turning amber and then red as they run out
- **Energy**, with the mark where the warning starts
- **Your weapons and their ammunition**, with the one in use lit up
- **The mission clock**

It is drawn in the colours of the games' own cockpit display and reads the real values straight from
the running game. It is on by default, and there is a switch for it in the settings.

## See the difference

The same moment in *Project Phantasma*: the original PlayStation picture, and this project's in widescreen.

| Original look | Sharper, in widescreen |
|---|---|
| ![The original PlayStation picture](docs/images/original-look.jpg) | ![The same moment, sharper and in widescreen](docs/images/project-phantasma.jpg) |

All three games:

| *Armored Core* | *Project Phantasma* | *Master of Arena* |
|---|---|---|
| ![A mission in Armored Core](docs/images/armored-core.jpg) | ![An arena fight in Project Phantasma](docs/images/arena.jpg) | ![A fight in Master of Arena](docs/images/master-of-arena.jpg) |

## Everything it can do

### Three games, one program
- One menu for the whole trilogy, with artwork made from your own discs
- One game is enough to start; add the others whenever you like
- **Take your pilot with you:** bring a save from Armored Core into Project Phantasma, and from Project
  Phantasma into Master of Arena, in the settings
- Master of Arena changes between its two discs by itself
- The same button layout in all three games

### Picture
- **Smooth motion:** the games draw a new picture only every second or third frame; the ones in
  between are filled in, for fluid movement
- Up to 8 times the original resolution on Windows, up to 5 times on the Thor
- Anti-aliasing, smoothed textures, and textures that no longer bend and swim
- Widescreen (16:9)
- Detailed models at any distance
- CRT filter: scanlines, phosphor mask, glow and curved glass, with presets
- Or everything off, for the original PlayStation look

### Sound
- Clearer music and speech: the disc's sound is converted with a proper filter, so the treble stays
- No crackle when music, gunfire and explosions all come at once
- Separate volumes for music, voices and effects

### Controls
- Two-stick controls: walk with the left, aim with the right
- Mouse and keyboard on Windows
- Every button can be changed; aim speed, response, dead zones and inverted look can be set
- Vibration, also in the first game, which never had it
- The settings can be used entirely with a controller

### Saving
- **Save states:** save anywhere and go back to it, one quick slot and eight more, with pictures
- The games' own memory cards as well, backed up automatically
- The same save files on Windows and the Thor

### Speed
- Tested on the **AYN Thor**, the **MSI Claw 8 AI+** and the **Lenovo Legion Go**, as well as a desktop PC
- **Keep it smooth** lowers the resolution by itself when a device can't keep up
- **Battery saver** for long trips

### Extras
- Skip the logos and opening movies
- Practice options: your AC can't be destroyed, or enemies stand still
- Shows the game in Discord, if you want

## The discs you need

| Game | Serial number |
|---|---|
| Armored Core | SCUS-94182 |
| Armored Core: Project Phantasma | SLUS-00670 |
| Armored Core: Master of Arena, disc 1 | SLUS-01030 |
| Armored Core: Master of Arena, disc 2 (only for Ex Arena) | SLUS-01081 |

Packed images (`.chd`, `.pbp`, `.zip`) have to be unpacked to `.cue` and `.bin` first. Only these American
releases are supported here.

## Windows

1. Download the Windows `.zip` from **Releases** and unzip it into a folder of your own.
2. Put your discs into the `game` folder.
3. Start `Armored Core Gen 1 Trilogy.exe`.

The first start prepares the games from your discs, which can take 15 minutes or more on a slow PC.
After that it goes straight to the menu. Windows may show "Windows protected your PC", because the
program is new and not signed: "More info", then "Run anyway".

Needs Windows 10 or 11 (64 bit), OpenGL 3.3 and about 2 GB besides the discs. `F1` opens the settings
(on a controller: Start and Select together).

## AYN Thor

1. Copy your discs to the Thor, into any folder.
2. Download the `.apk` from **Releases** and install it.
3. Open the app, allow it to read files, and show it the folder with your discs.

It prepares the games on the device itself. No PC is needed. The Back button opens the settings.

**Other Android devices:** the app is made for the Thor and has been tested on nothing else. It may
run on other 64-bit ARM handhelds with Android 11 or newer, but there is no promise. There are no
touch controls, so a phone needs a controller. If you try it, an issue saying how it went is welcome.

## Known limits

- American releases only (for now!)
- Playing against a second player (VS Mode, by link cable) has not been tried and probably does not work

## Something is wrong?

Open an issue and say which game, which device, and what you did. Please attach `last-run.log` from
the `Saves` folder (copy it before you start the program again). Never attach any part of a game.

## Thank you, badbeaver

**[Re-Armored Core](https://github.com/badbeaver/re-armored-core), by badbeaver and contributors**, is why any of this is possible. Before this project
wrote its first line, they had already:

- taken the games' code apart and built the **recompiler** that translates it
- written the **replacement for the PlayStation's hardware**: graphics, geometry, sound, disc, memory cards
- brought **Armored Core** to Windows and Linux, playable from start to finish, and Project Phantasma with it
- built the **high-resolution renderer**, anti-aliasing, widescreen, smooth motion and the CRT filter
- added **mouse aim and proper twin-stick controls** to a game from 1997
- documented all of it, and released it under a licence that lets others build on it

That is a staggering amount of careful work, done for the love of these games. Every feature in this
README either comes from them or stands on what they made. Their own README is kept
[here](docs/Re-Armored%20Core%20README.md). **Please go and give [their project](https://github.com/badbeaver/re-armored-core) a star.**

What this project adds: Master of Arena, the single program with its menu, the preparing of the games
from your discs without any tools to install, the AYN Thor version with its second screen and its
on-device translator, save states, bringing pilots along, vibration, the clearer sound, and a lot of
tuning for handhelds.

Thanks also to the people behind [SDL](https://libsdl.org), [Dear ImGui](https://github.com/ocornut/imgui),
splat, spimdisasm, rabbitizer and LLVM, and above all to **FromSoftware**, for making games worth all this
almost thirty years later.

## For developers

`Update everything.cmd` builds the Windows version with the discs in `game`; `Build Android app.cmd`
builds the Thor's app. `docs` explains how the translation works.

- `tools/recomp/recomp.py` translates the games' code to C, for Windows
- `src/translate/translate.c` translates it to ARM64 on the device, for the Thor. `maps.c` tells it where
  the functions are: addresses only, no code of the games
- `src/runtime` stands in for the PlayStation's hardware

This project was made with AI assistance, as was Re-Armored Core.

## Legal

A fan project, not affiliated with or endorsed by FromSoftware or Sony Interactive Entertainment.
*Armored Core* is a trademark of FromSoftware, Inc. The code here is under the [MIT licence](LICENSE), which
does not cover the games, the pictures of them on this page, or anything made from your discs: that stays
yours to keep and not to share.
