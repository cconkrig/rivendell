"""Exercises the compiled CGI and GUI in the isolated position fixture."""

import os
import socketserver
import subprocess
import threading
from urllib.parse import urlencode
from xml.etree import ElementTree


class RipcFixture(socketserver.StreamRequestHandler):
    """Provide the CGI's initial user event without any station services."""

    def handle(self):
        self.request.settimeout(10)
        while True:
            command = self.rfile.read(1)
            if not command:
                return
            while not command.endswith(b'!'):
                byte = self.rfile.read(1)
                if not byte:
                    return
                command += byte
            if command == b'PW isolated-position-fixture!':
                self.wfile.write(b'PW +!')
            elif command == b'RU!':
                self.wfile.write(b'RU user!')


def check_updates(build, work, env, sql):
    if (env['RD_TEST_DATABASE'] != 'rivendell_test_position' or
            os.readlink('/proc/self/ns/net') == env['RD_POSITION_PARENT_NETNS']):
        raise RuntimeError('Expected the isolated position fixture')

    def query(statement):
        return sql(statement, True).strip().splitlines()[-1]

    def post(command, status=200, **fields):
        data = urlencode(dict(COMMAND=command, LOGIN_NAME='user',
                              PASSWORD='fixture', **fields)).encode()
        cgi_env = dict(env, REQUEST_METHOD='POST', REMOTE_ADDR='127.0.0.1',
                       REMOTE_HOST='localhost', CONTENT_LENGTH=str(len(data)),
                       CONTENT_TYPE='application/x-www-form-urlencoded',
                       SCRIPT_NAME='/rd-bin/rdxport.cgi',
                       SERVER_NAME='localhost', SERVER_PORT='80',
                       SERVER_PROTOCOL='HTTP/1.1')
        result = subprocess.run([build/'web/rdxport/rdxport.cgi'], input=data,
                                capture_output=True, cwd=work, env=cgi_env,
                                check=True, timeout=15)
        header, _, xml = result.stdout.decode().partition('\n\n')
        if f'Status: {status}' not in header:
            raise RuntimeError((command, header, xml, result.stderr[:500]))
        return ElementTree.fromstring(xml)

    sql("insert ignore into SERVICE_PERMS (STATION_NAME,SERVICE_NAME) "
        "values ('position-lab','TEST');"
        "insert ignore into USER_SERVICE_PERMS (USER_NAME,SERVICE_NAME) "
        "values ('user','TEST');"
        "insert ignore into USER_PERMS (USER_NAME,GROUP_NAME) "
        "values ('user','TEST');"
        "update USERS set MODIFY_CARTS_PRIV='Y',ADDTO_LOG_PRIV='Y',"
        "REMOVEFROM_LOG_PRIV='Y',ARRANGE_LOG_PRIV='Y' where LOGIN_NAME='user';"
        "insert into CART (NUMBER,TYPE,GROUP_NAME,TITLE,FORCED_LENGTH,"
        "CUT_QUANTITY,VALIDITY) values (810012,1,'TEST','Two cuts',180000,2,2),"
        "(810013,2,'TEST','Metadata macro',0,0,2);"
        "insert into CUTS (CUT_NAME,CART_NUMBER,LENGTH,START_POINT,END_POINT,"
        "SEGUE_START_POINT,SEGUE_END_POINT,HOOK_START_POINT,HOOK_END_POINT,"
        "SAMPLE_RATE,CHANNELS,VALIDITY) values "
        "('810012_001',810012,180000,0,180000,176000,180000,0,2000,44100,2,2),"
        "('810012_002',810012,180000,0,180000,174000,180000,0,4000,44100,2,2);"
        "insert into LOG_LINES (LOG_NAME,LINE_ID,COUNT,TYPE,SOURCE,CART_NUMBER,"
        "TIME_TYPE,TRANS_TYPE) values ('segue-fixture',0,0,0,0,810012,0,0),"
        "('segue-fixture',1,1,0,0,810011,0,0);", True)
    names = ['segue-fixture', 'save-fixture']
    names += [f'selector-{i:02}' for i in range(24)]
    sql("insert into LOGS (NAME,SERVICE,LOG_EXISTS,NEXT_ID,ORIGIN_USER,"
        "ORIGIN_DATETIME,MODIFIED_DATETIME,AUTO_REFRESH) values " +
        ','.join(f"('{name}','TEST','Y',2,'user',now(),'2001-01-01','Y')"
                 for name in names), True)
    subprocess.run([build/'tests/log_update_test'], env=env, cwd=work,
                   timeout=30, check=True)
    print('PASS Select Log, segue estimates, cut averages and UTF-8 WAVE',
          flush=True)

    with socketserver.TCPServer(('127.0.0.1', 5006), RipcFixture) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            for fields, expected in [
                    (dict(ASYNCHRONOUS=1), 'Y'),
                    (dict(ASYNCRONOUS=0), 'N'),
                    (dict(ASYNCHRONOUS=0, ASYNCRONOUS=1), 'Y')]:
                post(14, CART_NUMBER=810013, **fields)
                assert query('select ASYNCRONOUS from CART '
                             'where NUMBER=810013') == expected
            print('PASS EditCart both spellings and legacy precedence',
                  flush=True)
            check_save(post, sql, query)
        finally:
            server.shutdown()


