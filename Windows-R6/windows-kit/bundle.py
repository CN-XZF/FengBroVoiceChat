from pathlib import Path
import hashlib
import sys
import zipfile

base, source, stage = map(Path, sys.argv[1:])
files = {p.relative_to(base).as_posix(): p for p in base.rglob('*')
         if p.is_file() and p.suffix.lower() != '.exe'}
files['FengBroVoiceChat.exe'] = source / 'build/mumble.exe'
files['LICENSE.txt'] = source / 'LICENSE'
manifest = []
payload = stage / 'runtime.zip'
with zipfile.ZipFile(payload, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as z:
    for name, path in sorted(files.items()):
        digest = hashlib.sha256()
        with path.open('rb') as src, z.open(name, 'w') as dst:
            for chunk in iter(lambda: src.read(1024 * 1024), b''):
                digest.update(chunk)
                dst.write(chunk)
        manifest.append(digest.hexdigest().upper() + ' ' + name + '\n')
    data = ''.join(manifest).encode('utf-8')
    z.writestr('manifest.sha256', data)
with zipfile.ZipFile(payload) as z:
    if z.testzip() is not None:
        raise RuntimeError('Bundle failed CRC check')
(stage / 'version.txt').write_text(hashlib.sha256(data).hexdigest().upper()[:20])
print('files', len(files), 'size', payload.stat().st_size)
