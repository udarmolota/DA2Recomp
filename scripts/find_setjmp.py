"""Find longjmp (calls RtlUnwind) and setjmp (the function right after it, stores f14.. into jmp_buf)."""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '.'))
from ppc import imports, callers, pdata, func_of, dis
imp = imports()
pd = pdata()
for c in callers(imp['RtlUnwind']):
    f = func_of(c, pd)
    print('RtlUnwind caller', hex(c), 'in func', f and (hex(f[0]), hex(f[1])))
    if f:
        nxt = [s for s, l in pd if s >= f[0] + f[1]][:1]
        print('  next pdata func', [hex(x) for x in nxt])
        if nxt:
            print(dis(nxt[0], 24))