def check_save(post, sql, query):
    # Record the public timestamp as each new row is written. This catches
    # early publication deterministically, independent of the host clock.
    sql("create table SAVE_OBSERVER (STAMP datetime);"
        "create trigger observe_save before insert on LOG_LINES for each row "
        "insert into SAVE_OBSERVER select MODIFIED_DATETIME from LOGS "
        "where NAME=NEW.LOG_NAME;", True)
    fields = dict(LOG_NAME='save-fixture', SERVICE_NAME='TEST',
                  DESCRIPTION='Save regression', AUTO_REFRESH=1,
                  START_DATE='', END_DATE='', PURGE_DATE='')
    for i in range(2):
        line = dict(ID=i, TYPE=0, CART_NUMBER=810010+i, TIME_TYPE=0,
                    START_TIME=-1, GRACE_TIME=-1, TRANS_TYPE='play',
                    START_POINT=-1, END_POINT=-1, SEGUE_START_POINT=-1,
                    SEGUE_END_POINT=-1, FADEUP_POINT=-1, FADEUP_GAIN=-3000,
                    FADEDOWN_POINT=-1, FADEDOWN_GAIN=-3000, DUCK_UP_GAIN=0,
                    DUCK_DOWN_GAIN=0, COMMENT='', LABEL='', ORIGIN_USER='user',
                    ORIGIN_DATETIME='2001-01-01 00:00:00', EVENT_LENGTH=-1,
                    LINK_EVENT_NAME='', LINK_START_TIME=0, LINK_LENGTH=0,
                    LINK_START_SLOP=0, LINK_END_SLOP=0, LINK_ID=-1,
                    LINK_EMBEDDED=0, EXT_START_TIME='', EXT_CART_NAME='',
                    EXT_DATA='', EXT_EVENT_ID='', EXT_ANNC_TYPE='')
        fields.update({f'LINE{i}_{key}': val for key, val in line.items()})
    fields['LINE0_SEGUE_GAIN'] = 0
    stamp = "select MODIFIED_DATETIME from LOGS where NAME='save-fixture'"
    count = "select count(*) from LOG_LINES where LOG_NAME='save-fixture'"
    for n in (2, 1):
        if n == 1:
            lock = post(34, LOG_NAME='save-fixture', OPERATION='create',
                        LOCK_GUID='')
            fields['LOCK_GUID'] = lock.findtext('lockGuid')
            assert fields['LOCK_GUID']
        sql("delete from SAVE_OBSERVER; update LOGS set "
            "MODIFIED_DATETIME='2001-01-01' where NAME='save-fixture';", True)
        post(28, LINE_QUANTITY=n, **fields)
        assert query(count) == str(n)
        assert query("select group_concat(SEGUE_GAIN order by COUNT) "
                     "from LOG_LINES where LOG_NAME='save-fixture'") == (
                         '0,-3000' if n == 2 else '0')
        assert query('select count(*) from SAVE_OBSERVER '
                     "where STAMP='2001-01-01'") == str(n)
        assert query(stamp) > '2001-01-01 00:00:00'
    post(34, LOG_NAME='save-fixture', OPERATION='clear',
         LOCK_GUID=fields.pop('LOCK_GUID'))
    sql("drop trigger observe_save; create trigger reject_save before insert "
        "on LOG_LINES for each row signal sqlstate '45000' "
        "set message_text='Fixture write failure';"
        "update LOGS set MODIFIED_DATETIME='2001-01-01' "
        "where NAME='save-fixture';", True)
    post(28, status=500, LINE_QUANTITY=2, **fields)
    assert query(stamp) == '2001-01-01 00:00:00' and query(count) == '1'
    sql("drop trigger reject_save;", True)
    post(28, LINE_QUANTITY=0, **fields)
    assert query(count) == '0'
    print('PASS SaveLog publication, both locks, failure and empty log',
          flush=True)
