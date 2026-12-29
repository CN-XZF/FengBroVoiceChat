import numpy as np,sys
from scipy.io.wavfile import write
r=48000
a,b=[np.fromfile(t,'<f4').astype(float) for t in sorted(__import__('glob').glob('*.f32'))[::int(sys.argv[1])]]
write('ref.wav',r,np.clip(a[r:4*r]*32768,-32767,32767).astype('<i2'))
x=a[4*r:14*r].copy();y=b[:10*r].copy();x[2*r:5*r]=0;y[:2*r]=0
x=x/x[5*r:].std()*3000;y=y/y[5*r:].std()*1450
y=y+0.4*np.roll(y,658)+0.25*np.roll(y,1354)
np.savez('sources',x=x,y=y)
np.clip(x+y+np.random.default_rng(3).normal(0,35,10*r),-32767,32767).astype('int16').tofile('test.raw')
