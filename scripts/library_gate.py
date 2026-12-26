# SPDX-License-Identifier: GPL-3.0-or-later
"""Release gate for the libraries (docs/testing.md).

Builds the project with its Clang presets (CMakePresets.json): clang-cl on
Windows (LLVM from LLVM_ROOT, or else the newest of C:\\tools\\LLVM and
C:\\Program Files\\LLVM), Clang and libc++ on Linux (LLVM from LLVM_ROOT, or
else the newest /usr/lib/llvm-N), and checks every library under code/engine/
(a directory with src/ or, while header-only, include/; a folder without
either groups libraries, as code/engine/renderer does):
  format     every C++ file matches .clang-format, and every target under
             code/ lists each of its sources and links each library whose
             header it includes, PUBLIC where its public headers include it
             (the tests and fuzz targets are not checked)
  tidy       clang-tidy finds nothing in any library's sources, tests, tools
             or fuzz targets (.clang-tidy, relaxed in tests/, tools/ and
             fuzz/), over the coverage and fuzz builds' compile databases
  coverage   the library's Catch2 tests under -fprofile-instr-generate; llvm-cov
             over its src/ and include/ must show every line, function and
             branch covered, and every src/ .cc must be in the tests (a
             header-only library of declarations has nothing to measure).
             A case that skips (its dataset or the installed game is not
             here) does not excuse a gap: the tests that need neither must
             cover the library on their own, as on CI.
             With --with-app each app library under code/app/ whose tests
             are built here is measured too, by its lines alone, and must
             have 80% of them covered; a source its tests don't link counts
             with none covered. --summary writes each library's and
             each area's lines and covered lines as JSON
  sanitize   the same tests under AddressSanitizer and UndefinedBehaviorSanitizer
  fuzz       every libFuzzer target runs for --fuzz-seconds from its tracked
             seed dataset (fuzz/<library>/dataset/<target>) without a crash
             or sanitizer report. The inputs it finds go in a dataset of its
             own, new each run, or kept and grown in --fuzz-dataset's folder
             from one run to the next, as on CI, merged down after each run
Warnings are errors in every build. Exit status 0 only when every part passes.

    python scripts/library_gate.py [--fuzz-seconds 60] [--fuzz-dataset folder] [--report html-dir]
                                   [--with-app] [--summary file.json]
                                   [--only format,tidy,coverage,sanitize,fuzz]
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

CODE = Path(__file__).resolve().parents[1]
WINDOWS = os.name == 'nt'
EXE = '.exe' if WINDOWS else ''
# Where LLVM is installed when LLVM_ROOT does not say.
LLVM_PLACES = ((Path(r'C:\tools\LLVM'), Path(r'C:\Program Files\LLVM')) if WINDOWS else
               tuple(sorted(Path('/usr/lib').glob('llvm-*'))))


def llvm_major(root):
    """The major version of the LLVM installed at root, 0 when there is none."""
    if not (root / 'bin' / f'clang{EXE}').is_file():
        return 0
    return max((int(path.name) for path in (root / 'lib' / 'clang').glob('*') if path.name.isdigit()), default=0)


def find_llvm():
    if 'LLVM_ROOT' in os.environ:
        return Path(os.environ['LLVM_ROOT'])
    return max(LLVM_PLACES, key=llvm_major, default=Path('/usr'))


LLVM = find_llvm()
BIN = LLVM / 'bin'


def preset_name(part):
    """The configure, build and test preset of a gate part on this system."""
    return part if WINDOWS else f'linux-{part}'


def tool(name):
    return str(BIN / f'{name}{EXE}')
PARTS = ('format', 'tidy', 'coverage', 'sanitize', 'fuzz')


class Library:
    """A library: its folder (code/<area>/<path>), its path under
    code/<area>, the folder of its tests (tests/<path> for the engine,
    tests/app/<path> for the app; its fuzz targets are in fuzz/<tests>
    likewise) and its target's name without the wh- prefix, as its tests'
    executable (wh-<name>-tests) names it."""

    def __init__(self, folder, area='engine'):
        self.folder = folder
        self.area = area
        self.path = folder.relative_to(CODE / 'code' / area).as_posix()
        self.tests = self.path if area == 'engine' else f'{area}/{self.path}'
        tests = CODE / 'tests' / self.tests / 'CMakeLists.txt'
        text = tests.read_text(encoding='utf-8') if tests.is_file() else ''
        declared = re.search(r'add_executable\(wh-([\w-]+)-tests\b', text)
        if declared is None:
            sys.exit(f'library gate: code/{area}/{self.path} has no tests: tests/{self.tests}/CMakeLists.txt '
                     'adds no wh-<name>-tests executable')
        self.name = declared.group(1)

    def glob(self, pattern):
        return self.folder.glob(pattern)


def is_library(folder):
    return (folder / 'src').is_dir() or (folder / 'include').is_dir()


def libraries():
    # A library has sources or, while it is header-only, public headers; a
    # folder with neither groups libraries (code/engine/<group>/<part>).
    found = []
    for folder in sorted(path for path in (CODE / 'code' / 'engine').iterdir() if path.is_dir()):
        parts = [folder] if is_library(folder) else sorted(path for path in folder.iterdir() if is_library(path))
        found.extend(Library(part) for part in parts)
    return found


def app_libraries():
    return [Library(folder, 'app') for folder in sorted((CODE / 'code' / 'app').iterdir()) if is_library(folder)]


def build_dir(part):
    return CODE / 'build' / preset_name(part)


def tool_env():
    """LLVM's tools first on PATH: clang-cl, lld-link and the sanitizer
    runtime DLLs on Windows; on Linux CC and CXX name its clang and clang++."""
    runtimes = [str(path) for path in (LLVM / 'lib' / 'clang').glob('*/lib/windows')] if WINDOWS else []
    env = dict(os.environ, PATH=os.pathsep.join([str(BIN)] + runtimes + [os.environ['PATH']]))
    if not WINDOWS:
        env['CC'] = tool('clang')  # zlib is C, built with the same flags
        env['CXX'] = tool('clang++')
    return env


def run(command, **kwargs):
    return subprocess.run(command, capture_output=True, text=True, stdin=subprocess.DEVNULL, env=tool_env(), **kwargs)


def configured_compiler(part):
    """The compiler CMake found when it first configured the part, if it did."""
    for recorded in (build_dir(part) / 'CMakeFiles').glob('*/CMakeCXXCompiler.cmake'):
        found = re.search(r'^set\(CMAKE_CXX_COMPILER "([^"]+)"\)', recorded.read_text(encoding='utf-8'), re.M)
        if found:
            return Path(found.group(1))
    return None


def configure_command(part):
    # A directory configured with another LLVM keeps using it; start it again.
    compiler = configured_compiler(part)
    fresh = ['--fresh'] if compiler and compiler.resolve().parent != BIN.resolve() else []
    return ['cmake', '--preset', preset_name(part), *fresh]


def configure(part):
    result = run(configure_command(part), cwd=CODE)
    if result.returncode != 0:
        print(result.stdout[-6000:] + result.stderr[-3000:])
        print(f'{preset_name(part)}: configure failed')
    return result.returncode == 0


def build(part):
    preset = preset_name(part)
    for command in (configure_command(part), ['cmake', '--build', '--preset', preset]):
        result = run(command, cwd=CODE)
        if result.returncode != 0:
            print(result.stdout[-6000:] + result.stderr[-3000:])
            print(f'{preset}: {" ".join(command)} failed')
            return False
    return True


# What library sources must not do (docs/style-guide.md): read a message's
# payload by a word's index instead of through its layout (decode<T>).
FORBIDDEN = (re.compile(r'\bword\((message|received)\b'), re.compile(r'\.payload\['), re.compile(r'\bpayload_of\('))


def rules_check():
    found = []
    for library in libraries():
        for path in sorted(library.glob('src/**/*')) + sorted(library.glob('include/**/*')):
            if path.suffix not in ('.cc', '.hh'):
                continue
            for number, line in enumerate(path.read_text(encoding='utf-8').splitlines(), 1):
                if any(pattern.search(line) for pattern in FORBIDDEN):
                    found.append(f'{path.relative_to(CODE)}:{number}: {line.strip()}')
    for line in found:
        print(f'rules: a payload word read by its index: {line}')
    return not found


def targets():
    """Every library and program under code/: its folder, the sources its
    add_library or add_executable and its target_sources calls list, the
    names its target_link_libraries calls give (all of them, and those
    PUBLIC or INTERFACE), and whether it is a library. The calls are read
    without regard to if(): a link in either branch of an if() counts, so a
    link made on one platform only passes the check on every platform."""
    found = {}
    for path in sorted((CODE / 'code').rglob('CMakeLists.txt')):
        text = re.sub(r'#[^\n]*', '', path.read_text(encoding='utf-8'))
        for match in re.finditer(r'add_(library|executable)\(\s*([\w-]+)([^)]*)\)', text):
            sources = [path.parent / word for word in match.group(3).split() if word.endswith(('.cc', '.hh'))]
            found[match.group(2)] = {'folder': path.parent, 'sources': sources, 'links': set(), 'public': set(),
                                     'library': match.group(1) == 'library'}
        for match in re.finditer(r'target_sources\(\s*([\w-]+)([^)]*)\)', text):
            if match.group(1) in found:
                found[match.group(1)]['sources'].extend(
                    path.parent / word for word in match.group(2).split() if word.endswith(('.cc', '.hh')))
        for match in re.finditer(r'target_link_libraries\(\s*([\w-]+)([^)]*)\)', text):
            if match.group(1) not in found:
                continue
            target = found[match.group(1)]
            visibility = 'PUBLIC'
            for word in match.group(2).split():
                if word in ('PUBLIC', 'PRIVATE', 'INTERFACE'):
                    visibility = word
                    continue
                target['links'].add(word)
                if visibility != 'PRIVATE':
                    target['public'].add(word)
    return found


def links_check():
    """Each target links every library whose public header it includes, not
    only through another library's links, and a library's own public
    headers include only libraries it links PUBLIC (docs/architecture.md).
    Every .cc and .hh under a target's folder is in one of its lists."""
    found = targets()
    owners = {}
    for name, target in found.items():
        include = target['folder'] / 'include'
        if target['library'] and include.is_dir():
            owners.update((header.relative_to(include).as_posix(), name) for header in include.rglob('*.hh'))
    problems = []
    listed = {source.resolve() for target in found.values() for source in target['sources']}
    for target in found.values():
        for pattern in ('*.cc', '*.hh'):
            problems.extend(f'{path.relative_to(CODE).as_posix()} is in no target\'s list'
                            for path in sorted(target['folder'].rglob(pattern)) if path.resolve() not in listed)
    for name, target in sorted(found.items()):
        needed = set()
        needed_public = set()
        for source in target['sources']:
            public = (target['folder'] / 'include') in source.parents
            for line in source.read_text(encoding='utf-8').splitlines():
                match = re.match(r'\s*#\s*include\s*<(wh/[^>]+)>', line)
                if match and owners.get(match.group(1), name) != name:
                    needed.add(owners[match.group(1)])
                    if public:
                        needed_public.add(owners[match.group(1)])
        problems.extend(f'{name} includes {library} without linking it' for library in sorted(needed - target['links']))
        problems.extend(f'{name}\'s public headers include {library}, which it links PRIVATE'
                        for library in sorted((needed_public & target['links']) - target['public']))
    for line in sorted(set(problems)):
        print(f'links: {line}')
    return not problems


