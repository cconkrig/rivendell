#!/usr/bin/env python3
"""Actual services, private MariaDB, dummy JACK, no external network routes."""
import array
import bisect
import codecs
import datetime
import http.server
import hashlib
import json
import math
import os
import pathlib
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
import uuid
import wave

build = pathlib.Path(sys.argv[1]).resolve()
reports = pathlib.Path(sys.argv[2]).resolve()
source = pathlib.Path(__file__).resolve().parent.parent
if not str(build).startswith('/tmp/rivendell-timed-pad-'):
    raise SystemExit('Expected a disposable timed PAD build.')
if '--inside' not in sys.argv:
    env = dict(os.environ, RD_E2E_PARENT_NETNS=os.readlink('/proc/self/ns/net'))
    subprocess.run(['unshare', '--mount', '--net', '--ipc', '--pid', '--fork',
        '--mount-proc', '--propagation', 'private', sys.executable, __file__,
        str(build), str(reports), '--inside'], env=env, check=True)
    raise SystemExit(0)

run_id = datetime.datetime.now().strftime('%Y%m%d-%H%M%S-') + uuid.uuid4().hex[:6]
work = pathlib.Path('/tmp/rivendell-timed-pad-e2e-' + run_id)
work.mkdir(mode=0o755)
report = reports / run_id
report.mkdir(parents=True)
database = 'rivendell_test_timed_pad_e2e_' + uuid.uuid4().hex[:10]
password = uuid.uuid4().hex
station_password = uuid.uuid4().hex
server_name = 'timed-pad-' + uuid.uuid4().hex[:8]
logs = []
processes = []
receiver_stop = threading.Event()
http_server = None
recorder = None
manifest = {'run_id': run_id, 'work': str(work), 'database': database,
            'parent_network_namespace': os.environ['RD_E2E_PARENT_NETNS'],
            'network_namespace': os.readlink('/proc/self/ns/net'),
            'production_access': False, 'fixture_seconds': 5400}
assert manifest['network_namespace'] != manifest['parent_network_namespace']
subprocess.run(['ip', 'link', 'set', 'lo', 'up'], check=True)
interfaces = json.loads(subprocess.check_output(['ip', '-j', 'link', 'show']))
assert [x['ifname'] for x in interfaces] == ['lo']
assert not json.loads(subprocess.check_output(['ip', '-j', 'route', 'show']))
subprocess.run(['mount', '-t', 'tmpfs', '-o', 'mode=1777', 'tmpfs', '/dev/shm'], check=True)
for folder in ('audio', 'tmp', 'mysql-data', 'home', 'config', 'cache', 'runtime'):
    (work / folder).mkdir()
(work/'runtime').chmod(0o700)
os.chown(work / 'audio', 65534, 65534)
os.chown(work / 'tmp', 65534, 65534)
(work / 'tmp').chmod(0o1777)
conf = work / 'rd.conf'
conf.write_text(f'''[Identity]
StationName=pad-e2e-lab
Password={station_password}
AudioOwner=nobody
AudioGroup=nogroup
PypadOwner=nobody
PypadGroup=nogroup
[mySQL]
Hostname=127.0.0.1
Loginname=pad_e2e
Password={password}
Database={database}
Driver=QMYSQL
[Cae]
AudioRoot={work}/audio
[Tuning]
UseRealtime=No
ExtendedNextPadEvents=0
TempDirectory={work}/tmp
''')
hosts = work / 'hosts'
hosts.write_text('127.0.0.1 localhost pad-e2e-lab\n::1 localhost\n')
subprocess.run(['mount', '--bind', str(conf), '/etc/rd.conf'], check=True)
subprocess.run(['mount', '--bind', str(hosts), '/etc/hosts'], check=True)
env = dict(os.environ, QT_QPA_PLATFORM='offscreen', RD_TEST_DATABASE=database,
    RD_E2E_WORK=str(work), RD_E2E_NETWORK_ISOLATED='yes',
    JACK_DEFAULT_SERVER=server_name, TMPDIR=str(work / 'tmp'),
    HOME=str(work/'home'), XDG_CONFIG_HOME=str(work/'config'),
    XDG_CACHE_HOME=str(work/'cache'), XDG_RUNTIME_DIR=str(work/'runtime'),
    NO_PROXY='*', no_proxy='*', TZ='America/New_York')

