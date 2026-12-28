#!/usr/bin/env python3
"""Download the free games of Keen Worlds and put them into a play folder.

    python3 kwtools/kw_fetch_games.py PLAY_FOLDER [--keen5-exe FILE] [--cache FOLDER]

PLAY_FOLDER is the folder with the program (src/Makefile's BINDIR, or an
unpacked release). Keen Worlds' own files from data/ are added if they are
missing. Existing files are never overwritten, so it can run again any time.

Fetched: Keen 1 and Keen 4 (shareware), Keen Dreams 1.13 (shareware), Keen
Dreams Gold and the fan games. Each archive has a fixed checksum; one that
differs is not used. Nothing that is downloaded is run.

Not fetched, because they are sold: Keen 2, 3, 5 and 6. Copy your own files:
    Keen 5, 6   GAMEMAPS, EGAGRAPH and AUDIO (.CK5, .CK6)  to PLAY_FOLDER
    Keen 2, 3   KEEN2.EXE and *.CK2, KEEN3.EXE and *.CK3   to arcade/keen2, keen3

Five games are prepared with your own Keen 5 v1.4 program, which is only read:
Canmore's Redemption, Send in the Clorts, Suburb Shenanigans, The Alphamatic
and Marooned on Mars - Galaxy. Name it with --keen5-exe, or have KEEN5.EXE or
KEEN5E.EXE in PLAY_FOLDER. Two epilogues of Canmore's Redemption are in RAR
archives and need the program 7z (package 7zip or p7zip-full).

A release brings this along in its folder get-games, for Windows with Python
and 7z: start it there with GetGames.cmd or get-games.sh.
"""
import argparse
import concurrent.futures
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

REPO = Path(__file__).resolve().parent.parent
TOOLS = REPO / 'kwtools'
KEEN4 = REPO / 'data' / 'keen4'
WIKI = 'https://files.shikadi.net/keenwiki/'
ARCHIVE = 'https://archive.org/download/'
DRIVE = 'https://drive.usercontent.google.com/download?export=download&confirm=t&id='

