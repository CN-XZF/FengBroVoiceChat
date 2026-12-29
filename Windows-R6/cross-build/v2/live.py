import numpy as np
from scipy.signal import correlate
x=np.fromfile('test.raw','<i2').astype(float)[:480*270]
for i,expected in enumerate([85.25,117.25,105.25,40,40],1):
 y=np.fromfile('live'+str(i),'<i2').astype(float)
 lag=correlate(y,x).argmax()-len(x)+1
 print(i,lag,round(lag/48,3),'ms')
 assert abs(lag/48-expected)<1
