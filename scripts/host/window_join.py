import csv,re,sys,bisect
d=sys.argv[1]
rows=[[int(x) for x in r] for r in list(csv.reader(open(d+'/loop.csv')))[1:]]
ev=[]
for l in open(d+'/events.log',errors='replace'):
    m=re.match(r't=(\d+) .*event=(\w+)(.*)',l)
    if m: ev.append((int(m.group(1)),m.group(2),m.group(3)))
wt=[e[0] for e in ev if e[1]=='window']
wl=[int(re.search(r'late_us=(\d+)',e[2]).group(1)) for e in ev if e[1]=='window']
late=[r for r in rows if r[6] or r[4]>9_000_000]
print('releases',len(rows),'late/missed',len(late))
# cluster misses
cl=[]
for r in late:
    if cl and r[1]-cl[-1][-1][1]<50_000_000: cl[-1].append(r)
    else: cl.append([r])
print('clusters',len(cl))
gaps=[(wt[i+1]-wt[i],wt[i]) for i in range(len(wt)-1)]
for c in cl[:25]:
    t0=c[0][1]; t1=c[-1][3]
    i=bisect.bisect_left(wt,t0-30_000_000); j=bisect.bisect_right(wt,t1+30_000_000)
    mx=max(wl[i:j]) if j>i else -1
    g=max((wt[k+1]-wt[k] for k in range(max(i-1,0),min(j,len(wt)-1))),default=0)
    print('t=%.3fs n=%d maxdelay=%.1fms  budgetd window late max %s us, longest gap between window events %.1f ms'%(t0/1e9,len(c),max(r[4] for r in c)/1e6,mx,g/1e6))
big=sorted(gaps,reverse=True)[:5]
print('largest gaps between budgetd window events (ms):',[round(g[0]/1e6,1) for g in big])
ex=[e for e in ev if e[1]=='exhausted']
ov=[int(re.search(r'overshoot_us=(\d+)',e[2]).group(1)) for e in ex]
rc=[int(re.search(r'reaction_us=(\d+)',e[2]).group(1)) for e in ex]
ov.sort(); rc.sort()
print('exhausted',len(ex),'overshoot us p50/p99/max',ov[len(ov)//2],ov[int(len(ov)*.99)],ov[-1],'reaction us p50/p99/max',rc[len(rc)//2],rc[int(len(rc)*.99)],rc[-1])
