"""sym.py BASE.. -- TEST..: words of a run's .bss dumps that no other base run has; base runs against the other base runs."""
import array,sys
S=0x466780-0x3C0780
def load(n):
    b=open(f'runs/{n}/state.bin','rb').read(); k=len(b)//(S+8); assert k*(S+8)==len(b)
    return [array.array('I',b[i*(S+8)+8:(i+1)*(S+8)]) for i in range(k)]
A=sys.argv[1:]; i=A.index('--'); B={n:load(n) for n in A[:i]}; T={n:load(n) for n in A[i+1:]}
def count(t,refs):
    c=0; w=set()
    for d in range(min(len(t),*(len(r) for r in refs))):
        for k,vals in enumerate(zip(t[d],*(r[d] for r in refs))):
            if vals[0] not in vals[1:]: c+=1; w.add(k)
    return len(w)
from itertools import combinations
for n in B: print('base',n,count(B[n],[B[m] for m in B if m!=n]))
for n in T: print('test',n,[count(T[n],[B[m] for m in B if m!=x]) for x in B])