# name: (what it is, address, SHA-256). The versions matter: Keen Worlds' own
# files in data/mods are written for exactly these.
ARCHIVES = {
    'keen1': ('Keen 1 shareware v1.31', ARCHIVE + 'commander_keen_volume_one_131/keen.zip',
              '62d58adf9a3076e95a80e291845d3ad4a64a650b72d3f8fa3db3f46d39549989'),
    'keen4': ('Keen 4 shareware v1.4', 'https://davidgow.net/keen/4keen14.zip',
              'f92e2d02d3779a2e717a50287ef3ed116c22fdf7bcc12ccf676a412e97195cfe'),
    'dreams': ('Keen Dreams shareware v1.13', ARCHIVE + 'CommanderKeenKeenDreams/'
               'CommanderKeenInKeenDreamsV1.13Egasw1992softdiskPublishingaction.ZIP',
               'cb040e4466950964ac2d494d5e5e551b6aa7b1d5381d49c41b0e95b130130c69'),
    'gold': ('Keen Dreams Gold Edition', 'https://www.dropbox.com/scl/fi/9w5jqcilcxozsk4eackkq/KDGOLD.ZIP'
             '?rlkey=2fjkqeoovi52fp8blxsj5bwye&dl=1',
             '349d430301a975905ca3ec4af9bd35a38ec5c0fc7b0c0581bc1a6edcfdf2399e'),
    'kit': ('Keen 7, Keen 5.5 and Keen Asylum (Omnispeak modding kit)',
            'https://github.com/sulix/omnispeak/releases/download/1.2preview/omnispeak-modding-preview.zip',
            'bd12edbab14bbd5ed30f046e6f9e46a5c7b073d4bc6587ea680e6d1a50a16252'),
    'keen8': ('Keen 8, Dead in the Desert v2.1', WIKI + 'mods/Keen6/m.ceilick.dead_in_the_desert_v2.1.k6.2009-09-14.zip',
              '6777dee328cc80d8551724e9471a0d214bc2e8eb7fa2dbe2f59c437106813ec4'),
    'keen9': ('Keen 9, Battle of the Brains v1.0',
              WIKI + 'mods/Keen5/m.ceilick_mink_tulip.battle_of_the_brains_v.1.0.k5.2011-02-02.zip',
              '844db40825a61bf8607bfa0d1e36fe8661aee3e31e00c50cb26e9abc773e852b'),
    'keen95': ('The Eight Accumulators', WIKI + 'mods/Keen4/m.bubbatom.the_eight_accumulators.k4.2011-12-13.zip',
               'fac1b79e84578cf4e193944976547f5057c5eea05bff5b5155d5a86642efb0e0'),
    'bounty': ('Bounty Hunting Brouhaha v1.0',
               WIKI + 'mods/Keen4/m.kohntarkosz_.bounty_hunting_brouhaha_v1.0.k4.2019-11-26.zip',
               'd72222112634e7f7b690b080d02f2eb55c015f38a80a39f0040a7e8cf5a4c117'),
    'osi': ('Operation Station Infiltration v1.4',
            WIKI + 'Packs/SourceCode/l.ceilick.operation_station_infiltration_v1.4.sc.2022-03-15.zip',
            '0a9ea1216d956a5d9c547fd06a4f7632837378a113eee66b50d8a2d09e6620d4'),
    'fitf': ('Foray in the Forest v2.0', WIKI + 'mods/SourceCode/m.nisaba_k1n9_duk3.foray_in_the_forest_v2.0.sc.2025-03-14.zip',
             '8b494d04881768e984eace5439a65d945eb0dc7bb2428b01442622ca8092a27d'),
    'arealm': ('Atroxian Realm v1.5', DRIVE + '1_dDAGq21xn1XNZSsLpcmOk-pov3sse-j',
               '4690c4b9590e17e293a0171ed9de69a2800ca324354007a2e5f60b8da1e9e1d1'),
    'alphamatic': ('The Alphamatic v3.0', DRIVE + '1hmrXUWiKoTCHR_7WMVIannmN-73QsYE2',
                   '4d978f8282145989059925f66c071be3db4cff2a868a8a16f4a7fa1baac4da87'),
    'rtts': ('Return to the Shadowlands v1.8',
             WIKI + 'Packs/SourceCode/l.ceilick.return_to_the_shadowlands_v1.8.sc.2022-12-21.zip',
             'b09318ee02e4a3200005a6f67ad95f3f8fd498e681aaf7ea5bff3829b0d9bb8b'),
    'suburb': ('Suburb Shenanigans v1.2', WIKI + 'mods/Keen5/m.bubbatom.suburb_shenanigans_v1.2_unofficial.k5.2020-11-25.zip',
               '9b6a8553d8ecfc3752044af5a82e06bc36a7da5ddf2fb7b608cfa84f6b8451ee'),
    'aurora': ('Aurora Bliss v1.2', WIKI + 'mods/Keen4/m.dave216.aurora_bliss_v.1.2.k4.2023-08-23.zip',
               '0140e4531f2f9953ad7deac3e2dee24eb3d67b270781a753c3ab753a4d02b271'),
    'ocflore': ('Operation Ocflore v1.3', WIKI + 'mods/Keen4/m.bubbatom.operation_ocflore_v1.3.k4.2020-02-18.zip',
                'ae5d7d2c3823524dd2777c3866d6e50581fe95caa8bf93b169ed21c0f8cbcced'),
    'canmore': ("Canmore's Redemption v1.0.2", WIKI + 'mods/Keen5/m.dave216.canmores_redemption_v.1.0.2.k5.2023-07-30.zip',
                'f94593557fffd1828681fdac5b65bd51522d48e2f5ce18067d70d58682dca6e3'),
    'revival': ('Revival of Bliss v1.1', WIKI + 'mods/Keen4/m.dave216.revival_of_bliss_v.1.1.k4.2024-06-08.zip',
                '374bbf6f22c5c1443b9f628d552555d0988a291ba52738e32a3485d1bd709c8c'),
    'clorts': ('Send in the Clorts (beta)', WIKI + 'mods/Keen5/m.kohntarkosz_.send_in_the_clorts_beta.k5.2021-07-16.zip',
               'd3c7d69eab386e21e21580d1fd6b51071cba50639427700a6afc01de6f14b21e'),
    'tfos': ('The Terror from Outer Space v1.0',
             WIKI + 'mods/Keen4/m.dr_colossus.the_terror_from_outer_space_v1.0.k4.2013-09-29.zip',
             '5744316fcbf803a110f033a54f11d135280f81c921ab7427d2ce59fbfd507b86'),
    'mars': ('Marooned on Mars - Galaxy (K1n9_Duk3)', 'http://k1n9duk3.shikadi.net/files/mods/marooned_on_mars_galaxy.zip',
             '7d697096a8112f4edd38242d50bf0170ad11001bbe267babe839081bcb352e9f'),
}

