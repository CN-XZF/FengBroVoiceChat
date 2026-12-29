from pathlib import Path as P
import tarfile,subprocess as sp,json,pefile,concurrent.futures as cf,sys,shutil
if not P('map.json').exists():
 db={}
 with tarfile.open(fileobj=sp.Popen(['zstd','-dc','files.db'],stdout=sp.PIPE).stdout,mode='r|') as tf:
  for f in tf:
   if f.name.endswith('/files'):
    for x in tf.extractfile(f).read().decode().splitlines():
     if x.lower().startswith('ucrt64/bin/') and x.lower().endswith('.dll'):db[x.split('/')[-1].lower()]=f.name.split('/')[0]+'-any.pkg.tar.zst'
 P('map.json').write_text(json.dumps(db))
db=json.loads(P('map.json').read_text())
def get(n):
 print('fetch',n,flush=True)
 sp.run('curl -fsSL https://repo.msys2.org/mingw/ucrt64/'+n+' |tar --zstd -xf - --wildcards "ucrt64/bin/*.dll"',shell=True)
def deps(f):
 a=pefile.PE(str(f),fast_load=True)
 a.parse_data_directories(directories=[1])
 return {i.dll.decode().lower() for i in getattr(a,'DIRECTORY_ENTRY_IMPORT',[]) if i.dll.lower() not in (b'opengl32.dll',b'd3d9.dll',b'd3d11.dll',b'dxgi.dll') and not i.dll.lower().startswith(b'api-ms-')}
plugins=P('ucrt64/share/qt6/plugins')
pl=[plugins/x for x in ['platforms/qwindows.dll','imageformats/qsvg.dll','iconengines/qsvgicon.dll','imageformats/qjpeg.dll','sqldrivers/qsqlite.dll','tls/qopensslbackend.dll','tls/qschannelbackend.dll','styles/qmodernwindowsstyle.dll','networkinformation/qnetworklistmanager.dll']]
pl=[f for f in pl if f.exists()]
root=P('ucrt64/bin')
exe=P('gb/mumble.exe')
init=pl+list(root.glob('lib*-3-x64.dll'))+([exe] if exe.exists() else [f for f in root.glob('*.dll') if f.stem.lower().startswith(('qt6core','qt6widgets','qt6network','qt6sql','qt6xml','libpocozip','libprotobuf','libspeexdsp','libopus-','libsndfile','libssl','libcrypto','libboost_thread','libspdlog'))])
seen=set();todo=set(init);got=set();missing=set()
while todo:
 seen.update(todo);want=set.union(*(deps(f) for f in todo))
 files={f.name.lower():f for f in root.glob('*.dll')}
 fetch={db[n] for n in want if n not in files and n in db}-got
 if fetch:
  with cf.ThreadPoolExecutor(4) as e:list(e.map(get,fetch))
  got.update(fetch)
 files={f.name.lower():f for f in root.glob('*.dll')}
 missing.update(want-files.keys())
 todo={files[n] for n in want if n in files}-seen
print('total',len(seen),'system?',sorted(missing))
if exe.exists():
 for f in seen:
  dst=P('dist')/(f.relative_to(plugins) if f in pl else f.name)
  dst.parent.mkdir(exist_ok=True,parents=True)
  shutil.copy(f,dst)
