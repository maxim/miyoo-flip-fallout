# For AI agents

You're helping someone play Fallout 1 or 2 on their Miyoo Flip. This repository changes the [Fallout 2 Community Edition](https://github.com/fallout2-ce/fallout2-ce) engine for that handheld. `./build` downloads and compiles the engine, `./package` adds the player's own game files, and the result goes onto the Flip's card. [README.md](README.md) has the requirements, controls and file layout. Read it first.

## Rules

- **Only the player's own games.** Never download the games, or the mods from anywhere but their authors' pages in the README. If something is missing, ask the player for it.
- **Never share `card/`, `backup/`, `out/`, `ce.dat` or `engine/`,** or upload them anywhere. `card/` and `backup/` have the player's copy of the game. The downloaded engine and its `ce.dat` have parts from sfall (GPL 3) and FISSION, and no permission is known to pass all of that on together. Players build it for themselves. [THIRD-PARTY.md](THIRD-PARTY.md) has more.
- **Never format, erase or repair the card.** Never delete or replace a game folder on it: the saves are inside.
- **Ask before you write to the card.** Say which volume and which files.
- **Don't edit `fixes/`, `borrowed/`, `flip/` or `upstream.env`** to change something. See "Change something" below.

Run everything from this folder. The card commands are for a Mac. On Linux, use the card's mount point, and unmount it with your system's own tool.

## 1. Check what's needed

```sh
docker info --format '{{.Architecture}}'    # aarch64, or x86_64 with QEMU for Docker
df -h .                                     # at least 4 GB free
ls "path/to/Fallout 2"                      # master.dat and critter.dat, in capitals or not
shasum -a 256 rpu_v2.4.35.zip Fallout1in2.zip
```

- `rpu_v2.4.35.zip`: `6dd7ce01dc02f533f2c178312a0f32cbfd59b60630c2f29b5d4d13d445b72bf8`
- `rpu_v2.4.34.zip`, which works too: `b8f8a9c900a553c4e781e74bcf805f5663bc37b3633ebfbebfc928b70470285e`
- `Fallout1in2.zip` 2.0.3911: `7510d44b55db9f8945100321c859210cf4e77aa3beb4a3958d7c00c82bfc18ee`

Tell the player about a crash in 2.4.35: in Vault City, once Old Joe has sent them to Happy Harry for weapons, their first answer to Harry ends the game. 2.4.34 doesn't have it, and saves work with both. [The fix](https://github.com/BGforgeNet/Fallout2_Restoration_Project/pull/424) will be in a later release. If there is one, say so, and that this repo hasn't been tried with it.

The games have to be in English. Fallout 1 needs the folders of both games.

## 2. Build

```sh
./build
```

Takes minutes the first time. Success: the last line is `Built .../out/fallout2-ce`, and `out/` also has `ce.dat`, `MODIFIED.txt` and `licenses/`. Compiler warnings are normal.

## 3. Package

One of these:

```sh
./package fallout2     "path/to/Fallout 2"
./package fallout2-rpu "path/to/Fallout 2" path/to/rpu_v2.4.35.zip
./package fallout1     "path/to/Fallout 2" path/to/Fallout1in2.zip "path/to/Fallout 1"
```

Success: it ends with `Done.`, after a line with the number of files. `card/Roms/ports` then has a folder and a launcher:

| Game | Folder | Launcher |
|---|---|---|
| `fallout2` | `fo2` | `Fallout 2.sh` |
| `fallout2-rpu` | `fo2rpu` | `Fallout 2 - RPU.sh` |
| `fallout1` | `fo1ettu` | `Fallout - Et Tu.sh` |

## 4. Copy to the card

Ask the player to turn the Flip off and put its card into the computer. Find the volume, and set these for the game you packaged:

```sh
ls /Volumes
CARD=/Volumes/NAME GAME=fo2 LAUNCHER="Fallout 2.sh"
cat "$CARD/spruce/spruce"                                      # 4.7.0. No such file: wrong volume, stop
ls "$CARD/Persistent/portmaster/PortMaster/control.txt"        # missing: start spruceOS once first
df -h "$CARD"                                                  # 1.5 GB free for each game
ls -d "$CARD/Roms/ports/$GAME"                                 # there already: see step 5 instead
```

Tell the player what you're about to copy and where, and wait for a yes. Then:

