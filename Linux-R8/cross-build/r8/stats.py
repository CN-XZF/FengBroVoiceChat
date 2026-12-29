import statistics,csv
data=list(csv.DictReader(open('results.csv')))
for g in ('8','12','16','all'):
 rows=[r for r in data if r['gap']==g or g=='all']
 print(g,*(round(statistics.mean(float(r[k]) for r in rows),4) for k in list(rows[0])[5:]))
