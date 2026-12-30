"""Test the exact VM setup queries against disposable databases."""
import json
import sqlite3
from pathlib import Path

source = Path(__file__).with_name('init').read_text()
statements = source.split('sqlite3 -bail "$db" "')
assert len(statements) == 3
flags, switch = [s.split('") ||', 1)[0] for s in statements[1:]]
field = source.split("field='", 1)[1].split("'", 1)[0]

for state in (None, 0, 1):
    for complete in (False, True):
        db = sqlite3.connect(':memory:')
        for name in ['SETTINGSDATA', 'USER_SETTINGSDATA_SECURE_100'][:1+int(complete)]:
            db.execute(f'CREATE TABLE {name}(ID INTEGER PRIMARY KEY, KEYWORD TEXT NOT NULL UNIQUE, VALUE TEXT)')
        db.execute("INSERT INTO SETTINGSDATA(KEYWORD,VALUE) VALUES('other','unchanged')")
        if state is not None:
            db.execute("INSERT INTO SETTINGSDATA(KEYWORD,VALUE) VALUES('device_provisioned',?)", (state,))
        db.commit()
        before = list(db.execute('SELECT * FROM SETTINGSDATA'))
        try:
            db.executescript(flags)
            assert complete
            db.executescript(flags)
            assert list(db.execute('SELECT KEYWORD,VALUE FROM SETTINGSDATA ORDER BY KEYWORD')) == [
                ('device_provisioned', '1'), ('other', 'unchanged')]
            assert list(db.execute('SELECT KEYWORD,VALUE FROM USER_SETTINGSDATA_SECURE_100')) == [
                ('user_setup_complete', '1')]
        except sqlite3.OperationalError:
            assert not complete
            db.rollback()
            assert before == list(db.execute('SELECT * FROM SETTINGSDATA'))
        db.close()
print('Six setup database tests passed')

bundle = 'com.huawei.hmos.hwstartupguide'
for uid in (100, 101):
    db = sqlite3.connect(':memory:')
    db.execute('CREATE TABLE installed_bundle(KEY TEXT PRIMARY KEY, VALUE TEXT)')
    record = {'baseApplicationInfo': {'enabled': True}, 'innerBundleUserInfos': {
        bundle + '_100': {'bundleUserInfo': {'userId': uid, 'enabled': True}},
        bundle + '_101': {'bundleUserInfo': {'userId': 101, 'enabled': True}}}}
    for key in (bundle, 'other'):
        db.execute('INSERT INTO installed_bundle VALUES (?,?)', (key, json.dumps(record)))
    for old, new in [('true', 'false'), ('true', 'false'), ('false', 'true')]:
        db.executescript(switch.replace('$field', field).replace('$before', old).replace('$after', new))
        for key, value in db.execute('SELECT KEY, VALUE FROM installed_bundle'):
            expected = json.loads(json.dumps(record))
            if uid == 100 and key == bundle:
                expected['innerBundleUserInfos'][bundle + '_100']['bundleUserInfo']['enabled'] = new == 'true'
            assert json.loads(value) == expected
    db.close()
print('Setup guide user scope, repeat and restore passed')