def format_check():
    if not rules_check() or not links_check():
        return False
    # Not the presets' build folder, which holds the dependencies' sources.
    sources = sorted(path for pattern in ('*.cc', '*.hh') for path in CODE.rglob(pattern)
                     if path.relative_to(CODE).parts[0] != 'build')
    # In batches: Windows refuses a command line over 32,767 characters.
    failed = False
    for start in range(0, len(sources), 100):
        result = run([tool('clang-format'), f'--style=file:{CODE / ".clang-format"}', '--dry-run', '-Werror',
                      *map(str, sources[start:start + 100])])
        if result.returncode != 0:
            failed = True
            print(result.stderr[-6000:])
    print(f'format: {len(sources)} files' + (' (run clang-format -i on them)' if failed else ''))
    return not failed


def changed_files():
    """The files that differ from main: committed on this branch,
    staged, unstaged or untracked."""
    listed = set()
    for command in (['git', 'diff', '--name-only', '--relative', 'main', '--', '.'],
                    ['git', 'ls-files', '--others', '--exclude-standard', '--', '.']):
        result = subprocess.run(command, cwd=CODE, capture_output=True, text=True)
        listed.update(line.strip() for line in result.stdout.splitlines() if line.strip())
    return {(CODE / name).resolve() for name in listed}


