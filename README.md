# Super Mario RPG: Legend of the Seven Stars for 3DS

> **Version 1.0.** First release. A test player that follows only the guide went through the whole story, from the first scene to the ending. It is stronger than a normal party and wins fights by itself, so boss fights and minigames are not tested by hand.

The Super Nintendo game, translated to run directly on the New 3DS, with a bottom screen of its own. It is not a general emulator: the game's own code is turned into a 3DS program ahead of time.

![cover](images/cover.png)

![screens](images/screens.png)

## Support

Donations are very much appreciated, but never required: ☕ [ko-fi.com/mercuryuwu](https://ko-fi.com/mercuryuwu)

## Download

- [Download 1.0 (.zip)](downloads/SuperMarioRPG-3DS-v1.0.zip): `.cia` for FBI and `.3dsx` for the Homebrew Launcher.
  SHA-256 `69dacb21bdbdcbedc99c8d85d117e0ba38ccc9c0228d694823a437546d9e7e28`

**No ROM is included.** You need your own copy: Super Mario RPG: Legend of the Seven Stars (USA), 4 MB, SHA-1 `a4f7539054c359fe3f360b0e6b72e394439fe9df`.

## Install

Your New 3DS, New 3DS XL or New 2DS XL needs custom firmware (Luma3DS).
1. Unzip the download.
2. Put your ROM (`.sfc` or `.smc`, any file name) in `/3ds/SuperMarioRPG/` (or `/roms/snes/`) on the SD card.
3. Install `SuperMarioRPG.cia` with FBI, or start `SuperMarioRPG.3dsx` from the Homebrew Launcher.

If there is no sound, dump the DSP firmware once with DSP1.

## Bottom screen

- **Map:** the place you are in, and the party with faces, HP and level. Tap the map to zoom. In battles the enemies and their HP take its place.
- **Next:** a guide for the whole story. It says what to do next and where. One small red dot marks where to go: the person, the place, or the door to take. The white dot is you. At the edge of the map it shows the direction.
- **Items:** items, equipment and special items.
- **Save:** quick save and load, 3 slots, and the screen size (Original, 4:3, Full).
- **Speed:** 1x, 2x or 4x, the button on the right.

## Controls

| 3DS | Game |
|---|---|
| D-Pad / Circle Pad | D-Pad |
| A / B / X / Y | A / B / X / Y |
| L / R (or ZL / ZR) | L / R |
| SELECT | Select |
| START | Start; while people talk: skip the dialogue (it never answers a question for you) |

The game's own saves are in `/3ds/SuperMarioRPG/SuperMarioRPG.srm`, the format other SNES programs use too. Quick saves are separate.

## Report a bug

Open a [bug report](../../issues/new?template=bug_report.yml) with your 3DS model, the app version, `/3ds/SuperMarioRPG/log.txt` and a photo of the screen. If the guide points the wrong way, please say where you were.

## Build it yourself

See [source/BUILD.txt](source/BUILD.txt). It needs your own ROM. Code made from the ROM is not in this repository's source.

## More 3DS ports

- [Beetle Adventure Racing! (N64)](https://github.com/MercuryUwU/beetle-adventure-racing-3ds)
- [Ogre Battle 64: Person of Lordly Caliber (N64)](https://github.com/MercuryUwU/ogre-battle-64-3ds)
- [Quest 64 (N64)](https://github.com/MercuryUwU/quest-64-3ds)
- [Blast Corps (N64)](https://github.com/MercuryUwU/blast-corps-3ds)
- [Hybrid Heaven (N64)](https://github.com/MercuryUwU/hybrid-heaven-3ds)
- [Harvest Moon 64 (N64)](https://github.com/MercuryUwU/harvest-moon-64-3ds)
- [40 Winks (N64)](https://github.com/MercuryUwU/40-winks-3ds)
- [AeroGauge (N64)](https://github.com/MercuryUwU/aerogauge-3ds)
- [The New Tetris (N64)](https://github.com/MercuryUwU/the-new-tetris-3ds)
- [GoldenEye 007 (N64)](https://github.com/MercuryUwU/goldeneye-007-3ds)
- [007 The World Is Not Enough (N64)](https://github.com/MercuryUwU/007-the-world-is-not-enough-3ds)
- [1080 Snowboarding (N64)](https://github.com/MercuryUwU/1080-snowboarding-3ds)
- [Super Robot Taisen 64 (N64)](https://github.com/MercuryUwU/super-robot-taisen-64-3ds)
- **Super Mario RPG: Legend of the Seven Stars (SNES)** ⬅ this repo
- [Final Fantasy (NES)](https://github.com/MercuryUwU/final-fantasy-3ds)
- [Chase H.Q. II (Genesis)](https://github.com/MercuryUwU/chase-hq-2-3ds)
- [Sonic The Hedgehog (Genesis)](https://github.com/MercuryUwU/sonic-the-hedgehog-3ds)
- [Sonic The Hedgehog 2 (Genesis)](https://github.com/MercuryUwU/sonic-the-hedgehog-2-3ds)
- [Digimon Rumble Arena (PS1)](https://github.com/MercuryUwU/digimon-rumble-arena-3ds)

## Credits and licenses

- 3DS port and testing: [MercuryUwU](https://github.com/MercuryUwU)
- Sound and reference picture code from [LakeSnes](https://github.com/angelo-wf/LakeSnes) by angelo_wf (MIT)
- OpenDSP by Cellenseres (BSD-2)
- DejaVu Sans Bold for the bottom screen's text (Bitstream Vera licence)
- [devkitPro](https://github.com/devkitPro), libctru and citro3d
- Cover, icon and banner: the game's own cover and logo, which belong to their owners

License: MIT (see LICENSE). Other licenses are in [licenses](licenses).

Super Mario RPG is a trademark of its owners. This is a free fan project, not made, approved or supported by Nintendo or the game's publishers. Please don't ask for ROMs or share them.
