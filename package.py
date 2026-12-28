"""The part of ./package that runs inside Docker, where every computer has the same tools."""
import configparser
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

REPO = Path('/repo')
ENGINE = REPO / 'out'
PORTS = Path('/ports')

# The releases this was tried with. Others may work too.
TRIED_RPU = 'rpu_v2.4.35.zip'
TRIED_ETTU = 'v2.0.3911'


def fail(message):
    sys.exit(f'\n{message}')


def find(folder, name):
    """A file or folder by name, in capitals or not. Installers differ in that."""
    for path in folder.iterdir():
        if path.name.lower() == name:
            return path
    return None


def copy(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)


def copy_lowercase(source, target):
    """Copy a folder with all names in lower case, as the engine looks for them on Linux."""
    for path in sorted(source.rglob('*')):
        name = path.relative_to(source).as_posix().lower()
        if path.is_file() and not name.startswith('savegame/'):
            copy(path, target / name)


def edit(path, old, new):
    text = path.read_text(encoding='cp1252')
    if old in text:
        path.write_text(text.replace(old, new), encoding='cp1252')


# --- What the player has ---

def fallout2_archives():
    print('Checking Fallout 2')
    archives = []
    for name in ('master.dat', 'critter.dat'):
        path = find(Path('/fallout2'), name)
        if not path:
            fail(f"There's no {name} in the Fallout 2 folder. Give the folder where the game is installed.")

        # Fallout 2's archives end with their own size. Fallout 1's don't.
        size = path.stat().st_size
        with path.open('rb') as file:
            file.seek(-4, 2)
            if struct.unpack('<I', file.read(4))[0] != size:
                fail(f"{name} isn't from Fallout 2, or it's damaged. Is this the folder of Fallout 1?")
        archives.append(path)
    return archives


def open_mod(needed, advice):
    print('Checking the mod')
    if not zipfile.is_zipfile('/mod.zip'):
        fail(f"The mod isn't a zip file. {advice}")

    mod = zipfile.ZipFile('/mod.zip')
    if needed not in mod.namelist():
        fail(f"There's no {needed} in the mod. {advice}")
    if mod.testzip():
        fail('The mod is damaged. Download it again.')
    return mod