def library_of(path):
    """The library `path` belongs to (code/engine/<path>), its tests
    (tests/<path>) and fuzz targets (fuzz/<path>) included; None for a file
    outside every library (tests/support, the tools, .clang-tidy)."""
    relative = path.relative_to(CODE.resolve())
    if relative.parts[:1] in (('tests',), ('fuzz',)):
        parts = relative.parts[1:]
    elif relative.parts[:2] == ('code', 'engine'):
        parts = relative.parts[2:]
    else:
        return None
    folder = CODE / 'code' / 'engine' / parts[0] if parts else None
    if folder is None or not folder.is_dir():
        return None
    parts = parts[:2] if not is_library(folder) and len(parts) > 1 else parts[:1]
    return '/'.join(('code', 'engine', *parts))


def tidy(changed_only=False):
    """clang-tidy over every translation unit of the libraries, their tests,
    tools and fuzz targets: the coverage build's database has all but the fuzz
    targets, the fuzz build's has those. `changed_only` keeps the units whose
    source differs from main, and every unit of a library one of whose
    headers or other files does; a shared header or build file outside every
    library keeps them all."""
    units = {}
    for part in ('coverage', 'fuzz'):
        if not configure(part):
            return False
        database = build_dir(part) / 'compile_commands.json'
        for entry in json.loads(database.read_text(encoding='utf-8')):
            path = Path(entry['file'])
            if not path.is_absolute():
                path = Path(entry['directory']) / path
            path = path.resolve()
            # The dependencies are fetched into build/: under each build's
            # _deps, or into CPM's source cache when CPM_SOURCE_CACHE puts it
            # there, as CI does.
            if CODE.resolve() in path.parents and (CODE.resolve() / 'build') not in path.parents and \
                    '_deps' not in path.parts:
                units.setdefault(path, build_dir(part))
    if changed_only:
        changed = {path for path in changed_files() if CODE.resolve() in path.parents}
        others = [path for path in changed if path.suffix != '.cc']
        # A header or build file outside every library (tests/support, the
        # root's .clang-tidy and CMake files) can change every unit.
        shared = [path for path in others if library_of(path) is None
                  and (path.suffix in ('.hh', '.cmake') or path.name in ('.clang-tidy', 'CMakeLists.txt'))]
        if shared:
            print('tidy: every unit, for ' + ', '.join(
                sorted(path.relative_to(CODE.resolve()).as_posix() for path in shared)))
        else:
            touched = {library_of(path) for path in others} - {None}
            units = {path: database for path, database in units.items()
                     if path in changed or library_of(path) in touched}

    def check(unit):
        path, database = unit
        # The fuzz build links libstdc++ for libFuzzer, but clang-tidy reads
        # every unit as the coverage build's libc++ does: with libstdc++ it
        # reports cppcoreguidelines-pro-type-member-init on wh-sim's state
        # headers (their aggregates have no member initializers) in any unit
        # that includes them and does not construct them. On Windows both
        # builds use MSVC's library, and the flag would read them wrongly.
        stdlib = [] if sys.platform == 'win32' else ['--extra-arg=-stdlib=libc++']
        return run([tool('clang-tidy'), '-p', str(database), '--quiet', *stdlib, str(path)]).stdout

    findings = set()
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        for output in pool.map(check, sorted(units.items())):
            for line in output.splitlines():
                if re.search(r': (warning|error): .*\[[\w.,-]+\]$', line):
                    findings.add(line)
    for line in sorted(findings):
        print(f'tidy: {line}')
    print(f'tidy: {len(units)} translation units, {len(findings)} findings')
    return not findings


