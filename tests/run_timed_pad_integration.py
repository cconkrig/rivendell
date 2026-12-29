#!/usr/bin/env python3
"""Run in a private mount namespace with a fresh database and loopback HTTP stub."""
import email.parser
import email.policy
import http.server
import io
import os
import pathlib
import struct
import subprocess
import sys
import threading
import uuid
import wave

build = pathlib.Path(sys.argv[1]).resolve()
screens = pathlib.Path(sys.argv[2]).resolve()
if not any(str(build).startswith(prefix) for prefix in (
        '/tmp/rivendell-timed-pad-', '/var/tmp/rivendell-fullpkg-')):
    raise SystemExit('Expected a disposable build directory.')
screens.mkdir(parents=True, exist_ok=True)
if '--inside' not in sys.argv:
    subprocess.run(['unshare', '--mount', '--propagation', 'private',
                    sys.executable, __file__, str(build), str(screens), '--inside'], check=True)
    raise SystemExit(0)

database = 'rivendell_test_timed_pad_' + uuid.uuid4().hex[:12]
login = 'pad_test_' + uuid.uuid4().hex[:10]
password = uuid.uuid4().hex
work = build / database
work.mkdir()
print(f'Disposable test database: {database}', flush=True)
conf = work / 'rd.conf'
conf.write_text(f'''[Identity]
StationName=timed-pad-test
[mySQL]
Hostname=localhost
Loginname={login}
Password={password}
Database={database}
Driver=QMYSQL
[Cae]
AudioRoot={work}/audio
[Fonts]
Family=DejaVu Sans
DefaultSize=10
ButtonSize=10
LabelSize=10
[Tuning]
ExtendedNextPadEvents=0
''')
# This mount exists only in this child namespace; the host's rd.conf is preserved.
subprocess.run(['mount', '--bind', str(conf), '/etc/rd.conf'], check=True)
env = dict(os.environ, QT_QPA_PLATFORM='offscreen', RD_TEST_DATABASE=database,
           RD_TEST_OUTPUT_DIR=str(work), TZ='America/New_York',
           NO_PROXY='127.77.0.1,127.0.0.1,localhost',
           no_proxy='127.77.0.1,127.0.0.1,localhost')

def sql(statement, capture=False):
    return subprocess.run(['mariadb', '--protocol=socket', '-uroot', '-N', '-e', statement],
                          check=True, text=True, capture_output=capture)

def manager(*args):
    subprocess.run([str(build / 'utils/rddbmgr/rddbmgr'), *args], env=env, check=True)

sql(f'create database `{database}`')
sql(f"create user '{login}'@'localhost' identified by '{password}'")
sql(f"grant all on `{database}`.* to '{login}'@'localhost'")
manager('--create', '--station-name=timed-pad-test')
assert sql(f'select DB from `{database}`.VERSION', True).stdout.strip() == '377'
def timed_columns():
    return sql("select count(*) from information_schema.COLUMNS where "
               f"TABLE_SCHEMA='{database}' and "
               "TABLE_NAME='CYBERCOMP_TIMED_PAD' and "
               "COLUMN_NAME in ('CUT_NAME','TIMED_PAD',"
               "'TIMED_PAD_ENABLED')", True).stdout.strip()
assert timed_columns() == '3'
assert sql(f'select DB from `{database}`.CYBERCOMP_VERSION',
           True).stdout.strip() == '3'
assert sql(f'select count(*) from `{database}`.CYBERCOMP_VERSION',
           True).stdout.strip() == '1'
assert sql("select count(*) from information_schema.TABLES where "
           f"TABLE_SCHEMA='{database}' and TABLE_NAME='CYBERCOMP_SCHEMA'",
           True).stdout.strip() == '0'
assert sql("select count(*) from information_schema.COLUMNS where "
           f"TABLE_SCHEMA='{database}' and TABLE_NAME='CUTS' and "
           "COLUMN_NAME in ('TIMED_PAD','TIMED_PAD_ENABLED')",
           True).stdout.strip() == '0'
original_carts = sql(f'select count(*) from `{database}`.CART', True).stdout
manager('--modify', '--set-schema=377')
assert sql(f'select DB from `{database}`.VERSION', True).stdout.strip() == '377'
assert timed_columns() == '3'
assert sql(f'select DB from `{database}`.CYBERCOMP_VERSION',
           True).stdout.strip() == '3'
