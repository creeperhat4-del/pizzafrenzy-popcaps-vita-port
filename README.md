# Pizza Frenzy for PS Vita (from the PC version)

An unofficial port of the Windows version of Pizza Frenzy (Sprout Games / PopCap Games, 2005) to the PlayStation Vita. It
uses static recompilation. The game's x86 program is translated to C ahead of time and built for the Vita's ARM CPU. It is not
emulation.

The translator, **pop86**, and the Vita side were written for this port. The port is not based on another port. All
projects it uses are listed under [Credits](#credits).

Speed mode plays from the first day to the last, with the bonus rounds, sound, music, saves and trophies. Some things are
not tested enough yet, and there are known bugs. See [Status](#status).

## Please read first: this port is vibecoded

Almost all of the port's code and documentation was written by an AI coding assistant. I directed the work, tested it on a
real Vita and made the decisions, but I did not write or review the code line by line.

I did it this way because I have a full-time job. I don't have the time to reverse engineer and port a game by hand, and I
just want to play these games on the go. If you would rather not use or support AI-assisted software, that is a fair
position. Please don't download it, and no hard feelings.

## Screenshots

Taken on a PS Vita.

| | |
|---|---|
| ![Main menu](docs/screenshots/menu.png) | ![A day in Speed mode](docs/screenshots/day.png) |
| Main menu, with the controller's selection frame and button prompts | A day in Speed mode: the stick moves the pointer |
| ![Bonus round](docs/screenshots/bonus_round.png) | ![Topping selection](docs/screenshots/toppings.png) |
| The bonus round (a trophy just unlocked) | Choosing the day's toppings |
| ![Bonus report](docs/screenshots/daily_report.png) | ![Story](docs/screenshots/story.png) |
| The bonus report | A story between days ("Circle to skip") |

## About this account

The account hosting this repository is a throwaway account, created only for these releases.

- **Please do not send direct messages to this account** in any form. They will not be read or answered.
- **If you find a problem, open an issue in the [Issues](../../issues) tab** of this repository. Include your Vita model,
  firmware, plugins and what you did when it went wrong. Logs help (see [Logs](#logs)).

## No game files included

This repository does **not** contain the game: no executable, no code generated from it, no data files, no pictures and no
sounds. You need your own legally obtained copy of Pizza Frenzy for Windows.

The VPK on the Releases page contains the program: the port's own code and the game's program, translated to C and compiled
for the Vita. Apart from the LiveArea pictures, the two pictures of the first-launch screen and the trophy pack's icons, which
are composed from the game's own art, it contains no pictures, sounds, music or data files of the game and not the original
executable. It does not run without them. You copy your game's folder to `ux0:data/popcap/pizza/` on your Vita (see [Installing](#installing)).

The program never downloads anything, and neither it nor the build script tells you where to get the game. Please do not
ask for game files or links to them in the issues, and don't post any.

## Status

Working:

- Boots to the menus and plays Speed mode, including the bonus rounds where you decorate a pizza, the stories between
  days and the high scores.
- Saves and progress, with the game's own player profiles. When the game asks for a name, the Vita's keyboard opens with
  your Vita username already typed in (the game allows 8 characters). You can change it there, and SWITCH PLAYERS still
  makes more profiles.
- Save backups: after the save changes, the port keeps the last three copies (see [Saves](#saves)). If the save is damaged,
  for example by a flat battery while the game is writing it, the port puts the newest good copy back when it starts.
- QUIT on the main menu goes back to the LiveArea.
- No global high scores: GameHouse's server is long gone, so the "See Global Scores" button and the question after a game
  whether to post the score there are removed. HIGH SCORES shows your own scores.
- On the first launch a screen shows while the drawing shaders are prepared (a pizza fills up as they are done; a second or
  two). Later launches skip it.
- OPTIONS has only the settings that make sense on the Vita: sound, music and the story replay. FULL SCREEN is removed.
- Sound effects and music. The sounds are converted once on your PC, so the Vita does not decode them while you play.
- Controls for the Vita's buttons and touch screen, with button prompts at the sides of the screen (see [Controls](#controls)).
- The game's words for the mouse and keyboard are changed for the controller where it talks about them ("Circle to skip").
- Trophies, 28 of them with a platinum, with icons made from the game's own art. This needs the NoTrpDrm plugin, see
  [Trophies](#trophies).
- The game is 4:3. The bars at the sides of the 16:9 screen show the game's picture continued, blurred and darkened.

Known issues:

- **Crash after the final day.** The Windows game is known to crash there. Right after the last day it asks whether to post
  the score to GameHouse's global high-score list, whose server is gone; that is the likely cause. The port never asks (it has
  no global high scores), and in tests on a PC it goes on to the high scores and the menu without a crash. Not yet confirmed
  on a Vita.
- Memory mode and Simon Says mode are much less tested than Speed mode.
- The help pictures (the "How to play" pages) still show the PC's mouse in their painted text.
- Long sessions are not tested enough yet.

### Controls

| Action | Vita |
|---|---|
| Move the pointer (in the game) | Left stick |
| Nudge the pointer a little | D-pad |
| Click (pick up, stack, deliver, choose) | Cross |
| Put the carried pizza back | Circle |
| Pause | START |
| Menus: move between buttons / press | D-pad / Cross |
| Menus: back, skip a story | Circle |
| Menus: previous / next page | L / R |
| Type a name | Opens by itself when the game asks; Triangle opens it in other text boxes |

In the menus a gold frame shows the selected button. The bars at the sides show what each button does at that moment.

Touch screen: tap buttons in the menus. In a day, drag a pizza from its customer to the right kitchen to deliver it, or onto
an order of the same pizza to stack them. If you drop it anywhere else, it goes back to where it came from.

### Frame rate

The game runs at its own pace of 30 frames per second. Measured on a PS Vita at 444 MHz: 28 to 30 fps in play. The port sets
the CPU to 444 MHz by itself.

## Requirements

To play:

- A PS Vita or PS TV on HENkaku/Ensō.
- `libshacccg.suprx` at `ur0:data/libshacccg.suprx`. The port uses it once, on the first launch, to prepare its drawing
  shaders. It is a Sony module, so it is not included here. You have to extract it on your own console.
- Your own copy of Pizza Frenzy for Windows. `build.sh` checks that your `PizzaFrenzy.exe` is the version this port was made
  for (SHA-256 `a0a950af060dcb3e426e31db32134d2ad4096b2b5bc437f9358f705b23f3c501`) and stops if it is another one.
- About 40 MB of free space on `ux0:`.
- [NoTrpDrm](https://github.com/Rinnegatamante/NoTrpDrm), only for trophies.

To make the data folder: a Linux PC with Python 3 (with venv), gcc, pkg-config and the development files of SDL2,
libopenmpt, libvorbis, OpenJPEG and libjpeg.

To build the VPK yourself as well: also git, curl, CMake and Ninja.

## Installing

1. Download `pizzafrenzy.vpk` from the [Releases](../../releases) page and install it with VitaShell.
2. Make the data folder from your own copy of the game on a Linux PC:

   ```
   git clone <this repository> && cd <the folder>
   ./build.sh --data-only "/path/to/your Pizza Frenzy folder"
   ```

   The folder is the one with `PizzaFrenzy.exe` and `PizzaFrenzy.saf` in it. This takes a few minutes: the script
   translates the game's program for your PC and lets the game convert its own sounds once.
3. Copy the folder `release/pizza/` to `ux0:data/popcap/` on the Vita, so that the game is in `ux0:data/popcap/pizza/`.
   Never share this folder: it is made from your copy of the game.
4. Start the game.

To update, install the new VPK over the old one. Your saves and the data folder stay.

## Building

You only need this to build the VPK yourself. One command does everything: it translates your copy of the game, builds the
VPK and makes the data folder.

```
git clone <this repository> && cd <the folder>
./build.sh "/path/to/your Pizza Frenzy folder"
```

The result is in `release/`:

| Result | What to do with it |
|---|---|
| `release/pizzafrenzy.vpk` | Install it with VitaShell |
| `release/pizza/` | Copy this folder to `ux0:data/popcap/` on the Vita |

- The folder is made from your copy of the game. Never share it.
- VitaSDK is installed to `~/vitasdk` if you don't have it. OpenJPEG is downloaded and built for the Vita.
- If a step fails, the script shows the end of its log. Fix the cause and run the same command again; finished steps are
  not repeated.
- The VPK you build has the LiveArea pictures, the first-launch screen's pictures and the trophy pack too: the script
  makes them from your copy of the game.

### What is in `pop86/`

- `pop86.py`: the translator. It reads the game's program and writes it as C (into `work/`, never into the repository).
- `win32.c`, `win_*.h`: the Windows functions the game calls (files, windows, DirectDraw, DirectSound, registry).
- `host_vita.c`: the Vita side: picture, GPU drawing, sound, buttons, touch screen, on-screen keyboard.
- `host_sdl.c`: the PC side, used to convert the sounds and to test.
- `hooks.c`, `native/pizza/`: functions of the game rewritten as native code, because the translated ones are too slow on the
  Vita (image scaling and filters, JPEG decoding, drawing), plus the controller, touch, trophies, the reworded texts,
  the player name from the Vita's username and the removed global high scores.
- `hooks/pizza.txt`: which parts of the game's program the native functions replace.
- `pad.h`, `touch.h`: the controller and touch controls; `bars.h`: the side bars.
- `trophy_vita.c`, `trophy_pack.py`, `native/pizza/trophies.txt`: the trophies and the trophy pack.
- `tools/livearea_pizza.py`: makes the LiveArea pictures and the first-launch screen's pictures from the game's own art.

## Saves

The save is in `ux0:data/popcap/pizza/save/`. The backups are in `ux0:data/popcap/pizza/save/backup/1/` (newest) to `3/`
(oldest), each with a `list.txt` that the port checks before putting a copy back. To move your progress to another Vita,
copy the whole `save` folder.

## Trophies

Trophies need the [NoTrpDrm](https://github.com/Rinnegatamante/NoTrpDrm) plugin. The VPK has the trophy pack in it:

1. Install NoTrpDrm and restart the Vita.
2. Start the game. The Vita installs the trophies once, on the main menu.

## Logs

The port writes a log to `ux0:data/popcap/pizza/log.txt`, a new one at every start. Attach it to bug reports, after removing
anything personal.

## License

MIT. See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md). The license covers the port's own code. Pizza Frenzy, its program and
its art belong to their owners.

**Source code.** All of the port's source is here, and `build.sh` builds the same program as the VPK in the releases. The one
part that can't be published is the C code translated from the game's program, because it belongs to the game's owners. Your
PC makes it from your own copy during the build.

**Libraries under the LGPL.** The program contains vitaShaRK (LGPL-3.0), SceShaccCgExt (LGPL-2.1), Pthreads-embedded
(LGPL-2.1) and mpg123 (LGPL-2.1). You can replace any of them by your own version and build the program again with
`build.sh`: they are taken from your VitaSDK. All license texts are in `LICENSES.txt` in the VPK and in
[licenses/LICENSES.txt](licenses/LICENSES.txt).

## Credits

This port would not exist without:

- [VitaSDK](https://vitasdk.org) and its libraries;
- [vita2d](https://github.com/xerpi/libvita2d), by xerpi;
- [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) and [NoTrpDrm](https://github.com/Rinnegatamante/NoTrpDrm), by
  Rinnegatamante;
- [SceShaccCgExt](https://github.com/bythos14/SceShaccCgExt), by bythos14;
- [SDL](https://libsdl.org), [libopenmpt](https://lib.openmpt.org), [libvorbis and libogg](https://xiph.org),
  [mpg123](https://www.mpg123.de), [libjpeg-turbo](https://libjpeg-turbo.org), [OpenJPEG](https://www.openjpeg.org),
  [zlib](https://zlib.net) and [minimp3](https://github.com/lieff/minimp3);
- [Capstone](https://www.capstone-engine.org), the disassembler the translator uses on your PC;
- [Vita3K](https://vita3k.org), for testing.

The full list is in [NOTICE.md](NOTICE.md).

## Disclaimer

Pizza Frenzy is a game by Sprout Games, published by PopCap Games. PopCap is a trademark of Electronic Arts Inc. PlayStation
and PS Vita are trademarks of Sony Interactive Entertainment Inc. Windows is a trademark of Microsoft Corporation. This is a
fan project. It is not affiliated with, endorsed by or sponsored by any of them. It is provided as is, without warranty. Use
it at your own risk.