def library_sources(library):
    # Private headers too: an inline function or template there is the
    # library's code like any other.
    return sorted(library.glob('src/**/*.cc')) + sorted(library.glob('src/**/*.hh')) + sorted(
        library.glob('include/**/*.hh'))


def mapped_sources(common, sources):
    """The sources the profile has code for. llvm-cov reports every file when
    none of the named ones has any, and a .cc the tests never link has none."""
    exported = run([tool('llvm-cov'), 'export', '-summary-only', *common])
    mapped = {os.path.normcase(os.path.realpath(entry['filename']))
              for entry in json.loads(exported.stdout)['data'][0]['files']}
    return [source for source in sources if os.path.normcase(os.path.realpath(source)) in mapped]


def profiled(name, tests, cwd=None):
    """The tests run under the profile, then merged: whether they passed, and
    llvm-cov's arguments for the profile (none when the tests left no profile
    or the merge failed)."""
    profiles = build_dir('coverage') / 'profiles'
    profiles.mkdir(exist_ok=True)
    raw = profiles / f'{name}.profraw'
    raw.unlink(missing_ok=True)
    result = subprocess.run([str(tests)], capture_output=True, text=True, stdin=subprocess.DEVNULL, cwd=cwd,
                            env=dict(tool_env(), LLVM_PROFILE_FILE=str(raw)))
    summary = result.stdout.strip().splitlines()[-1] if result.stdout.strip() else '(no output)'
    print(f'coverage: {name}: {summary}')
    if result.returncode != 0:
        print(result.stdout[-4000:] + result.stderr[-2000:])
    if not raw.exists():
        print(f'coverage: {name}: the tests left no profile (they did not run to the end)')
        return False, []
    merged = profiles / f'{name}.profdata'
    merge = run([tool('llvm-profdata'), 'merge', '-sparse', str(raw), '-o', str(merged)])
    if merge.returncode != 0:
        print(f'coverage: {name}: llvm-profdata merge failed\n' + merge.stdout[-2000:] + merge.stderr[-2000:])
        return False, []
    return result.returncode == 0, ['-instr-profile', str(merged), str(tests)]