# Files of the archives that the game has no use for: DOS programs and patches,
# and other people's settings and high scores
SKIPPED_NAMES = {'ck4load.bin', 'ck5load.bin', 'ck6load.bin', 'desktop.ini', 'abiathar.pat', 'omnispk.cfg',
                 'config.ck4', 'config.ck5', 'config.ck6', 'config.ckd'}
SKIPPED_TYPES = {'.bat', '.com', '.pif', '.log', '.exe', '.chm'}


class Problem(Exception):
    pass


def checksum(path):
    with open(path, 'rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest() if hasattr(hashlib, 'file_digest') \
            else hashlib.sha256(f.read()).hexdigest()


def download(name, cache):
    title, address, wanted = ARCHIVES[name]
    path = cache / (name + '.zip')
    if path.exists() and checksum(path) == wanted:
        return path, 0
    part = cache / (name + '.part')
    request = urllib.request.Request(address, headers={'User-Agent': 'Mozilla/5.0 (kw_fetch_games)'})
    try:
        with urllib.request.urlopen(request, timeout=60) as source, open(part, 'wb') as target:
            shutil.copyfileobj(source, target, 1 << 18)
        if checksum(part) != wanted:
            raise Problem('what the server sent is not the expected version')
        os.replace(part, path)
    except OSError as e:
        raise Problem(e) from None
    finally:
        part.unlink(missing_ok=True)
    return path, path.stat().st_size


def add_files(source, target, pick=None):
    """Copy the files directly in source; names already there in any case stay as they are."""
    target.mkdir(parents=True, exist_ok=True)
    present = {p.name.lower() for p in target.iterdir()}
    added = 0
    for f in sorted(source.iterdir()):
        name = f.name.lower()
        if not f.is_file() or name in present or f.name == '.keep' or (pick and not pick(name)):
            continue
        # Never half a file, even if this is stopped in between
        part = target / (f.name + '.part')
        shutil.copyfile(f, part)
        os.replace(part, target / f.name)
        present.add(name)
        added += 1
    return added


def game_file(name, programs=()):
    suffix = os.path.splitext(name)[1]
    return name in programs or (name not in SKIPPED_NAMES and suffix not in SKIPPED_TYPES
                                and not name.startswith(('osi_linux', 'osi_win')))


def find_file(folder, *names):
    names = [n.lower() for n in names]
    return next((p for p in sorted(folder.iterdir()) if p.name.lower() in names), None) if folder.is_dir() else None


def find_7z():
    """The folder of 7z: a release for Windows has it, others use the installed one."""
    installed = shutil.which('7z')
    places = [REPO / '7zip', Path(installed).parent if installed else None]
    places += [Path(os.environ[v]) / '7-Zip' for v in ('ProgramFiles', 'ProgramW6432') if v in os.environ]
    return next((p for p in places if p and find_file(p, '7z', '7z.exe')), None)


def add_own_files(play):
    data = REPO / 'data'
    if not (data / 'mods').is_dir():
        return  # in a release they are already in place
    for folder, target in (('keen4', ''), ('keen5', ''), ('keen6e14', ''), ('keen6e15', 'keen6-v1.5'),
                           ('megarocket', 'megarocket'), ('voice', 'voice')):
        add_files(data / folder, play / target)
    for group in ('mods', 'arcade'):
        for folder in (data / group).iterdir():
            if folder.is_dir():
                add_files(folder, play / group / folder.name)
    for name, target in (('MODS.txt', 'mods/README.txt'), ('ARCADE.txt', 'arcade/README.txt'),
                         ('KeenWorlds.cmd', 'KeenWorlds.cmd') if os.name == 'nt' else ('keenworlds.sh', 'keenworlds.sh')):
        if not (play / target).exists():
            shutil.copy(TOOLS / 'package' / name, play / target)


class Installer:
    def __init__(self, play, work, archives, keen5_exe):
        self.play, self.work, self.keen5_exe = play, work, keen5_exe
        self.built = work / 'built'
        self.built.mkdir()
        self.unpacked = {}
        for name, path in archives.items():
            folder = work / 'unpacked' / name
            with zipfile.ZipFile(path) as z:
                z.extractall(folder)
            # Some archives hold everything in one folder of their own.
            inside = list(folder.iterdir())
            while len(inside) == 1 and inside[0].is_dir():
                folder = inside[0]
                inside = list(folder.iterdir())
            self.unpacked[name] = folder

    def source(self, name):
        if name not in self.unpacked:
            raise Problem('its archive could not be fetched, see above')
        return self.unpacked[name]

    def convert(self, tool, *arguments):
        environment = dict(os.environ, PYTHONUTF8='1')
        if find_7z():
            environment['PATH'] = str(find_7z()) + os.pathsep + environment.get('PATH', '')
        done = subprocess.run([sys.executable, '-B', str(TOOLS / tool), *map(str, arguments)], env=environment,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=self.work)
        if done.returncode:
            lines = done.stdout.decode(errors='replace').strip().splitlines() or ['no message']
            raise Problem('%s: %s' % (tool, lines[-1]))

    def keen5(self):
        if not self.keen5_exe:
            raise Problem(f'needs your own Keen 5 program: copy KEEN5E.EXE (v1.4) to {self.play}')
        return self.keen5_exe

    def install(self, folder, source, programs=(), pick=None):
        return add_files(source, self.play / folder, pick or (lambda name: game_file(name, programs)))

    def plain(self, name, folder=None, programs=()):
        return self.install(folder or 'mods/' + name, self.source(name), programs)

    def made(self, *names, to=None):
        return sum(self.install(to or 'mods/' + n, self.built / n) for n in names)

    # One method for each entry of GAMES; each returns how many files it added.

    def keen1(self):
        return self.install('arcade/keen1', self.source('keen1'), pick=lambda n: n == 'keen1.exe' or (
            n.endswith('.ck1') and n not in ('ctlpanel.ck1', 'scores.ck1')))

    def keen4(self):
        return self.install('', self.source('keen4'), pick=lambda n: n in ('gamemaps.ck4', 'egagraph.ck4', 'audio.ck4'))

    def dreams(self):
        return self.install('mods/dreams', self.source('dreams'),
                            pick=lambda n: n in ('kdreams.exe', 'kdreams.map', 'kdreams.ega', 'kdreams.aud'))

    def gold(self):
        source = self.source('gold')
        return self.plain('gold', 'mods/dreams-gold', ('kdgold.exe',)) \
            + self.install('mods/dreams-gold/KDGSRC', source / 'KDGSRC') \
            + self.install('mods/dreams-gold/KDGSRC/static', source / 'KDGSRC' / 'static')  # its tables

    def kit(self):
        mods = self.source('kit') / 'data' / 'mod'
        return sum(self.install('mods/' + n, mods / n) for n in ('keen7', 'ck55', 'asylum'))

    def simple_keen4(self, name, tool, *more):
        self.convert(tool, self.source(name), *more, KEEN4, self.built / name)
        return self.made(name)

    def keen95(self):
        return self.simple_keen4('keen95', 'kw_accumulators.py')

    def bounty(self):
        return self.simple_keen4('bounty', 'kw_bounty.py')

    def ocflore(self):
        return self.simple_keen4('ocflore', 'kw_ocflore.py')

    def tfos(self):
        return self.simple_keen4('tfos', 'kw_tfos.py', find_file(self.source('tfos'), 'KEEN4E.EXE'))

    def bliss(self):  # in this order: Aurora Bliss takes Craig from Revival of Bliss
        aurora, revival = self.source('aurora'), self.source('revival')
        self.convert('kw_revival.py', revival, KEEN4, self.built)
        self.convert('kw_aurora.py', aurora, KEEN4, self.built / 'aurora', self.built / 'revivalc')
        self.convert('kw_future.py', revival, aurora, KEEN4, self.built)
        return self.made('aurora', 'revival', 'revivalc', 'future')

    def canmore(self):
        self.convert('kw_canmore.py', self.source('canmore'), self.keen5(), REPO / 'data' / 'keen5', self.built / 'canmore')
        return self.made('canmore')

    def epilogues(self):
        if not find_7z():
            raise Problem('needs the program 7z (package 7zip or p7zip-full)')
        self.convert('kw_canmore_epilogues.py', self.source('canmore'), self.source('aurora'), KEEN4, self.built)
        return self.made('saint', 'party')

    def clorts(self):
        self.convert('kw_clorts.py', self.source('clorts'), self.keen5(), REPO / 'data' / 'keen5', self.built / 'clorts')
        return self.made('clorts')

    def with_keen5(self, name, tool, to=None):
        self.convert(tool, self.source(name), self.keen5(), self.built / name)
        return self.made(name, to=to)

    def suburb(self):
        return self.with_keen5('suburb', 'kw_suburb.py')

    def alphamatic(self):
        return self.with_keen5('alphamatic', 'kw_alphamatic.py')

    def mars(self):
        return self.with_keen5('mars', 'kw_mars.py', 'arcade/mars')

    def keen8(self):
        return self.plain('keen8')

    def keen9(self):
        return self.plain('keen9')

    def osi(self):
        return self.plain('osi')

    def fitf(self):
        return self.plain('fitf')

    def arealm(self):
        return self.plain('arealm')

    def rtts(self):
        return self.plain('rtts')


TITLES = {name: ARCHIVES[name][0] for name in ARCHIVES if name not in ('aurora', 'revival')}
TITLES['bliss'] = 'Aurora Bliss v1.2 and Revival of Bliss v1.1'
TITLES['epilogues'] = "Canmore's Redemption: its two epilogues"
FOLDERS = {'keen1': ['arcade/keen1'], 'keen4': [''], 'gold': ['mods/dreams-gold'], 'mars': ['arcade/mars'],
           'kit': ['mods/keen7', 'mods/ck55', 'mods/asylum'], 'epilogues': ['mods/saint', 'mods/party'],
           'bliss': ['mods/aurora', 'mods/revival', 'mods/revivalc', 'mods/future']}


def is_installed(play, name):
    pictures = ('EGALATCH.CK1', 'EGAGRAPH.CK4', 'EGAGRAPH.CK5', 'EGAGRAPH.CK6', 'EGAGRAPH.CKD', 'EGAGRAPH.CKS',
                'KDREAMS.EGA', 'KDGOLD.EGA')
    return all(find_file(play / folder, *pictures) for folder in FOLDERS.get(name, ['mods/' + name]))


def report_missing(play):
    missing = [f'Keen {n}: ' + ', '.join(names) for n, names in (
        (n, [f'{f}.CK{n}' for f in ('GAMEMAPS', 'EGAGRAPH', 'AUDIO') if not find_file(play, f'{f}.CK{n}')])
        for n in (5, 6)) if names]
    missing += [f'Keen {n}: KEEN{n}.EXE and *.CK{n} in arcade/keen{n}' for n in (2, 3)
                if not find_file(play / 'arcade' / f'keen{n}', f'KEEN{n}.EXE')]
    if missing:
        print('\nStill to be copied from your own games:')
        for line in missing:
            print('  ' + line)
    if not find_file(play, 'omnispeak', 'omnispeak.exe'):
        print(f'\nThe program itself is not in {play} yet. Build it with\n  make -C src BINDIR={play}')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('play', metavar='PLAY_FOLDER', type=Path)
    parser.add_argument('--keen5-exe', metavar='FILE', type=Path, help='your own KEEN5.EXE or KEEN5E.EXE (v1.4)')
    parser.add_argument('--cache', metavar='FOLDER', type=Path, help='where the downloads are kept (~/.cache/keen-worlds)',
                        default=Path(os.environ.get('XDG_CACHE_HOME') or Path.home() / '.cache') / 'keen-worlds')
    options = parser.parse_args()
    play, cache = options.play.expanduser().resolve(), options.cache.expanduser().resolve()
    if options.keen5_exe and not options.keen5_exe.is_file():
        parser.error(f'{options.keen5_exe} is not a file')
    cache.mkdir(parents=True, exist_ok=True)
    play.mkdir(parents=True, exist_ok=True)
    add_own_files(play)
    keen5_exe = options.keen5_exe or find_file(play, 'KEEN5E.EXE', 'KEEN5.EXE')

    print(f'Fetching {len(ARCHIVES)} archives...', flush=True)
    archives, failed = {}, 0
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        jobs = {pool.submit(download, name, cache): name for name in ARCHIVES}
        for job in concurrent.futures.as_completed(jobs):
            name = jobs[job]
            try:
                archives[name], size = job.result()
                if size:
                    print(f'  {size / 1e6:5.1f} MB  {ARCHIVES[name][0]}', flush=True)
            except Problem as e:
                print(f'  FAILED    {ARCHIVES[name][0]}: {e}\n            {ARCHIVES[name][1]}', flush=True)

    print('Installing...', flush=True)
    with tempfile.TemporaryDirectory(prefix='keen-worlds-') as work, \
            concurrent.futures.ThreadPoolExecutor(min(4, os.cpu_count() or 1)) as pool:
        installer = Installer(play, Path(work), archives, keen5_exe and keen5_exe.resolve())
        for name, job in [(n, pool.submit(getattr(installer, n))) for n in TITLES]:
            try:
                added = job.result()
                print(f'  {"%d new" % added if added else "complete":>9}  {TITLES[name]}', flush=True)
            except Problem as e:
                if is_installed(play, name):
                    print(f'  {"installed":>9}  {TITLES[name]}', flush=True)
                    continue
                failed += 1
                print(f'  {"MISSING":>9}  {TITLES[name]}: {e}', flush=True)
    report_missing(play)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
