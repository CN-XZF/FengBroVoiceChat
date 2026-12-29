import csv,statistics
for version in ('R7','R8'):
 data=list(csv.DictReader(open(version+'.csv')))
 for c in ('0','125','350','800'):
  r=[d for d in data if d['churn_ms']==c and int(d['delay_ms'])>=0]
  print(version,c,'ms, mean residual %',round(statistics.mean(float(d['residual_percent']) for d in r),4),'wrong',sum(int(d['false_attenuations']) for d in r))
 print('independent wrong frames:',sum(int(d['false_attenuations']) for d in data if int(d['delay_ms'])<0))