# The share of its lines an app library's tests must cover (docs/rules.md,
# rule 14). An engine library's must cover everything.
APP_LINES = 80


def coverage(report_dir, with_app, summary_file):
    if not build('coverage'):
        return False
    ok = True
    measured = []
    # Each source built here, and its object file.
    database = json.loads((build_dir('coverage') / 'compile_commands.json').read_text(encoding='utf-8'))
    compiled = {(Path(entry['directory']) / entry['file']).resolve(): Path(entry['directory']) / entry['output']
                for entry in database if 'output' in entry}
    for library in libraries() + (app_libraries() if with_app else []):
        tests = build_dir('coverage') / 'tests' / library.tests / f'wh-{library.name}-tests{EXE}'
        if library.area == 'app' and not tests.exists():
            # An app library for another system (Windows, Steam) has no tests here.
            print(f'coverage: {library.name}: no tests built here')
            continue
        passed, common = profiled(library.name, tests)
        ok = passed and ok
        if not common:
            continue
        sources = mapped_sources(common, [str(path) for path in library_sources(library)])
        unlinked = [path for path in library.glob('src/**/*.cc') if str(path) not in sources]
        if unlinked and library.area == 'engine':
            print(f'coverage: {library.name}: not in the tests at all: '
                  + ', '.join(path.relative_to(library.folder).as_posix() for path in unlinked))
            ok = False
            continue
        if unlinked:
            # An app source the tests don't link counts with none of its
            # lines covered, read from its object file. A source for another
            # system (Windows' sockets, say) is not built here at all.
            objects = [compiled[path.resolve()] for path in unlinked if path.resolve() in compiled]
            if objects:
                print(f'coverage: {library.name}: not in the tests at all: '
                      + ', '.join(path.relative_to(library.folder).as_posix() for path in unlinked
                                  if path.resolve() in compiled))
                common = common + [argument for path in objects for argument in ('-object', str(path))]
                sources = mapped_sources(common, [str(path) for path in library_sources(library)])
        if not sources:
            print(f'coverage: {library.name}: declarations only, nothing to measure')
            continue
        report = run([tool('llvm-cov'), 'report', *common, '-show-branch-summary', *sources])
        print(report.stdout + report.stderr)
        total = next((line for line in report.stdout.splitlines() if line.startswith('TOTAL')), None)
        if total is None:
            print(f'coverage: {library.name}: no TOTAL line from llvm-cov')
            ok = False
            continue
        # TOTAL  regions missed %  functions missed %  lines missed %  branches missed %
        numbers = total.split()[1:]
        missed = {name: int(numbers[index]) for name, index in
                  (('regions', 1), ('functions', 4), ('lines', 7), ('branches', 10))}
        lines = int(numbers[6])
        measured.append({'library': library.name, 'area': library.area, 'lines': lines,
                         'covered': lines - missed['lines']})
        print(f'coverage: {library.name}: missed ' + ', '.join(f'{name} {count}' for name, count in missed.items()))
        if library.area == 'app':
            # The app is measured by its lines alone: some SDL and GPU
            # failures cannot be forced from a test.
            share = 100 * (lines - missed['lines']) / lines
            if share < APP_LINES:
                print(f'coverage: {library.name}: {share:.1f}% of its lines, short of {APP_LINES}%')
                ok = False
        elif any(missed.values()):
            ok = False
            shown = run([tool('llvm-cov'), 'show', *common, '-show-branches=count', *sources]).stdout
            uncovered = [line for line in shown.splitlines()
                         if re.search(r'^\s*\d+\|\s+0\|', line) or re.search(r'\[True: 0|False: 0\]', line)
                         or ('|' not in line and line.endswith(':'))]  # the file names
            print('uncovered:\n' + '\n'.join(uncovered[:120]))
        if report_dir:
            run([tool('llvm-cov'), 'show', '-format=html', f'-output-dir={report_dir / library.name}',
                 *common, '-show-branches=count', *sources], check=True)
    if summary_file:
        areas = {}
        for entry in measured:
            area = areas.setdefault(entry['area'], {'lines': 0, 'covered': 0})
            area['lines'] += entry['lines']
            area['covered'] += entry['covered']
        summary_file.parent.mkdir(parents=True, exist_ok=True)
        summary_file.write_text(json.dumps({'areas': areas, 'libraries': measured}, indent=2) + '\n',
                                encoding='utf-8')
    return ok


