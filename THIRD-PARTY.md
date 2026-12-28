# Who made what

This repo has my patches and scripts, one fix adapted from somebody else's, and a few screenshots. `./prepare` downloads the engine, `./build` builds it, and `./package` adds your game and the mods. This page covers all of that.

## Please don't share what you build

The downloaded engine and its data file, `ce.dat`, have parts from sfall, which is under the GPL 3, and from FISSION. I don't know of a permission to pass all of that on together. So build it for yourself, and please don't share `out/`, `ce.dat`, `engine/` or a packaged game.

## Fallout 2 Community Edition

This is the engine. Alexander Batalov made [the first one](https://github.com/alexbatalov/fallout2-ce), and many others have worked on [the one used here](https://github.com/fallout2-ce/fallout2-ce/tree/f615c73878f92dbe71c7c2abb21fcb09817667b3). It's under the [Sustainable Use License 1.0](https://github.com/fallout2-ce/fallout2-ce/blob/f615c73878f92dbe71c7c2abb21fcb09817667b3/LICENSE.md). The same text is in `LICENSE` here, and in `licenses/fallout2-ce.md` in a built copy.

My changes to it are the patches in `fixes/` and `flip/`, which quote parts of its code. They and the rest of my files are under the same license. `MODIFIED.txt` goes with every build, and says that it's changed.

## A fix by somebody else

`borrowed/Avoid-reading-incomplete-audio-frames.patch` is adapted from [a commit by cacuracaptors](https://github.com/cacuracaptors/fallout1-ce-miyoomini/commit/82a98c49571c215af2e06ea371f94011a820a698) in their Fallout 1 CE for the Miyoo Mini, under the same Sustainable Use License. The original shortens the last write. This one only passes on whole frames.

## Inside the engine

These come with the engine's source code and end up in the built `fallout2-ce`. My patches don't change them.

| Part | Author | License |
|---|---|---|
| Code adapted from [sfall](https://github.com/sfall-team/sfall), see below | Copyright (C) 2008-2025 The sfall team | GPL 3 or later, [text](licenses/sfall-GPL-3.0.txt) |
| [fpattern](https://github.com/Loadmaster/fpattern/tree/96f42d01b0879a0f8938ec9cb6046209c4a19f3d) 1.9, [changed](https://github.com/alexbatalov/fpattern/tree/992b9685380ebb6bfd037856ececec1da2e3742e) by the engine's authors for Windows paths | David R. Tribble | MIT, [text](licenses/fpattern.txt) |
| [LodePNG](https://github.com/lvandeve/lodepng/tree/3caa2cc5e741fe98b5109859f77489c8e2fd3d40) 20250506 | Lode Vandevenne | zlib, [text](licenses/lodepng.txt) |
| [stb_vorbis](https://github.com/nothings/stb/blob/1ee679ca2ef753a528db5ba6801e1067b40481b8/stb_vorbis.c) 1.22 | Sean Barrett and contributors | MIT or public domain, [text](licenses/stb_vorbis.txt) |

The parts from sfall that I know of:

- In `src/sfall_metarules.cc`, comparing and formatting text follows sfall's [Utils.cpp](https://github.com/sfall-team/sfall/blob/71ecec3d405bd5e945f157954618b169e60068fe/sfall/Modules/Scripting/Handlers/Utils.cpp).
- In `src/sfall_arrays.cc`, a part of making arrays follows its [Arrays.cpp](https://github.com/sfall-team/sfall/blob/ca3df3347d2776b83bd6edb480b8b4845731af63/sfall/Modules/Scripting/Arrays.cpp).
- `src/scan_unimplemented_sfall.h` has [its](https://github.com/sfall-team/sfall/tree/930d1e8a032388c1989b0e9f7a469f570e44f621/sfall/Modules/Scripting) lists of script functions.

The compiler adds small pieces to every program. Some are from GCC 12, under the GPL 3 with the [GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html). Others are the startup files of glibc 2.36, under the LGPL 2.1 or later. Some of those files have an exception for linking, and [start.S](https://github.com/bminor/glibc/blob/glibc-2.36/sysdeps/aarch64/start.S) doesn't.

## Inside ce.dat

It's the engine's data file, packed without changes. Most of it is by the engine's authors. The rest:

| Files | Author | License |
|---|---|---|
| `barter_e.frm`, `trade_e.frm`, `iface_apbar_e.frm` and `worldmap.frm`, unchanged from [sfall](https://github.com/sfall-team/sfall/tree/ca3df3347d2776b83bd6edb480b8b4845731af63/artifacts/sfall_dat/dat_en/art/intrface) | The sfall team | sfall is under the GPL 3, [text](licenses/sfall-GPL-3.0.txt) |
| `scripts/gl_highlighting.int`, unchanged from sfall. Its [source](https://github.com/sfall-team/sfall/blob/ca3df3347d2776b83bd6edb480b8b4845731af63/artifacts/mods/gl_highlighting.ssl) uses [other files there](https://github.com/sfall-team/sfall/tree/ca3df3347d2776b83bd6edb480b8b4845731af63/artifacts) | NovaRain, phobos2077, Mr.Stalin and burner1024 | GPL 3, [text](licenses/sfall-GPL-3.0.txt) |
| `invbox2.png` and `loot2.png`, [adapted](https://github.com/fallout2-ce/fallout2-ce/pull/413) by Mike Klaas from [FISSION](https://github.com/cambragol/fission-ce/tree/67309bd2d835a44d83630c13f0ed91a786188195) | Golbolco and Cambragol | FISSION is under the [Sustainable Use License 1.0](https://github.com/cambragol/fission-ce/blob/ed54517011434f7e95d78f483bef89326bbbe074/LICENSE.md) |

This art looks based on the game's own menus. I haven't found a permission from the game's owners for that.

## The other tool in out

`ce-dat-tool` comes from the engine's source too. `./package` uses it to unpack Fallout 1, and it isn't copied to the card. [Mike Klaas](https://github.com/fallout2-ce/fallout2-ce/commit/066595f6837cd146eb5c9341885de5762b78dd5b) adapted its unpacking from [Alexander Batalov's Fallout 1 CE](https://github.com/alexbatalov/fallout1-ce/blob/0609bcfd0ec40ff0571d0f57fab2821eb461dc8b/src/plib/db/lzss.cc), under the Sustainable Use License. It also has fpattern in it, and uses SDL 2 and zlib.

## The launchers

The first lines of the files in `launchers/` are adapted from how [PortMaster's ports](https://github.com/PortsMaster/PortMaster-GUI/blob/2e81bd9c66bf63b0b8756448659dda241be14e1b/tools/test_suite/PortMaster%20Test%20Suite.sh) start. Copyright (c) 2023-2025 Jacob, MIT, [text](licenses/portmaster.txt).

## What ./package puts together

None of this is in the repo. It comes from your own files, and stays in your own copy.

- Fallout and Fallout 2.
- [Restoration Project Updated](https://github.com/BGforgeNet/Fallout2_Restoration_Project/tree/e0f0afed931973ee2877aab0098f435a01478f9c) 2.4.35, or [2.4.34](https://github.com/BGforgeNet/Fallout2_Restoration_Project/tree/2c5aff7c413271236e030d302c44cf006637e034), by killap, BGforge and [many others](https://github.com/BGforgeNet/Fallout2_Restoration_Project/blob/e0f0afed931973ee2877aab0098f435a01478f9c/docs/credits.md). It brings other mods with it, and [its own script](https://github.com/BGforgeNet/Fallout2_Restoration_Project/blob/e0f0afed931973ee2877aab0098f435a01478f9c/extra/package.sh) lists them.
- [Fallout et tu](https://github.com/rotators/Fo1in2/tree/77a8c057f53471e3c1710b968ff313a0a7c87099) 2.0.3911, by its authors.
- With both mods: files from sfall, and from the High Resolution Patch by Matt "Mash" Wells.

`./package` picks the files it needs, changes some settings, and writes the list of mods again. I haven't found a license that covers all of these mods, so get them from their authors.

## Used, but not included

- On the Flip: SDL 2, zlib, the C and C++ libraries, PortMaster and [spruceOS](https://github.com/spruceUI/spruceOS).
- On your computer: the Debian packages that the `Dockerfile` names. They stay in the Docker image.

The letters in the button guide and on the on-screen keyboard are drawn from `flip/files/src/flip_guide.h`. There are no font files.

## Screenshots

The art and text in `screenshots/` belong to their respective owners. My license doesn't cover them, and they're only there to show the changes.

- Fallout was made by Interplay, and Fallout 2 by Black Isle Studios. Both are now published by Bethesda Softworks. The Fallout 2 pictures have no mods in them.
- The Fallout 1 pictures show Fallout et tu, by [its authors](https://github.com/rotators/Fo1in2/tree/77a8c057f53471e3c1710b968ff313a0a7c87099).

Fallout, Fallout 2 and Fallout Tactics are trademarks or registered trademarks of Bethesda Softworks LLC, a ZeniMax Media company, in the U.S. and/or other countries.
