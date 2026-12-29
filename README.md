# Fallout 1 and 2 for the Miyoo Flip

Play Fallout 1 and Fallout 2 on the Miyoo Flip, a small handheld, with its buttons and on its small screen. You bring your own copy of the games. This repo has my changes to [Fallout 2 Community Edition](https://github.com/fallout2-ce/fallout2-ce), the engine that runs Fallout 2 on today's systems, and the scripts that build it and put it together with your games. Fallout 1 runs on it too, through the [Fallout et tu](https://github.com/rotators/Fo1in2) mod.

This is my personal project, not a part of any of those. If something breaks, please open an issue here and don't bother their authors with it.

The story behind it is in my blog post, [Old cRPGs on a Cheap Plastic Handheld](https://max.engineer/miyoo-flip-crpgs).

## Screenshots

Taken at the Flip's own size, 640x480.

### Fallout 2

<table>
<tr>
<td width="50%"><img src="screenshots/fallout2-conversation-before.png" width="640" alt="A notice board in Klamath in the unchanged engine, with small text in the middle of the screen"><br><b>Before:</b> a conversation in the unchanged engine</td>
<td width="50%"><img src="screenshots/fallout2-conversation.png" width="640" alt="The same notice board with large text across the whole screen, and reply 3 outlined"><br><b>After:</b> press down for large text. A says the outlined reply.</td>
</tr>
<tr>
<td width="50%"><img src="screenshots/fallout2-zoom.png" width="640" alt="Arroyo at 2x zoom, with a marker under a villager and the words A, Talk: Arroyo Villager"><br>R3 zooms in, here to 2x. A talks to the villager with the marker.</td>
<td width="50%"><img src="screenshots/fallout2-fight.png" width="640" alt="A fight in a temple. An ant is outlined, with 40% in large digits and the action points it takes"><br>L1 aims at the next target, and shows your chance to hit. A walks up and attacks.</td>
</tr>
</table>

### Fallout 1

<table>
<tr>
<td width="50%"><img src="screenshots/fallout1-whats-near.png" width="640" alt="Shady Sands, with a marker under one of the people and the words A, Talk: Shady Sands Citizen, L1 2 of 2"><br>A does what the screen says. L1 picks the next person or thing nearby.</td>
<td width="50%"><img src="screenshots/fallout1-ask-about.png" width="640" alt="An on-screen keyboard under the question Ask about what, with the word vault typed in"><br>Y in a conversation asks about a topic, with an on-screen keyboard.</td>
</tr>
<tr>
<td width="50%"><img src="screenshots/fallout1-world-map.png" width="640" alt="The world map, with Shady Sands outlined and the words about 7 days"><br>Up and down pick a town, and show how far it is. A goes there.</td>
<td width="50%"><img src="screenshots/fallout1-button-guide.png" width="640" alt="A list of all buttons and what they do"><br>Hold Select for the buttons.</td>
</tr>
</table>

The art and text in these pictures belong to their respective owners. My license doesn't cover them, and they're only here to show the changes. The Fallout 1 pictures show the Fallout et tu mod. [More about that](THIRD-PARTY.md#screenshots).

## What it adds

- You walk with the D-pad, and run by holding Y. The right stick is the pointer.
- A does the obvious thing. After a step, what's near gets a mark and a name: talk, open, take, loot or use. It never attacks or steals.
- The map zooms up to 2x, and conversations have large text.
- The menus work with buttons: inventory, trade, loot, Pip-Boy, character sheet, saves, the world map, new games. A few things, like the sliders in the preferences, still need the pointer.
- In combat, L1 aims at the next target, and shows a large hit chance or the reason there's no shot.
- There's an on-screen keyboard for names, and for "Tell me about" in Fallout 1.
- It keeps your place. When spruceOS shuts down with the game open, the game saves by itself, and the next start goes back to the same spot. It can't do that if the power just goes, or at every moment of the game, so keep saving by hand too. It doesn't touch your own saves.
- It draws much less when nothing on the screen moves. That should be easier on the battery, but I haven't measured it. The Select menu shows the charge.
- There are fixes for the engine that aren't about the Flip. Anybody can use those, on any device: see [Only the fixes](#only-the-fixes).

## What you need

- A Miyoo Flip (not the Mini Flip) with [spruceOS](https://github.com/spruceUI/spruceOS) 4.7. Its PortMaster has to be set up, as it is after spruceOS's first start. I haven't tried other versions or handhelds.
- A Mac or Linux computer with [Docker](https://docs.docker.com/get-started/get-docker/), Git and Bash. On Windows, WSL should do, but I haven't tried it. The build is for ARM. Macs with an M chip run it directly. PCs need [QEMU for Docker](https://docs.docker.com/build/building/multi-platform/#qemu), and are slower.
- About 4 GB of free space for the build tools and one game, and up to 1.5 GB on the card for each game.
- The games, in English, installed or unpacked into a folder. Tried with the ones from GOG:

| To play | You need | Mod |
|---|---|---|
| Fallout 2 | [Fallout 2](https://www.gog.com/game/fallout_2) | None |
| Fallout 2 with more places, quests and fixes | Fallout 2 | [Restoration Project Updated](https://github.com/BGforgeNet/Fallout2_Restoration_Project/releases/tag/v2.4.35) 2.4.35, `rpu_v2.4.35.zip`. [2.4.34](https://github.com/BGforgeNet/Fallout2_Restoration_Project/releases/tag/v2.4.34) works too |
| Fallout 1 | [Fallout 1](https://www.gog.com/game/fallout) and Fallout 2 | [Fallout et tu](https://github.com/rotators/Fo1in2/releases/tag/v2.0.3911) 2.0.3911, `Fallout1in2.zip` |

**Version 2.4.35 can crash in Vault City.** Once Old Joe has sent you to Happy Harry for weapons, Harry says something odd, and your first answer ends the game. [The fix](https://github.com/BGforgeNet/Fallout2_Restoration_Project/pull/424) isn't in a release yet. Save before you talk to him. If you need that errand, 2.4.34 doesn't have the bug, and saves work with both.

Take the zip files, not the installers, and leave them zipped. The engine changes don't need the Restoration Project. Fallout 1 does need Fallout et tu.

GOG's installers are for Windows. On other systems, [innoextract](https://constexpr.org/innoextract/) unpacks them. The folder you need is the one with `master.dat` and `critter.dat` in it.

## Steps

If you use an AI agent, point it at this repo and tell it where your games are. [AGENTS.md](AGENTS.md) walks it through all of this.

**1. Build the engine.** The first time takes a few minutes.

```sh
./build
```

**2. Add your game.** Use one of these, with your own paths:

```sh
./package fallout2     "path/to/Fallout 2"
./package fallout2-rpu "path/to/Fallout 2" path/to/rpu_v2.4.35.zip
./package fallout1     "path/to/Fallout 2" path/to/Fallout1in2.zip "path/to/Fallout 1"
```

It only reads your files, and makes a folder called `card`. Some settings in there differ from the engine's defaults. Most unlocked doors open when you walk into them, and the inventory has two columns. In Fallout 2, subtitles are on, text stays longer, and the menus move 1.5 times as fast. To change any of that, edit the files in `settings` first, or `fallout2.cfg` in the game's folder later.

**3. Copy it to the card.** Turn the Flip off, and put its card into the computer. Copy the new folder and the `.sh` file from `card/Roms/ports` into `Roms/ports` on the card. Then eject the card.

If the card has that game's folder already, your saves are in it. Don't replace the folder. See [Updating](#updating).

**4. Play.** The game is under Ports: "Fallout 2", "Fallout 2 - RPU" or "Fallout - Et Tu". If it isn't, refresh the list of games.

Fallout et tu has a lot of extra content. Some of it is on, and some is off, like the motorcycle and the expanded ending. To choose, edit `fo1ettu/Fallout1in2/config/fo1_settings.ini` before you start a new game. Changing it later can damage saves.

## Controls

Hold Select for a guide on the screen. It doesn't pause the game.

### On the map

| Button | What it does |
|---|---|
| D-pad | Walk |
| Y, held while walking | Run |
| A | Use what's marked, or click |
| L1 | Next thing to use. With nothing near, center the map |
| Right stick | Move the pointer |
| Left stick | Look around |
| B | Change the pointer: walk, look, use |
| X | Inventory |
| R1 | Skilldex. Held: move the pointer slowly |
| L2 | Other hand |
| R2 | Next way to use what's in the hand |
| L3, R3 | Zoom out, zoom in |
| Start | Options, or back |

The D-pad walks while the pointer is the walking hexagon. With another pointer it moves the pointer. If it doesn't walk, press B.

### With Select

| Buttons | What it does |
|---|---|
| Select, tapped | Skilldex, Pip-Boy, character, local map, and healing items |
| Select + R2 | Save |
| Select + L2 | Load |
| Select + L1 | Local map |
| Select + R1 | Show items, containers and bodies |
| Select + X | Sneak |
| Select + Y | Start or end combat |
| Select + right stick | Up: character. Down: inventory. Left: skills. Right: Pip-Boy |
| Select + L3 | Switch to the other layout: the D-pad and left stick point, the right stick looks around |
| Select + D-pad, Restoration Project only | Tell your party. Up: regroup. Down: loot. Left: holster. Right: heal |

### In combat

- L1: aim at the next target. That's anybody on the screen who isn't on your side, so bystanders too. Check the name before you attack.
- A: attack
- Y: end your turn
- Select + Y: end combat, if the enemies allow it
- Aimed shots: the D-pad picks the body part, A shoots, B cancels
- Too far for a melee attack: the screen shows the chance and the cost of walking up and attacking. A does it.

### In conversations

- D-pad up and down: pick a reply in large text. A says it, B returns to the whole screen.
- Left and right: turn the pages of a long speech
- Select + X, A, B, Y: replies 1 to 4
- L2: trade. R2: read back. X: tell a companion how to fight. Y: ask about a topic, in Fallout 1, if they take questions.

### In menus

- D-pad: pick. A: choose. B: back. R3: enlarge the screen, L3 to undo it.
- Inventory: left and right change the side, L2 and R2 turn pages, L1 examines, Y does the usual thing
- Loot: A moves a thing, and asks how many if there's a stack. X moves the whole stack. Y takes everything, except when you steal.
- Trade: the same, but Y makes the offer. X on the money adds what's missing for an even trade.
- How many: up and down by 1, left and right by 10
- Pip-Boy: L1 and R1 change tabs, L2 and R2 turn pages
- Character: L1 and R1 change the section, Y is done, B cancels
- New game: left and right show the characters, A takes one, X changes it, Y makes a new one
- Saving: pick a slot, then Y twice. The name is filled in.
- Keyboard: A types, B deletes, X is a space, L1 changes the case, Y is done, Start cancels
- World map: up and down pick a town, A goes there or goes in, B stops, Y explores where you are, L1 finds you

In most menus, moving the pointer stick turns A into a click, until the next press of the D-pad.

## Saves

They're in the game's folder on the card, in `data/SAVEGAME`. For Fallout 1 that's `fo1ettu/Fallout1in2/data/SAVEGAME`. Copy that whole folder to back them up. `SLOT1001` in it is the place that the game keeps by itself.

Each game here has its own saves. Those from Windows, or from Fallout 1 itself, aren't meant to work.

## Updating

Get the changes and run `./build` again. Then copy these from `out` over the ones on the card: `fallout2-ce`, `ce.dat`, `MODIFIED.txt`, `THIRD-PARTY.md` and the `licenses` folder. They go into the game's folder, `fo2` or `fo2rpu`. For Fallout 1, that's `fo1ettu/Fallout1in2`, one folder deeper. Saves and settings stay.

To go from Restoration Project 2.4.34 to 2.4.35 as well, move the old `card` folder away and run `./package` again. Then replace two things in `fo2rpu` on the card with the new ones: the `mods` folder and `ddraw.ini`. The game uses nothing else that changed. Leave the `data` folder alone, because your saves are in it. They work with both versions.

## Removing it

Delete the game's folder and its `.sh` file from `Roms/ports` on the card. Nothing else on the Flip changes. Your saves are in that folder, so copy them first if you want them.

## If it doesn't start

Look at `log.txt` in the game's folder on the card. It names what's missing.

## Only the fixes

`fixes` has one patch for each bug, made for the engine as it is, without anything for the Flip. `borrowed` has a fix that somebody else made. To add them all to a fresh copy of the engine in the `engine` folder:

```sh
./prepare fixes
```

Or put a single one on your own copy:

```sh
git am /path/to/fixes/NAME.patch
```

`fixes/series` has the order, and says which ones need another one first. `upstream.env` has the version of the engine that they were made for.

## What's in this repo

| | |
|---|---|
| `fixes`, `borrowed` | Fixes that any player of the engine could use |
| `flip` | Everything for the Flip: buttons, large text, keeping your place |
| `settings`, `launchers` | What `./package` puts next to your game |
| `screenshots` | The pictures above |
| `prepare`, `build`, `Dockerfile`, `package` | The steps above |

Apart from the screenshots, there's nothing from the games here, no mods, and no builds.

## License

The engine is under the [Sustainable Use License](LICENSE), and so are my changes to it. You may use and change them for yourself, or inside your own business. You may pass them on only free of charge and for non-commercial purposes.

This repo has only patches, not the engine. The engine that `./build` downloads also has parts from [sfall](https://github.com/sfall-team/sfall), which is under the GPL 3, and from [FISSION](https://github.com/cambragol/fission-ce). I don't know of a permission to pass all of that on together. So build it for yourself, and please don't share `out`, `ce.dat`, `engine` or a packaged game. [THIRD-PARTY.md](THIRD-PARTY.md) has the credits and the other licenses.

Thanks to Alexander Batalov, who made Fallout 2 Community Edition, and to everybody who has worked on it since.

Fallout, Fallout 2 and Fallout Tactics are trademarks or registered trademarks of Bethesda Softworks LLC, a ZeniMax Media company, in the U.S. and/or other countries. This project isn't connected with them.