def sanitize():
    if not build('sanitize'):
        return False
    result = run(['ctest', '--preset', preset_name('sanitize'), '-j', str(os.cpu_count() or 2)], cwd=CODE)
    print('sanitize: ' + next((line for line in result.stdout.splitlines() if 'tests passed' in line),
                              '(no ctest summary)'))
    if result.returncode != 0:
        print(result.stdout[-6000:] + result.stderr[-2000:])
    return result.returncode == 0


def minimized(exe, work, max_len):
    """`work` cut down by libFuzzer's merge to the fewest inputs that reach
    all the code they reach together; whether the merge ran."""
    merged = work.with_name(work.name + '.merged')
    if merged.exists():
        shutil.rmtree(merged)
    merged.mkdir()
    result = run([str(exe), '-merge=1', f'-max_len={max_len}', str(merged), str(work)])
    if result.returncode != 0:
        shutil.rmtree(merged)
        print(result.stderr[-2000:])
        return False
    shutil.rmtree(work)
    merged.rename(work)
    return True


def fuzz(seconds, kept_dataset):
    if not build('fuzz'):
        return False
    ok = True
    jobs = []
    for library in [*libraries(), *app_libraries()]:
        for target in sorted((CODE / 'fuzz' / library.tests).glob('*_fuzz.cc')):
            name = target.stem.removesuffix('_fuzz')
            exe = build_dir('fuzz') / 'fuzz' / library.tests / f'wh-{library.name}-{name}-fuzz{EXE}'
            seeds = target.parent / 'dataset' / target.stem
            if kept_dataset:
                work = kept_dataset.resolve() / f'{library.name}-{name}'
            else:
                work = build_dir('fuzz') / 'dataset' / f'{library.name}-{name}'
                if work.exists():
                    shutil.rmtree(work)
            work.mkdir(parents=True, exist_ok=True)
            artifacts = build_dir('fuzz') / 'artifacts'
            artifacts.mkdir(exist_ok=True)
            # Inputs up to 4 KiB, or as long as the longest seed (a whole
            # match state is tens of kilobytes).
            longest = max((path.stat().st_size for path in seeds.iterdir()), default=0) if seeds.is_dir() else 0
            max_len = max(4096, longest)
            command = [str(exe), str(work)] + ([str(seeds)] if seeds.is_dir() else []) + [
                f'-max_total_time={seconds}', f'-max_len={max_len}', '-print_final_stats=1',
                f'-artifact_prefix={artifacts}{os.sep}']
            jobs.append((library.name, name, command, exe, work, max_len))

    # A kept dataset is merged down after its run, so it holds no input that
    # reaches nothing the others don't.
    def fuzz_one(job):
        _, _, command, exe, work, max_len = job
        result = run(command)
        merged = kept_dataset is not None and result.returncode == 0 and minimized(exe, work, max_len)
        return result, merged

    # One process per target, side by side; half the cores, so a build or
    # the WA.exe steps beside the gate keep theirs.
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        for (library_name, name, _, _, work, _), (result, merged) in zip(jobs, pool.map(fuzz_one, jobs)):
            executed = next((line.split(':')[-1].strip() for line in result.stderr.splitlines()
                             if line.startswith('stat::number_of_executed_units')), '?')
            kept = sum(1 for _ in work.iterdir())
            print(f'fuzz: {library_name} {name}: {executed} inputs in {seconds} s, {kept} in its dataset'
                  + (' after the merge' if merged else '') + f' (exit {result.returncode})')
            if result.returncode != 0:
                print(result.stderr[-4000:])
                ok = False
    return ok


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--report', type=Path, help='also write HTML coverage reports here')
    parser.add_argument('--fuzz-seconds', type=int, default=60)
    parser.add_argument('--fuzz-dataset', type=Path,
                        help='keep the inputs each fuzz target finds here, a folder per target, and start from them '
                        'next time')
    parser.add_argument('--with-app', action='store_true',
                        help=f'coverage also measures the app\'s libraries, each held at {APP_LINES}%% of its lines')
    parser.add_argument('--summary', type=Path,
                        help='coverage also writes each library\'s and each area\'s lines and covered lines here, '
                        'as JSON')
    parser.add_argument('--only', default=','.join(PARTS), help='comma-separated parts to run')
    parser.add_argument('--changed', action='store_true',
                        help='tidy only the translation units that differ from main (a quick check before a commit)')
    args = parser.parse_args()
    parts = [part for part in args.only.split(',') if part]
    print(f'LLVM {llvm_major(LLVM)} at {LLVM}')
    unknown = set(parts) - set(PARTS)
    if unknown:
        parser.error(f'unknown parts: {", ".join(sorted(unknown))}')
    checks = {'format': format_check, 'tidy': lambda: tidy(args.changed),
              'coverage': lambda: coverage(args.report, args.with_app, args.summary),
              'sanitize': sanitize,
              'fuzz': lambda: fuzz(args.fuzz_seconds, args.fuzz_dataset)}
    results = {}
    seconds = {}
    for part in parts:
        began = time.monotonic()
        results[part] = checks[part]()
        seconds[part] = round(time.monotonic() - began)
    for part, ok in results.items():
        print(f'{part}: {"PASS" if ok else "FAIL"} ({seconds[part]} s)')
    passed = all(results.values())
    print('library gate: ' + ('PASS' if passed else 'FAIL'))
    return 0 if passed else 1


if __name__ == '__main__':
    sys.exit(main())
