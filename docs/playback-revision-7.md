# Rivendell 4.5.0-cybercomp-7

Local Ubuntu 24.04 amd64 build on `feature/bug-fixes`. The upstream v4
base is `d81f7ea3`. This revision uses the existing database schema.

## Playback

- A pending CAE load now follows its event through insertions, moves and
  removals. Removing the target or choosing another event still cancels it.
- A sleeping macro keeps its own line number across edits. Stopping the
  macro finishes that line and releases any deferred log refresh.
- Full log saves prepare the row data first. A short write lock on
  `LOG_LINES` covers replacement by log name and position and removal of
  old trailing rows. This also works on MyISAM. The Web API publishes the
  modification time and notification after a successful row save.
- The log player compares the highest physical row ID in the loaded
  snapshot when modification timestamps are equal. A saved line receives
  a new ID while its logical line ID survives. Duplicate notifications
  leave the queue alone. This covers the Rivendell save paths. An external
  in-place SQL change that also leaves the timestamp unchanged has no
  such signal.

## Upstream patches to review before rebasing

These were open pull requests at build time. Check for merged equivalents
when updating the branch.

| Pull request | Reviewed head | Local change |
| --- | --- | --- |
| [999](https://github.com/ElvishArtisan/rivendell/pull/999) | `4fcf8309` | Reload Select Log and reset selection and scroll position. |
| [1052](https://github.com/ElvishArtisan/rivendell/pull/1052) | `d6109a84` | Correct segue estimates and multi-cut segue and hook averages. |
| [1053](https://github.com/ElvishArtisan/rivendell/pull/1053) | `3cf60307` | Align exported RDXL data using UTF-8 byte counts. |
| [1066](https://github.com/ElvishArtisan/rivendell/pull/1066) | `48c75030` | Accept ASYNCHRONOUS in EditCart while preserving ASYNCRONOUS precedence. |

Existing cart averages are recalculated when the cart is updated. A full
`rddbmgr --check` also offers recalculation. The local adaptation honors
the normal yes/no response and keeps enforced lengths. Package installation
does not initiate a library-wide recalculation.

## Local verification

Use a disposable Ubuntu build with the dependencies in `INSTALL`. The test
runners expect an existing mount target at `/etc/rd.conf` and permission
to create private namespaces. The commands below run as root in the lab.
The playback and scheduler runners create their own MariaDB databases and
allow only loopback networking.

```sh
export DOCBOOK_STYLESHEETS=/usr/share/xml/docbook/stylesheet/docbook-xsl-ns
./autogen.sh
chmod +x debian/rules
DEBUILD_MAKE_ARGS=-j5 debian/rules build
export LD_LIBRARY_PATH="$PWD/lib/.libs:$PWD/rdhpi/.libs:$PWD/rdalsa/.libs"
# Use a disposable build path under /tmp/rivendell-position-*
python3 tests/run_play_deck_position.py "$PWD" --updates
python3 tests/run_play_deck_position.py "$PWD" --audio
python3 tests/run_scheduler_scope_test.py "$PWD"
debian/rules binary
python3 tests/check_debian_package_set.py ../rivendell*_4.5.0-cybercomp-7_*.deb
```

The update fixture exercises the actual Select Log dialog offscreen, reads
back WAVE files, and invokes the compiled CGI with an isolated RIPC test
peer. A database trigger records the timestamp visible as each row is
written. Both lock paths, rejected writes, empty logs, and duplicate
notifications are covered.

The local full-song recording measured 241.110 seconds from the opening
440 Hz tone through the final 1320 Hz tone. A separate offscreen RDAirPlay
run with local CAE, `ripcd`, `rdcatchd` and dummy JACK measured 1.20 seconds
between songs with a 3000 ms fade and 4000 ms timer. Repeating the test
with an inserted 800 ms sleep macro and issuing a refresh during that
macro played the next tone once. The binaries extracted from the Debian
packages also passed that refresh test. Timing depends on the audio
backend and timer scheduling.

The isolated `make check` run passed seven tests with zero failures.
Scheduler generation requires explicit database and socket arguments.
It skipped in Automake and passed through its dedicated runner. The
Ogg/Vorbis test used `RD_OGG_AUDIO_TEST=1` and the locally built
`rdconvert --skip-service-check` inside the private namespace.
