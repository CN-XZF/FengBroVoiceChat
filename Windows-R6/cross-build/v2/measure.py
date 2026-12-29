import numpy as np
from scipy.signal import correlate
x=np.fromfile('test.raw','<i2').astype(float)
for j,b in enumerate([20,20,40,10,10],1):
 y=np.fromfile('out'+str(j),'<i2').astype(float)
 lag=correlate(y[:96000],x[:96000]).argmax()-95999
 print(j,lag,round(lag/48+2*b,2),round(y.std(),1))
