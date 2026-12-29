from pathlib import Path
import numpy as np
for i,delay in enumerate([30,30,70,10,10],1):
 ref=np.fromfile(f'old{i}.raw','<i2').reshape(-1,480)
 for v in ('before','after'):
  x=np.fromfile(f'{v}{i}','<i2').reshape(-1,480)
  assert len(x)==270
  off=delay//10
  a=x[off:]
  normal=(a==ref[:len(a)]).all(axis=1)
  grace=(a==np.vstack((np.zeros((1,480)),ref[:len(a)-1]))).all(axis=1)
  # One possible transition to the longer buffer; fit its position to the PCM.
  hits=np.cumsum(np.r_[0,normal])+np.cumsum(np.r_[0,grace[::-1]])[::-1]
  k=0 if v=='before' else np.flatnonzero(hits==hits.max())[-1]
  diff=~np.r_[normal[:k],grace[k:]]
  print(i,v,'zero frames vs reference',np.count_nonzero(diff & ~np.any(a,axis=1)),'other differences',np.count_nonzero(diff & np.any(a,axis=1)), 'of',len(a),'fast frames',k)
