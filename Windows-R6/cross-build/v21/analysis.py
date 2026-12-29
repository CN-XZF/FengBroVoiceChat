from pathlib import Path
import hashlib, statistics
data=[l.split() for l in Path('pairs').read_text().splitlines()]
for i in range(1,6):
 a=Path(f'old{i}.raw').read_bytes()
 assert len(a)==960000 and a==Path(f'new{i}.raw').read_bytes()
 print(i,'PCM16 identical, SHA-256',hashlib.sha256(a).hexdigest())
 for version in ('old','new'):
  rows=[list(map(float,x[2:])) for x in data if x[0]==version and x[1]==str(i)]
  assert len(rows)==3
  print(version,'median CPU ms / 10s, RSS and peak MiB, p99 ms, total late blocks:',*[statistics.median(x) for x in list(zip(*rows))[:4]],sum(row[4] for row in rows))