```sh
rsync -rt "card/Roms/ports/$GAME" "card/Roms/ports/$LAUNCHER" "$CARD/Roms/ports/"
diff -rq "card/Roms/ports/$GAME" "$CARD/Roms/ports/$GAME" && echo same
diskutil eject "$CARD"
```

Success: `same`, then `ejected`. If the Mac says something is still using the card, eject it again a moment later. The player finds the game under Ports.

## 5. Update a game that's on the card

Set `CARD` and `GAME` as in step 4. Back up the whole game first, with its saves. Then replace only the engine and what belongs to it. For Fallout 1 that's one folder deeper.

```sh
ENGINE="$CARD/Roms/ports/$GAME"
[ "$GAME" != fo1ettu ] || ENGINE="$ENGINE/Fallout1in2"
ls "$ENGINE/fallout2-ce" "$ENGINE/ce.dat"                         # No such file: wrong folder, stop
mkdir -p backup
rsync -rt "$CARD/Roms/ports/$GAME" backup/
diff -rq "$CARD/Roms/ports/$GAME" "backup/$GAME" && echo same  # go on only if it says so
```

After the player's yes:

```sh
for item in fallout2-ce ce.dat MODIFIED.txt THIRD-PARTY.md licenses; do   # not cp, which adds "._" files on a Mac
  rsync -rt "out/$item" "$ENGINE/" && diff -rq "out/$item" "$ENGINE/$item" && echo "$item same"
done
diskutil eject "$CARD"
```

Success: five lines that end in `same`. To undo it, copy those five back from the same folder in `backup/`.

To also go from Restoration Project 2.4.34 to 2.4.35, move the old `card/` away and package `fallout2-rpu` again, as in step 3. Do this before you eject the card, after the same backup and yes. Nothing that the game uses changed outside `mods` and `ddraw.ini`. Never use `--delete` on the whole game folder, because the saves are in its `data`.

```sh
NEW=card/Roms/ports/fo2rpu
ls "$NEW/mods/rpu.dat" "$CARD/Roms/ports/fo2rpu/mods/rpu.dat"     # No such file: wrong folder, stop
rsync -rt --delete "$NEW/mods/" "$CARD/Roms/ports/fo2rpu/mods/"
rsync -rt "$NEW/ddraw.ini" "$CARD/Roms/ports/fo2rpu/"
diff -rq "$NEW/mods" "$CARD/Roms/ports/fo2rpu/mods" && echo same
```

Saves work with both versions. To undo it, do the same with `NEW=backup/fo2rpu`.

## Change something

`./prepare` puts the engine with all changes in `engine/`, and starts it over each time. `./build` runs it, so build your own edits with `SOURCE`:

```sh
./prepare
git -C engine add -A                        # so the next diff has only your edits
# edit files in engine/src
SOURCE=engine ./build                       # only compiles what changed
git -C engine add -N --ignore-removal .     # so it has new and deleted files too
git -C engine diff --binary > my-change.patch
```

To put it back later: `./prepare`, then `git -C engine apply ../my-change.patch`.

Only the fixes that aren't about the Flip:

```sh
./prepare fixes
SOURCE=engine OUT=out-fixes ./build
```

One change on the player's own copy of the engine, at the commit in `upstream.env`:

```sh
git -C path/to/fallout2-ce apply "$PWD/fixes/NAME.patch"
```

`fixes/series` lists the fixes. `after=` there names one that has to go on first. Patches in `flip/patches` are one for each file, need all the fixes, and mostly need each other and `flip/files`, so take single features from them by hand.

## When something fails

- **`Docker isn't running`:** ask the player to start it. On Linux, their user may need access to it.
- **`exec format error` while building:** a PC without [QEMU for Docker](https://docs.docker.com/build/building/multi-platform/#qemu).
- **`./prepare` can't download:** check the network, and run it again.
- **A compiler error or a killed compiler:** give Docker at least 4 GB of memory, and run `./build` again. It goes on where it stopped.
- **`./package` stops:** its message says what's missing or wrong. It cleans up after itself, so fix that and run it again. If the game's folder is there already, look for saves in it before you move it away.
- **The game doesn't start, or goes back to the menu:** read `log.txt` in the game's folder on the card. `Missing:` names a file that didn't get there. Compare the card with `card/` as in step 4.
- **Anything else:** show the player the exact message. Don't work around it by changing the card or the game files.
