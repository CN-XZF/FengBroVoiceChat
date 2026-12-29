import pefile, pathlib
files={p.name.lower():p for p in pathlib.Path('dist').rglob('*') if p.suffix in ('.dll','.exe')}
exports={}
for n,p in files.items():
 pe=pefile.PE(str(p),fast_load=True,max_symbol_exports=50000);pe.parse_data_directories(directories=[0]);assert pe.FILE_HEADER.Machine==0x8664
 exports[n]={i.name for i in getattr(getattr(pe,'DIRECTORY_ENTRY_EXPORT',None),'symbols',[])}
for n,p in files.items():
 pe=pefile.PE(str(p),fast_load=True,max_symbol_exports=50000);pe.parse_data_directories(directories=[1])
 for dep in pe.DIRECTORY_ENTRY_IMPORT:
  k=dep.dll.decode().lower()
  if k in files:
   bad={i.name for i in dep.imports if i.name}-exports[k]
   if bad:print(n,k,len(bad),list(bad))
print(len(files))