assert original_carts == sql(f'select count(*) from `{database}`.CART', True).stdout
sql(f'update `{database}`.CYBERCOMP_VERSION set DB=1')
manager('--modify')
assert sql(f'select DB from `{database}`.CYBERCOMP_VERSION',
           True).stdout.strip() == '3'
sql(f'update `{database}`.CYBERCOMP_VERSION set DB=4')
future = subprocess.run([str(build / 'utils/rddbmgr/rddbmgr'), '--modify'],
                        env=env, text=True, capture_output=True)
assert future.returncode != 0 and 'unsupported CyberComp' in future.stderr
sql(f'update `{database}`.CYBERCOMP_VERSION set DB=3')
print('Separate CyberComp migration and repeat modify passed', flush=True)
sql(f"update `{database}`.STATIONS set HTTP_STATION='timed-pad-test',IPV4_ADDRESS='127.77.0.1' "
    "where NAME='timed-pad-test'")
sql(f"insert ignore into `{database}`.GROUPS (NAME,DESCRIPTION,ENABLE_NOW_NEXT,DEFAULT_CUT_LIFE) "
    "values ('TEST','Test shows','Y',-1)")
sql(f"insert into `{database}`.USER_PERMS (USER_NAME,GROUP_NAME) values ('user','TEST')")

requests = []
class ExportFixture(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        body = self.rfile.read(int(self.headers['Content-Length']))
        mime = ('Content-Type: ' + self.headers['Content-Type'] + '\r\nMIME-Version: 1.0\r\n\r\n').encode() + body
        message = email.parser.BytesParser(policy=email.policy.default).parsebytes(mime)
        fields = {part.get_param('name', header='content-disposition'):
                  part.get_payload(decode=True).decode() for part in message.iter_parts()}
        assert self.path == '/rd-bin/rdxport.cgi'
        cart = int(fields['CART_NUMBER'])
        assert cart in (12346, 12347), fields
        start, end = int(fields['START_POINT']), int(fields['END_POINT'])
        rate, channels = int(fields['SAMPLE_RATE']), int(fields['CHANNELS'])
        requests.append((cart, start, end))
        data = io.BytesIO()
        with wave.open(data, 'wb') as audio:
            audio.setnchannels(channels)
            audio.setsampwidth(2)
            audio.setframerate(rate)
            sample = 3277 if cart == 12346 else 6554
            assert channels == 2
            audio.writeframes(struct.pack('<hh', sample, -sample) * ((end-start)*rate//1000))
        content = data.getvalue()
        self.send_response(200)
        self.send_header('Content-Type', 'audio/wav')
        self.send_header('Content-Length', str(len(content)))
        self.end_headers()
        self.wfile.write(content)
    def log_message(self, *args):
        pass

server = http.server.ThreadingHTTPServer(('127.77.0.1', 80), ExportFixture)
thread = threading.Thread(target=server.serve_forever, daemon=True)
thread.start()
try:
    subprocess.run([str(build / 'tests/timed_pad_integration_test')], env=env, check=True)
finally:
    server.shutdown()
    server.server_close()
assert requests == [(12346, 0, 2000), (12347, 0, 3000)], requests
with wave.open(str(work / 'rendered.wav'), 'rb') as audio:
    rate = audio.getframerate()
    assert audio.getnframes() == rate * 4500 // 1000
    assert audio.getnchannels() == 2
    samples = struct.unpack('<' + 'h' * (2 * audio.getnframes()),
                            audio.readframes(audio.getnframes()))
    for channel, sign in ((0, 1), (1, -1)):
        frames = samples[channel::2]
        assert all(abs(sign * sample - 3277) < 4 for sample in frames[rate:rate+32])
        assert sign * frames[rate * 1500 // 1000] > 9000
        assert all(abs(sign * sample - 6554) < 4 for sample in frames[rate*3:rate*3+32])
print('Stereo PCM verified: 4.5 seconds with both channels intact and segue at 1.5 seconds', flush=True)
subprocess.run([str(build / 'tests/timed_pad_screens'), str(screens)], env=env, check=True)
print(f'Native screens saved in {screens}', flush=True)
sql(f'drop database `{database}`')
sql(f"drop user '{login}'@'localhost'")
print('Disposable database removed; original rd.conf unchanged outside namespace', flush=True)
