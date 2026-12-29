from pathlib import Path
from PySide6.QtSql import QSqlDatabase,QSqlQuery
from PySide6.QtCore import QCoreApplication
import re,sqlite3,tempfile,hashlib
app=QCoreApplication([])
source=Path('mumble/src/mumble/MumbleImport.h').read_text()
source=re.sub(r'QStringLiteral\(\s*','QStringLiteral(',source)
sqls=[''.join(re.findall('"([^"]*)"',s)) for s in re.findall(r'QStringLiteral\(((?:"(?:[^"]*)"\s*)+)\)',source.replace("QStringLiteral(\n","QStringLiteral(")) if s.startswith(('"SELECT ','"INSERT OR IGNORE'))]
assert len(sqls)==6,sqls
def query(db,sql,params=[]):
 q=QSqlQuery(db)
 assert q.prepare(sql),q.lastError().text()
 for i,p in enumerate(params):q.bindValue(i,p)
 assert q.exec(),q.lastError().text()
 return q
with tempfile.TemporaryDirectory() as tmp:
 src,dst,backup=[tmp+'/'+f+'.sqlite' for f in ('source','dest','snapshot')]
 schema="""create table servers(name text,hostname text,port int,username text,password text); create table friends(name text unique,hash text unique); create table tokens(digest blob,token text);"""
 for name in (src,dst):
  c=sqlite3.connect(name);c.executescript(schema)
  if name==src:c.executescript("""insert into servers values('A','host',64738,'小明','not-imported'); insert into friends values('friend','hash1');insert into friends values('duplicate','hash2');insert into tokens values(x'ff01','sample');""")
  else:c.execute("insert into friends values('local','hash2')")
  c.commit();c.close()
 digest=hashlib.sha256(Path(src).read_bytes()).hexdigest()
 a,b=(QSqlDatabase.addDatabase('QSQLITE',n) for n in ('a','b'))
 a.setConnectOptions('QSQLITE_OPEN_READONLY');a.setDatabaseName(src);b.setDatabaseName(dst)
 assert a.open() and b.open()
 query(b,'VACUUM INTO ?',[backup])
 assert sqlite3.connect(backup).execute("select name from friends").fetchone()[0]=='local'
 for expected in [3,0]:
  assert b.transaction()
  changes=0
  for select,insert in zip(sqls[::2],sqls[1::2]):
   rows=query(a,select)
   while rows.next():
    args=[rows.value(i) for i in range(rows.record().count())]
    changes+=query(b,insert,args).numRowsAffected()
  assert b.commit()
  assert changes==expected,changes
 assert b.transaction()
 query(b,sqls[3],['test','rollback'])
 try:query(b,'INSERT INTO badtable VALUES(1)')
 except AssertionError: assert b.rollback()
 c=sqlite3.connect(dst)
 assert c.execute("select password from servers").fetchall()==[('',)]
 assert c.execute("select count(*) from friends").fetchone()==(2,)
 assert c.execute("select token from tokens").fetchall()==[('sample',)]
 assert digest==hashlib.sha256(Path(src).read_bytes()).hexdigest()
 print('Qt SQLite OK: source read-only, backup, merge, duplicate skip, password exclusion and rollback')
