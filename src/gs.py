import sys,struct
sys.path.insert(0, __file__.rsplit('\\', 1)[0].rsplit('/', 1)[0] or '.')
from bnd import parse
def load_defs(path):
    b=parse(path); defs={}
    for r in b['res']:
        if r['type']!=0x12: continue
        d=r['blobs'][0]
        h,gid,off=struct.unpack_from('<III',d,0)
        name=d[0x14:off].split(b'\0')[0].decode('latin1',errors='replace')
        fields=[]
        o=off
        while o+20<=len(d):
            fh,ft,fc,fo,fs=struct.unpack_from('<5I',d,o)
            if fh==0 and ft==0: break
            fields.append((fh,ft,fc,fo,fs)); o+=20
        defs[(gid,r['name'][1].split('index=')[1].rstrip(')'))]=(h,name,fields,len(d),o)
    return defs
