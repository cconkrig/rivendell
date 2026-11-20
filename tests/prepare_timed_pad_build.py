#!/usr/bin/env python3
"""Refresh source inputs in an already configured, disposable Linux build."""
import pathlib
import shlex
import subprocess
import sys

source = pathlib.Path(__file__).resolve().parent.parent
build = pathlib.Path(sys.argv[1]).resolve()
if not any(str(build).startswith(prefix) for prefix in (
        '/tmp/rivendell-timed-pad-', '/var/tmp/rivendell-fullpkg-')):
    raise SystemExit('Use a disposable timed PAD or full package build.')
makefiles_changed=False
for folder in ('lib', 'rdlibrary', 'rdlogedit', 'utils/rddbmgr', 'tests'):
    for src in (source / folder).iterdir():
        if src.suffix in ('.cpp', '.h', '.am') and not src.name.startswith('moc_'):
            dest = build / folder / src.name
            data = src.read_bytes().replace(b'\r\n', b'\n')
            if not dest.exists() or dest.read_bytes() != data:
                dest.write_bytes(data)
                makefiles_changed = makefiles_changed or src.suffix == '.am'
if makefiles_changed:
    subprocess.run(['automake', '--add-missing', '--foreign', '-Wno-portability'], cwd=build, check=True)
    subprocess.run(['./config.status'], cwd=build, check=True)
subprocess.run(['make', '-C', 'helpers', '-j4'], cwd=build, check=True)
subprocess.run(['make', '-C', 'lib', '-j6', 'librd.la'], cwd=build, check=True)
for folder in ('rdlibrary', 'rdlogedit', 'utils/rddbmgr'):
    subprocess.run(['make', '-C', folder, '-j4', pathlib.Path(folder).name], cwd=build, check=True)
subprocess.run(['make', '-C', 'tests', '-j4', 'timed_pad_test', 'timed_pad_integration_test'], cwd=build, check=True)
subprocess.run(['tests/timed_pad_test'], cwd=build, check=True)

# Link native screen captures against the same application objects just built.
qt_flags = shlex.split(subprocess.check_output(
    ['pkg-config', '--cflags', 'Qt5Widgets', 'Qt5Sql', 'Qt5Xml', 'Qt5Network', 'Qt5WebKitWidgets'], text=True))
subprocess.run(['c++', '-std=c++11', '-fPIC', '-Ilib', '-Irdlibrary', '-Irdlogedit',
                *qt_flags, '-c', 'tests/timed_pad_screens.cpp', '-o', 'tests/timed_pad_screens.o'],
               cwd=build, check=True)
makefile = (build / 'lib/Makefile').read_text()
link_flags = []
for name in ('LIB_RDLIBS', 'LIBVORBIS', 'QT5_LIBS', 'MUSICBRAINZ_LIBS', 'IMAGEMAGICK_LIBS'):
    line = next(line for line in makefile.splitlines() if line.startswith(name + ' = '))
    link_flags.extend(shlex.split(line.split(' = ', 1)[1]))
objects = sorted(str(p.relative_to(build)) for p in (build / 'rdlibrary').glob('*.o')
                 if p.name not in ('rdlibrary.o', 'moc_rdlibrary.o'))
subprocess.run(['./libtool', '--tag=CXX', '--mode=link', 'g++', '-o', 'tests/timed_pad_screens',
                'tests/timed_pad_screens.o', *objects, 'rdlogedit/render_dialog.o',
                'rdlogedit/moc_render_dialog.o', '-Llib', *link_flags], cwd=build, check=True)