def launch(name, command, extra_env=None):
    handle = (work / (name + '.log')).open('wb')
    logs.append(handle)
    proc = subprocess.Popen(command, stdout=handle, stderr=subprocess.STDOUT,
        cwd=work, env=extra_env or env)
    processes.append((name, proc))
    return proc

def wait(predicate, message, timeout=30):
    start = time.monotonic()
    while time.monotonic()-start < timeout:
        if predicate():
            return
        time.sleep(0.1)
    raise AssertionError(message)

def listening(port):
    try:
        with socket.create_connection(('127.0.0.1', port), timeout=0.2):
            return True
    except OSError:
        return False

mysql_socket = work / 'mysql.sock'
def sql(statement, db=False):
    args = ['mariadb', '--protocol=socket', '--socket='+str(mysql_socket), '-uroot', '-N']
    if db:
        args.append(database)
    result = subprocess.run(args, input=statement, text=True, capture_output=True, check=True)
    return result.stdout.strip()

def capture_pad():
    decoder = json.JSONDecoder()
    utf8 = codecs.getincrementaldecoder('utf-8')()
    buffer = ''
    with socket.create_connection(('127.0.0.1',34289)) as connection, \
            (work / 'tcp-pad.jsonl').open('w') as output:
        connection.settimeout(0.2)
        while not receiver_stop.is_set():
            try:
                chunk = connection.recv(65536)
            except socket.timeout:
                continue
            if not chunk:
                break
            buffer += utf8.decode(chunk)
            while buffer.strip():
                buffer = buffer.lstrip()
                try:
                    document, end = decoder.raw_decode(buffer)
                except json.JSONDecodeError:
                    break
                output.write(json.dumps({'monotonic':time.monotonic(), 'document':document})+'\n')
                output.flush()
                buffer = buffer[end:]