def unpack(mod, name, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(mod.read(name))


# --- What every game gets ---

def add_engine(folder):
    for name in ('fallout2-ce', 'ce.dat', 'MODIFIED.txt', 'THIRD-PARTY.md'):
        copy(ENGINE / name, folder / name)
    (folder / 'fallout2-ce').chmod(0o755)
    shutil.copytree(ENGINE / 'licenses', folder / 'licenses')


def highlight_containers(folder):
    """Show containers and bodies too, not only items on the ground."""
    settings = folder / 'mods/sfall-mods.ini'
    edit(settings, 'Containers=0', 'Containers=1')
    edit(settings, 'Corpses=0', 'Corpses=1')


# --- The games ---

def make_fallout2(folder):
    for archive in fallout2_archives():
        copy(archive, folder / archive.name.lower())

    # The official patch, where the edition has it as a file.
    patch = find(Path('/fallout2'), 'patch000.dat')
    if patch:
        copy(patch, folder / 'patch000.dat')

    # Music is in one of these, depending on the edition.
    for name in ('data', 'sound'):
        loose = find(Path('/fallout2'), name)
        if loose:
            copy_lowercase(loose, folder / name)
    if not any(folder.rglob('sound/music/*.acm')):
        print('There was no music in the Fallout 2 folder, so the game will play without it.')

    copy(REPO / 'settings/fallout2.cfg', folder / 'fallout2.cfg')
    copy(REPO / 'settings/highlighting.ini', folder / 'mods/sfall-mods.ini')


def make_fallout2_rpu(folder):
    archives = fallout2_archives()
    mod = open_mod('mods/rpu.dat', f'Get {TRIED_RPU} from the Restoration Project, not the .exe or the source code.')

    # RPU has the official patch and the music in it, so nothing else of the game is needed.
    for archive in archives:
        copy(archive, folder / archive.name.lower())

    print('Unpacking the Restoration Project')
    for name in mod.namelist():
        # Its installer offers these explosions as an extra, and they're off unless picked.
        if name.endswith('/') or name == 'mods/rpu_alternative_explosions.dat':
            continue
        if name.startswith(('appearance/', 'data/', 'mods/')) or name in ('ddraw.ini', 'sfall-readme.txt'):
            unpack(mod, name, folder / name)
    unpack(mod, 'gl_ammomod.int', folder / 'data/scripts/gl_ammomod.int')

    # The list also names translations and other mods that this zip doesn't have.
    order = mod.read('mods_order.txt').decode().split()
    order = [name for name in order if (folder / 'mods' / name).is_file()]
    (folder / 'mods/mods_order.txt').write_text('\n'.join(order) + '\n')

    # These two change animation files while the game runs, which the engine can't do yet.
    settings = folder / 'mods/upu.ini'
    edit(settings, 'goris_derobing_speed=50', 'goris_derobing_speed=0')
    edit(settings, 'critters_walk_faster=1', 'critters_walk_faster=0')

    copy(REPO / 'settings/fallout2.cfg', folder / 'fallout2.cfg')
    highlight_containers(folder)


def make_fallout1(folder):
    archives = fallout2_archives()
    mod = open_mod('Fallout1in2/undat_files.txt', f'Get Fallout1in2.zip {TRIED_ETTU} from Fallout et tu.')
    master = find(Path('/fallout1'), 'master.dat')
    if not master:
        fail("There's no master.dat in the Fallout 1 folder. Give the folder where the game is installed.")

    game = folder / 'Fallout1in2'
    for archive in archives:
        copy(archive, folder / archive.name.lower())

    print('Unpacking Fallout et tu')
    order = mod.read('Fallout1in2/mods/mods_order.txt').decode().split()
    order = [name for name in order if not name.startswith(';')]
    for name in mod.namelist():
        parts = Path(name).parts[1:]
        if name.endswith('/') or not wanted_from_ettu(parts, order):
            continue
        # Folders of mods keep their names, as the list has them.
        unpack(mod, name, game.joinpath(*[part if part in order else part.lower() for part in parts]))
    (game / 'mods/mods_order.txt').write_text('\n'.join(order) + '\n')

    print("Unpacking Fallout 1's own files. This takes a minute.")
    with tempfile.TemporaryDirectory() as scratch:
        wanted = Path(scratch) / 'wanted.txt'
        wanted.write_bytes(mod.read('Fallout1in2/undat_files.txt'))
        unpacking = subprocess.run(
            [ENGINE / 'ce-dat-tool', master, 'extract', '--lower', '--file-list', wanted, game / 'data'],
            capture_output=True, text=True)
        names = [line.strip().lower().replace('\\', '/') for line in wanted.read_text().splitlines() if line.strip()]
    missing = [name for name in names if not (game / 'data' / name).is_file()]
    if unpacking.returncode or missing:
        fail(f"Fallout 1's master.dat lacks {len(missing)} of the {len(names)} files that Fallout et tu needs. "
             f"It has to be the English edition of Fallout 1.\n{unpacking.stderr[-500:]}")

    merge_settings(mod.read('Fallout1in2/Fallout2.cfg').decode(), game / 'fallout2.cfg')
    highlight_containers(game)


def wanted_from_ettu(parts, order):
    if len(parts) == 1:
        return parts[0].lower() in ('ddraw.ini', 'f2_res.dat', 'f2_res_readme.rtf', 'readme.txt')
    if 'text' in parts and 'english' not in parts:
        return False
    if parts[0] == 'mods':
        return parts[1] == 'sfall-mods.ini' or parts[1] in order
    return parts[0] in ('config', 'data')


def merge_settings(theirs, target):
    """Put our settings over the mod's own, without what only Windows needs."""
    settings = configparser.ConfigParser(interpolation=None)
    settings.read_string(theirs)
    for section, names in {
        'debug': ['output_map_data_info', 'show_load_info', 'show_script_messages', 'show_tile_num'],
        'sound': ['device', 'dma', 'irq', 'port'],
        'system': ['cdlock', 'times_run'],
    }.items():
        for name in names:
            settings.remove_option(section, name)

    settings.read(REPO / 'settings/fallout1.cfg')
    with target.open('w') as file:
        settings.write(file, space_around_delimiters=False)


GAMES = {
    'fallout2': (make_fallout2, 'fo2', 'Fallout 2.sh', ''),
    'fallout2-rpu': (make_fallout2_rpu, 'fo2rpu', 'Fallout 2 - RPU.sh', ''),
    'fallout1': (make_fallout1, 'fo1ettu', 'Fallout - Et Tu.sh', 'Fallout1in2'),
}

make, name, launcher, engine_folder = GAMES[sys.argv[1]]

# Under another name until it's complete, so a failed run can't pass for a good one.
unfinished = PORTS / f'{name}.unfinished'
shutil.rmtree(unfinished, ignore_errors=True)
unfinished.mkdir()
try:
    make(unfinished)
    add_engine(unfinished / engine_folder)
    copy(REPO / 'launchers' / launcher, PORTS / launcher)
    (PORTS / launcher).chmod(0o755)
    unfinished.rename(PORTS / name)
except BaseException:
    shutil.rmtree(unfinished, ignore_errors=True)
    raise

files = [path for path in (PORTS / name).rglob('*') if path.is_file()]
print(f'{len(files)} files, {sum(path.stat().st_size for path in files) / 1e9:.1f} GB in card/Roms/ports/{name}')
