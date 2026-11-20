#!/usr/bin/env python3
"""Run playback regressions with private networking and a test database."""
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import time
import uuid

build=Path(sys.argv[1]).resolve()
if not str(build).startswith('/tmp/rivendell-position-'):
    raise SystemExit('Expected a disposable /tmp/rivendell-position-* build.')
if '--inside' not in sys.argv:
    env=dict(os.environ,
        RD_SCHEDULER_PARENT_NETNS=os.readlink('/proc/self/ns/net'))
    result=sp.run(['unshare','--mount','--net','--ipc','--pid','--fork',
        '--mount-proc','--propagation','private',sys.executable,__file__,
        str(build),'--inside',
        *(['--audio'] if '--audio' in sys.argv else [])],env=env)
    raise SystemExit(result.returncode)
parent_netns=os.environ['RD_SCHEDULER_PARENT_NETNS']
assert os.readlink('/proc/self/ns/net')!=parent_netns
sp.run(['ip','link','set','lo','up'],check=True)
interfaces=json.loads(sp.check_output(['ip','-j','link']))
assert [x['ifname'] for x in interfaces]==['lo']
assert json.loads(sp.check_output(['ip','-j','route']))==[]
work=build/('scheduler-scope-fixture-'+uuid.uuid4().hex[:8])
work.mkdir()
(work/'data').mkdir()
(work/'audio').mkdir()
name='rivendell_test_scheduler_scope'
conf=work/'rd.conf'
conf.write_text(f"""[Identity]
StationName=position-lab
Password=isolated-position-fixture
[mySQL]
Hostname=127.0.0.1
Loginname=position_test
Password=local-fixture-only
Database={name}
Driver=QMYSQL
[Cae]
AudioRoot={work}/audio
[Tuning]
UseRealtime=No
""")
sp.run(['mount','--bind',str(conf),'/etc/rd.conf'],check=True)
env=dict(os.environ,QT_QPA_PLATFORM='offscreen',RD_TEST_DATABASE=name,
         TZ='America/New_York',NO_PROXY='*',no_proxy='*')
sock=work/'mysql.sock'
log=(work/'database.log').open('w')
sp.run(['mariadb-install-db','--user=root','--datadir='+str(work/'data'),
        '--auth-root-authentication-method=normal','--skip-test-db'],
       stdout=log,stderr=sp.STDOUT,check=True)
db=sp.Popen(['mariadbd','--user=root','--datadir='+str(work/'data'),
    '--socket='+str(sock),'--pid-file='+str(work/'mysql.pid'),
    '--bind-address=127.0.0.1','--port=3306','--skip-name-resolve',
    '--innodb-buffer-pool-size=64M'],stdout=log,stderr=sp.STDOUT)
def sql(text,use=False):
    result=sp.run(['mariadb','--no-defaults','--socket='+str(sock),'-uroot',
        *([name] if use else [])],input=text,text=True,capture_output=True)
    if result.returncode:
        raise RuntimeError(result.stderr)
    return result.stdout
try:
    for attempt in range(100):
        if db.poll() is not None:
            raise RuntimeError('Private database failed: '+str(work))
        try:
            sql('select 1;')
            break
        except RuntimeError:
            time.sleep(.1)
    else:
        raise RuntimeError('Private database did not become ready.')
    sql(f"create database {name}; create user 'position_test'@'127.0.0.1' "
        "identified by 'local-fixture-only'; grant all on "+name+
        ".* to 'position_test'@'127.0.0.1';")
    sp.run([str(build/'utils/rddbmgr/rddbmgr'),'--create',
            '--station-name=position-lab'],env=env,check=True,timeout=60)
    print('ISOLATION: private network and MariaDB; synthetic scheduler data',
          flush=True)
    binary=Path(os.environ.get('RD_SCHEDULER_TEST_BINARY',
        str(build/'tests/scheduler_generation_test'))).resolve()
    if not binary.is_relative_to(build):
        raise SystemExit('Scheduler test binary must be inside the build.')
    result=sp.run([str(binary),
                   '--database='+name,'--socket='+str(sock)],env=env)
    raise SystemExit(result.returncode)
finally:
    db.terminate()
    try:
        db.wait(timeout=10)
    except sp.TimeoutExpired:
        db.kill()
        db.wait()
    log.close()
