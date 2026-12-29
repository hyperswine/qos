import re,sys,collections
K=['fetch','data','long','fmiss','dmiss','access','split','sleep']
def kv(l): return {k:int(v) for k,v in re.findall(r'(\w+)=(\d+)',l)}
tot=collections.Counter(); parts=collections.defaultdict(collections.Counter); roles=collections.defaultdict(collections.Counter)
names={}; pend=None; n=0
for l in open(sys.argv[1],errors='replace'):
    l=l.strip()
    if l.startswith('st where all'): d=kv(l); tot.update(d); n+=1
    elif l.startswith('st part='):
        d=kv(l); names[d['part']]=l.split()[2]; parts[d['part']].update({'clocks':d['clocks'],'instr':d['instr']})
    elif l.startswith('st where part='): d=kv(l); p=d.pop('part'); parts[p].update(d)
    elif l.startswith('st row='): pend=kv(l)
    elif l.startswith('st where row=') and pend:
        d=kv(l); d.pop('row')
        key='scheduler' if pend['row']==0 else 'graphics service' if pend['role']==3 else {1:'Main',2:'Clock',3:'Files'}.get(pend['pid'],'other kernel actors') if pend['pid'] else 'other kernel actors'
        roles[key].update(d); roles[key].update({'clocks':pend['clocks'],'instr':pend['instr']}); pend=None
def line(name,d):
    c,i=d['clocks'],d['instr']
    if not i or not c: return
    core=c-d['fetch']-d['data']-d['long']-d['sleep']
    fw=d['fetch']-i-d['split']; dw=d['data']-2*d['access']
    print(f"{name:20s} {c/72000:9.1f} ms  cpi {c/i:5.2f} | machine {core/i:4.2f} fetch {d['fetch']/i:4.2f} data {d['data']/i:4.2f} long {d['long']/i:4.2f} | "
          + (f"br/1k {1000*d['branch']/i:5.1f} taken {100*d['taken']/max(1,d['branch']):4.1f}% jal/1k {1000*d['jump']/i:5.1f} jalr/1k {1000*d['indirect']/i:5.1f} redirect/1k {1000*(d['taken']+d['jump']+d['indirect'])/i:5.1f} | " if d['branch'] else "") +
          (f"fill-wait-for-SDRAM clk/fmiss {d['fwait']/max(1,d['fmiss']):5.1f} clk/dmiss {d['dwait']/max(1,d['dmiss']):5.1f} | writes/acc {d['writes']/max(1,d['access']):4.2f} clk/write {d['wclk']/max(1,d['writes']):5.2f} clk/read {(d['data']-d['wclk'])/max(1,d['access']-d['writes']):5.2f} | " if d['writes'] else "") +
          f"fetchwait {100*fw/c:4.1f}% datawait {100*dw/c:4.1f}% | fmiss/1k {1000*d['fmiss']/i:5.1f} dmiss/1k {1000*d['dmiss']/i:5.1f} acc/ins {d['access']/i:4.2f} split/ins {d['split']/i:5.3f} | clk/fmiss {fw/max(1,d['fmiss']):5.1f} clk/acc {d['data']/max(1,d['access']):4.2f} sleep {100*d['sleep']/c:4.1f}%")
print(n,'reports'); line('all',tot)
for k in sorted(roles,key=lambda k:-roles[k]['clocks']): line(k,roles[k])
for p in sorted(parts): line('paint '+names[p],parts[p])
