#!/usr/bin/env python3
"""Build the real services used by the network-isolated timed PAD test."""
import pathlib
import shlex
import subprocess
import sys

source = pathlib.Path(__file__).resolve().parent.parent
build = pathlib.Path(sys.argv[1]).resolve()
if not str(build).startswith('/tmp/rivendell-timed-pad-'):
    raise SystemExit('Expected a disposable timed PAD build.')
for folder in ('cae', 'rdalsa', 'rdhpi', 'rdpadd', 'ripcd', 'web/rdxport'):
    for path in (source / folder).iterdir():
        if path.suffix in ('.cpp', '.h'):
            dest = build / folder / path.name
            data = path.read_bytes().replace(b'\r\n', b'\n')
            if not dest.exists() or dest.read_bytes() != data:
                dest.write_bytes(data)
for folder, target in [('rdalsa', 'librdalsa.la'), ('rdhpi', 'librdhpi.la'),
                       ('cae', 'caed'), ('rdpadd', 'rdpadd'), ('ripcd', 'ripcd'),
                       ('web/rdxport', 'rdxport.cgi')]:
    subprocess.run(['make', '-C', folder, '-j6', target], cwd=build, check=True)

flags = shlex.split(subprocess.check_output(['pkg-config', '--cflags',
    'Qt5Widgets', 'Qt5Sql', 'Qt5Xml', 'Qt5Network', 'Qt5WebKitWidgets'], text=True))
subprocess.run(['c++', '-std=c++11', '-fPIC', '-Ilib', *flags,
    '-c', str(source / 'tests/timed_pad_e2e.cpp'), '-o', 'tests/timed_pad_e2e.o'],
    cwd=build, check=True)
makefile = (build / 'lib/Makefile').read_text()
libs = []
for name in ('LIB_RDLIBS', 'LIBVORBIS', 'QT5_LIBS', 'MUSICBRAINZ_LIBS', 'IMAGEMAGICK_LIBS'):
    line = next(line for line in makefile.splitlines() if line.startswith(name+' = '))
    libs.extend(shlex.split(line.split(' = ', 1)[1]))
subprocess.run(['./libtool', '--tag=CXX', '--mode=link', 'g++', '-o',
    'tests/timed_pad_e2e', 'tests/timed_pad_e2e.o', '-Llib', *libs], cwd=build, check=True)
audio_flags = shlex.split(subprocess.check_output(
    ['pkg-config', '--cflags', '--libs', 'jack', 'sndfile'], text=True))
subprocess.run(['c++', '-std=c++11', str(source / 'tests/timed_pad_capture.cpp'),
    *audio_flags, '-o', 'tests/timed_pad_capture'], cwd=build, check=True)
