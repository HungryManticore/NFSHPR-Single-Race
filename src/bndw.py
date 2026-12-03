# Minimal writer for uncompressed bnd2 v3 bundles (flags 0x8): one data block + debug string table.
import struct
class Bundle:
    def __init__(self,raw):
        self.raw=raw
        assert raw[:4]==b'bnd2'
        self.ver,self.plat,self.dbg,self.cnt,self.eoff=struct.unpack_from('<IIIII',raw,4)
        self.offs=list(struct.unpack_from('<4I',raw,0x18)); self.flags=struct.unpack_from('<I',raw,0x28)[0]
        assert self.flags==0x8 and self.offs[1]==self.offs[2]==self.offs[3]==self.dbg
        self.ents=[]
        for i in range(self.cnt):
            b=self.eoff+i*0x50
            e=bytearray(raw[b:b+0x50]); us=struct.unpack_from('<I',e,0x10)[0]; do=struct.unpack_from('<I',e,0x30)[0]
            size=us&0x0fffffff
            self.ents.append({'e':e,'data':bytearray(raw[self.offs[0]+do:self.offs[0]+do+size]),'do':do})
        self.data_end=max(x['do']+len(x['data']) for x in self.ents)
        self.tail=raw[self.dbg:]
    def find(self,rid32):
        for x in self.ents:
            if struct.unpack_from('<Q',x['e'],0)[0]&0xffffffff==rid32 and struct.unpack_from('<Q',x['e'],0)[0]>>56==1: return x
    def build(self):
        order=sorted(self.ents,key=lambda x:x['do'])
        blk=bytearray(); 
        for x in order:
            al=1<<((struct.unpack_from('<I',x['e'],0x10)[0])>>28)
            while len(blk)%al: blk.append(0)
            x['newdo']=len(blk); blk+=x['data']
            n=len(x['data'])
            struct.pack_into('<I',x['e'],0x10,(struct.unpack_from('<I',x['e'],0x10)[0]&0xf0000000)|n)
            struct.pack_into('<I',x['e'],0x20,n)
            struct.pack_into('<I',x['e'],0x30,x['newdo'])
        pad_after=self.dbg-(self.offs[0]+self.data_end)
        out=bytearray(self.raw[:self.offs[0]])
        for i,x in enumerate(self.ents): out[self.eoff+i*0x50:self.eoff+i*0x50+0x50]=x['e']
        out+=blk
        # keep the original alignment of the debug table (0x80)
        while len(out)%0x80: out.append(0)
        if len(blk)==self.data_end: out=out[:self.offs[0]+len(blk)]+bytes(pad_after)
        dbg=len(out)
        struct.pack_into('<I',out,0x0c,dbg)
        for k in (1,2,3): struct.pack_into('<I',out,0x18+4*k,dbg)
        out+=self.tail
        return bytes(out)
