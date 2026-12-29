import numpy as np
from scipy.signal import correlate
x=np.fromfile('test.raw','<i2').astype(float)[:480*270]
for i,expected in enumerate([75.25,107.25,95.25,30,30],1):
 y=np.fromfile('live'+str(i),'<i2').astype(float)
 lag=correlate(y,x).argmax()-len(x)+1
 print(i,lag,round(lag/48,3),'ms')
 assert min(abs(lag/48-expected),abs(lag/48-expected-10))<1
