# static pass over one CPS2 game's code: per routine, animations started, attack rows set, sounds asked for
import pickle,re,sys,json,struct,bisect,collections
cfg=json.loads(sys.argv[1])
ins=pickle.load(open(cfg['ins'],'rb'))
ks=sorted(ins)
ANIM=set(int(x,16) for x in cfg['anim']); SND=set(int(x,16) for x in cfg['snd'])
ROWO=cfg['rowo']
PROG=open(cfg['prog'],'rb').read() if 'prog' in cfg else b''
IDX={int(k,16):v for k,v in cfg.get('idx',{}).items()}; SNDREG=cfg.get('sndreg','d1')
starts=cfg['starts']  # list of [addr, [ids]]
sa=[s[0] for s in starts]
def owner(a):
    i=bisect.bisect_right(sa,a)-1
    return starts[i][1] if i>=0 else []
imm=re.compile(r'^#\$([0-9a-f]+), (d[0-7])$')
res=collections.defaultdict(lambda:{'anims':[],'rows':[],'snds':[]})
seg=None; regs={}
lo,hi=cfg['lo'],cfg['hi']
out=[]
def flush():
    if seg and seg['anims'] and (seg['rows'] or seg['snds']): out.append(seg)
for a in ks:
    if a<lo or a>=hi: continue
    s,m,o=ins[a]
    if seg is None: seg={'start':a,'anims':[],'rows':[],'snds':[]}; regs={}
    mm=imm.match(o)
    if m in('moveq','move.w','move.l','move.b') and mm: regs[mm.group(2)]=int(mm.group(1),16)
    elif m.startswith('move') and o.endswith(', d0'): regs.pop('d0',None)
    elif m.startswith('move') and o.endswith(', d1'): regs.pop('d1',None)
    tgt=None
    t=re.match(r'^\$([0-9a-f]+)(\.l|\.w)?$',o)
    if t: tgt=int(t.group(1),16)
    if m in('jsr','jmp','bsr.w','bsr.b','bra.w','bra.b') and tgt in ANIM and 'd0' in regs and 'd1' in regs:
        seg['anims'].append((regs['d0']//2,regs['d1']//2))
    if m in('jsr','jmp','bsr.w','bsr.b','bra.w','bra.b') and tgt in SND and SNDREG in regs:
        seg['snds'].append(regs[SNDREG]&0xffff)
    if m in('jsr','jmp','bsr.w','bsr.b','bra.w','bra.b') and tgt in IDX and 'd0' in regs:
        tb,sz=IDX[tgt]; tb=int(tb,16); a2=tb+sz*regs['d0']
        if a2+sz<=len(PROG): seg['snds'].append(struct.unpack('>H',PROG[a2+sz-2:a2+sz])[0])
    r=re.match(r'^(#\$([0-9a-f]+)|(d[0-7])), \$%x\(a6\)$'%ROWO,o)
    if m=='move.b' and r:
        v=int(r.group(2),16) if r.group(2) else regs.get(r.group(3))
        if v is not None: seg['rows'].append(v&0xff)
    if m in('rts','rte','jmp'):
        seg['own']=owner(seg['start']); flush(); seg=None
links=[]
for sg in out:
    for ch in sg['own']:
        links.append({'ch':ch,'anims':sg['anims'],'rows':sorted(set(sg['rows'])),'snds':sg['snds'],'at':hex(sg['start'])})
json.dump(links,open(cfg['out'],'w'))
print(len(out),'routines;',sum(1 for l in links if l['rows']),'with rows;',sum(1 for l in links if l['snds']),'with sounds')