class ActualCgi(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        assert self.path == '/rd-bin/rdxport.cgi'
        request = work / ('cgi-in-'+uuid.uuid4().hex)
        response = work / ('cgi-out-'+uuid.uuid4().hex)
        length = int(self.headers['Content-Length'])
        with request.open('wb') as out:
            remaining = length
            while remaining:
                data = self.rfile.read(min(1024*1024, remaining))
                if not data:
                    raise OSError('Incomplete POST')
                out.write(data)
                remaining -= len(data)
        cgi_env = dict(env, REQUEST_METHOD='POST', REMOTE_ADDR='127.0.0.1',
            REMOTE_HOST='localhost', CONTENT_LENGTH=str(length),
            CONTENT_TYPE=self.headers['Content-Type'], SERVER_PROTOCOL='HTTP/1.1',
            SCRIPT_NAME='/rd-bin/rdxport.cgi', SERVER_NAME='localhost', SERVER_PORT='80')
        with request.open('rb') as data, response.open('wb') as out, \
                (work / 'cgi-stderr.log').open('ab') as errors:
            result = subprocess.run([str(build / 'web/rdxport/rdxport.cgi')],
                stdin=data, stdout=out, stderr=errors, env=cgi_env, cwd=work, timeout=300)
        with response.open('rb') as data:
            headers = {}
            while True:
                line = data.readline()
                if line in (b'\n', b'\r\n', b''):
                    break
                if b':' in line:
                    key, value = line.decode('utf-8', errors='replace').split(':', 1)
                    headers[key.lower()] = value.strip()
            status = int(headers.get('status','200').split()[0])
            payload_length = response.stat().st_size-data.tell()
            self.send_response(status)
            self.send_header('Content-Type', headers.get('content-type','application/octet-stream'))
            self.send_header('Content-Length', str(payload_length))
            self.end_headers()
            shutil.copyfileobj(data, self.wfile, 1024*1024)
        with (work / 'http-requests.jsonl').open('a') as log:
            log.write(json.dumps({'time':time.monotonic(), 'request_bytes':length,
                'response_bytes':payload_length, 'status':status, 'cgi_exit':result.returncode})+'\n')
        request.unlink()
        response.unlink()
    def log_message(self, *args):
        pass

def generate_show():
    cues = [(0,330,'Opening'),(6,440,'Track 02'),(20,550,'Long section'),
            (2700,660,'Midpoint A'),(2708,770,'Midpoint B'),
            (5390,880,'Closing A'),(5398,990,'Closing B')]
    # Exact one-second integer-frequency periods make each segment identifiable.
    tones = {frequency:struct.pack('<48000h', *[round(6553*math.sin(2*math.pi*frequency*n/48000))
             for n in range(48000)]) for _,frequency,_ in cues}
    with wave.open(str(work / 'original-show.wav'),'wb') as audio:
        audio.setnchannels(1)
        audio.setsampwidth(2)
        audio.setframerate(48000)
        cue = 0
        for second in range(5400):
            if cue+1 < len(cues) and second >= cues[cue+1][0]:
                cue += 1
            audio.writeframesraw(tones[cues[cue][1]])
    text = ''
    for index,(offset,frequency,name) in enumerate(cues):
        text += f'{offset//3600:02d}:{offset//60%60:02d}:{offset%60:02d}=PAD Test Artist {index+1:02d};{name} - {frequency} Hz\n'
    (work / 'original-show.txt').write_text(text)
    print('Generated 90-minute, 48 kHz PCM show and seven timed entries',flush=True)

def analyse():
    actions = [json.loads(line) for line in (work/'actions.jsonl').read_text().splitlines()]
    pads = [json.loads(line) for line in (work/'tcp-pad.jsonl').read_text().splitlines()]
    assert actions[-1]['event'] == 'PASS', actions[-1]
    timing = json.loads((work/'audio-capture.json').read_text())
    blocks=[json.loads(line) for line in (work/'audio-capture.json.blocks.jsonl').read_text().splitlines()]
    block_times=[block['monotonic'] for block in blocks]
    assert timing['dropped_frames'] == 0, timing
    result = {'audio_windows':[], 'pause_checks':[], 'pad_updates':len(pads),
              'capture':timing, 'playback_checks':actions[-1]['checks']}
    with wave.open(str(work/'actual-output.wav'),'rb') as audio:
        rate = audio.getframerate()
        def samples_at(when, duration=0.25):
            index=bisect.bisect_right(block_times,when)-1
            assert index>=0,'Requested time precedes audio capture'
            # Map through actual callback timestamps rather than assuming that
            # the dummy device's frame clock and host wall clock cannot drift.
            frame = blocks[index]['frame']+round((when-block_times[index])*rate)
            assert 0 <= frame < audio.getnframes(), frame
            audio.setpos(frame)
            values = array.array('h',audio.readframes(round(duration*rate)))
            return values[::2]
        def frequency_at(when):
            values = samples_at(when)
            rms = math.sqrt(sum(v*v for v in values)/len(values))
            energies = {}
            for frequency in (330,440,550,660,770,880,990):
                coeff = 2*math.cos(2*math.pi*frequency/rate)
                q1=q2=0.0
                for sample in values:
                    q0=sample+coeff*q1-q2
                    q2,q1=q1,q0
                energies[frequency]=q1*q1+q2*q2-coeff*q1*q2
            return max(energies,key=energies.get),rms
        for action in actions:
            if action['event']=='playing':
                expected = int(action['expected'].split(' - ')[1].split()[0])
                actual,rms = frequency_at(action['monotonic']+0.6)
                assert actual==expected and rms>1000, (action,actual,rms)
                result['audio_windows'].append({'stage':action['stage'],
                    'scenario':action['scenario'],'expected_hz':expected,'recorded_hz':actual,'rms':rms})
            if action['event']=='paused':
                values = samples_at(action['monotonic']+1,1)
                rms = math.sqrt(sum(v*v for v in values)/len(values))
                assert rms<10, (action,rms)
                resume = next(a for a in actions if a['event']=='resume_request' and
                              a['stage']==action['stage'] and a['monotonic']>action['monotonic'])
                during = [p for p in pads if action['monotonic']+0.3 < p['monotonic'] < resume['monotonic']]
                assert not any(p['document']['padUpdate'].get('now') for p in during), during
                result['pause_checks'].append({'stage':action['stage'],'recorded_rms':rms,
                    'hold_seconds':resume['monotonic']-action['monotonic'],'no_future_song_PAD':True})
        for pad in pads:
            now = pad['document']['padUpdate'].get('now')
            if now and ' - ' in now.get('title','') and now['title'].endswith(' Hz'):
                expected=int(now['title'].split(' - ')[1].split()[0])
                actual,rms=frequency_at(pad['monotonic']+0.6)
                # Ignore a cue if playback is stopped/paused within this measurement window.
                intervening=[a for a in actions if pad['monotonic']<a['monotonic']<pad['monotonic']+0.9
                    and a['event'] in ('stop_request','pause_request','natural_end')]
                if not intervening:
                    assert actual==expected and rms>1000,(now,actual,rms)
    pcm_hashes={}
    for filename in ('original-show.wav','rendered-show.wav',
                     'audio/810001_001.wav','audio/810002_001.wav'):
        with wave.open(str(work/filename),'rb') as audio:
            assert audio.getnframes()==5400*48000 and audio.getframerate()==48000
            digest=hashlib.sha256()
            while True:
                data=audio.readframes(48000*10)
                if not data:
                    break
                digest.update(data)
            pcm_hashes[filename]=digest.hexdigest()
    assert len(set(pcm_hashes.values()))==1,pcm_hashes
    consumer=(work/'pypad-output.txt').read_text()
    for cart in ('810001','810002'):
        for name in ('Opening - 330 Hz','Track 02 - 440 Hz','Midpoint A - 660 Hz',
                     'Midpoint B - 770 Hz','Closing A - 880 Hz','Closing B - 990 Hz'):
            assert any(cart in line and name in line for line in consumer.splitlines()), (cart,name)
    result['shipped_pypad_consumer_verified']=True
    result['full_duration_files_verified']=4
    result['decoded_PCM_SHA256']=pcm_hashes
    (work/'analysis.json').write_text(json.dumps(result,indent=2))
    return result

try:
    manifest['status']='setting_up'
    (report/'manifest.json').write_text(json.dumps(manifest,indent=2))
    with (work/'database-init.log').open('wb') as log:
        subprocess.run(['mariadb-install-db','--user=root', '--datadir='+str(work/'mysql-data'),
            '--auth-root-authentication-method=normal','--skip-test-db'], stdout=log,
            stderr=subprocess.STDOUT, env=env, check=True)
    launch('mariadb',['mariadbd','--user=root','--datadir='+str(work/'mysql-data'),
        '--socket='+str(mysql_socket),'--pid-file='+str(work/'mysql.pid'),
        '--bind-address=127.0.0.1','--port=3306','--skip-name-resolve',
        '--innodb-buffer-pool-size=128M','--log-error='+str(work/'mysql-error.log')])
    wait(lambda:mysql_socket.exists() and listening(3306),'Private database failed to start')
    sql(f"create database `{database}`; create user 'pad_e2e'@'127.0.0.1' identified by '{password}';"
        f"grant all on `{database}`.* to 'pad_e2e'@'127.0.0.1';")
    with (work/'schema.log').open('wb') as log:
        subprocess.run([str(build/'utils/rddbmgr/rddbmgr'),'--create',
            '--station-name=pad-e2e-lab'], env=env, stdout=log,stderr=subprocess.STDOUT,check=True)
    sql("update STATIONS set IPV4_ADDRESS='127.0.0.1',HTTP_STATION='localhost',"
        "CAE_STATION='localhost',JACK_PORTS=2,START_JACK='N',DEFAULT_NAME='user',USER_NAME='user',"
        f"JACK_SERVER_NAME='{server_name}' where NAME='pad-e2e-lab';"
        "insert ignore into `GROUPS` (NAME,DESCRIPTION,ENABLE_NOW_NEXT,DEFAULT_CUT_LIFE) "
        "values ('TEST','Isolated timed PAD test','Y',-1);"
        "insert into USER_PERMS (USER_NAME,GROUP_NAME) values ('user','TEST');",True)
    for cart in (810001,810002):
        sql(f"insert into CART (NUMBER,TYPE,GROUP_NAME,TITLE,ARTIST) values "
            f"({cart},1,'TEST','E2E Show {cart}','Container Artist');"
            f"insert into CUTS (CUT_NAME,CART_NUMBER,DESCRIPTION) values ('{cart}_001',{cart},'90 minute show');",True)
    generate_show()
    launch('jack',['jackd','--no-realtime','--name',server_name,'-d','dummy',
        '-r','48000','-p','1024','-C','2','-P','2'])
    time.sleep(2)
    launch('caed',[str(build/'cae/caed'),'--skip-service-check','-d'])
    wait(lambda:listening(5005),'Real CAE failed to start')
    wait(lambda:sql("select count(*) from AUDIO_CARDS where STATION_NAME='pad-e2e-lab' and DRIVER=2",True)=='1',
         'JACK audio card was not registered')
    launch('ripcd',[str(build/'ripcd/ripcd'),'--skip-service-check','-d'])
    wait(lambda:listening(5006),'Real RIPC failed to start')
    launch('rdpadd',[str(build/'rdpadd/rdpadd')])
    wait(lambda:listening(34289),'Real TCP PAD server failed to start')
    http_server=http.server.ThreadingHTTPServer(('127.0.0.1',80),ActualCgi)
    threading.Thread(target=http_server.serve_forever,daemon=True).start()
    threading.Thread(target=capture_pad,daemon=True).start()
    deps=pathlib.Path('/tmp/rivendell-timed-pad-python-deps')
    for package in deps.glob('python3-mysqldb*.deb'):
        subprocess.run(['dpkg-deb','--extract',str(package),str(deps/'extracted')],check=True)
    consumer_config=work/'pypad.ini'
    consumer_config.write_text(f'''[File1]
Filename={work}/pypad-output.txt
Append=1
FormatString=%n|%j|%a|%t|%h\\n
Encoding=0
MasterLog=Yes
Aux1Log=No
Aux2Log=No
[NowGroups]
Group1=TEST
[NextGroups]
''')
    consumer_env=dict(env,PYTHONPATH=str(deps/'extracted/usr/lib/python3/dist-packages')+':'+str(source/'apis/pypad/api'))
    launch('pypad',[sys.executable,str(source/'apis/pypad/scripts/pypad_filewrite.py'),
        '127.0.0.1','34289',str(consumer_config)],consumer_env)
    recorder=launch('audio-capture',[str(build/'tests/timed_pad_capture'),
        str(work/'actual-output.wav'),str(work/'audio-capture.json')])
    time.sleep(1)
    assert recorder.poll() is None,'Audio capture failed'
    print('Private services ready; starting real import/playback/render/reimport cases',flush=True)
    manifest['status']='running'
    (report/'manifest.json').write_text(json.dumps(manifest,indent=2))
    test=launch('playback',[str(build/'tests/timed_pad_e2e')])
    start=time.monotonic()
    last_event=''
    while test.poll() is None:
        time.sleep(1)
        if (work/'actions.jsonl').exists():
            lines=(work/'actions.jsonl').read_text().splitlines()
            if lines:
                current=json.loads(lines[-1])
                if current['event']!=last_event:
                    print(current['event'],current.get('stage',''),flush=True)
                    last_event=current['event']
        if time.monotonic()-start>600:
            raise TimeoutError('End-to-end test exceeded ten minutes')
    assert test.returncode==0,'Playback driver failed; see playback.log and actions.jsonl'
    time.sleep(1)
    recorder.terminate()
    assert recorder.wait(timeout=15)==0,'Audio capture reported dropped frames'
    receiver_stop.set()
    analysis=analyse()
    subprocess.run([sys.executable,str(source/'tests/verify_timed_pad_metadata.py'),
        str(work),str(work/'metadata-verification.json')],env=env,check=True,
        stdout=subprocess.DEVNULL)
    subprocess.run([sys.executable,str(source/'tests/verify_timed_pad_audio_sync.py'),
        str(work),str(work/'audio-pad-sync.json')],env=env,check=True,
        stdout=subprocess.DEVNULL)
    manifest.update(status='PASS',analysis=analysis)
    print('PASS: actual output, pause/resume, partway starts, render and reimport verified',flush=True)
except BaseException as error:
    manifest.update(status='FAIL',error=str(error))
    raise
finally:
    receiver_stop.set()
    if http_server:
        http_server.shutdown()
        http_server.server_close()
    for name,proc in reversed(processes):
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
    for log in logs:
        log.close()
    manifest['services_stopped']=all(proc.poll() is not None for _,proc in processes)
    for pattern in ('*.json','*.jsonl','*.log','*.txt','*.png'):
        for path in work.glob(pattern):
            if path.is_file():
                shutil.copy2(path,report/path.name)
    (report/'manifest.json').write_text(json.dumps(manifest,indent=2))
    (reports/'latest.json').write_text(json.dumps({'report':str(report),**manifest},indent=2))
    print('Evidence:',report,'; long audio retained:',work,flush=True)
