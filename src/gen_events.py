# Builds Single Race events into GameChanger 411487 (CHALLENGEINSTANCES.BNDL).
# New data is appended between the last record and the import table; existing records are not touched,
# except the root list, which is re-pointed to a new, longer copy (sorted by event id).
import struct, sys
sys.path.insert(0, __file__.rsplit("\\", 1)[0].rsplit("/", 1)[0] or ".")
from bndw import Bundle
from gs import load_defs

DEF_ID = 224082
MODES = {'Race': 256655, 'HP': 675150}
EV_HASH = 0x885312E1

F_MODE, F_RACERS, F_OPP, F_COPS, F_CARS, F_INTRO = 0x58BEB7AF, 0xD3F44163, 0x76A943AB, 0x088E607C, 0xABEA5997, 0xBA99EF81
F_COPCOUNT = 0x98647E19
F_LOCATIONS = 0x67DEA92A  # Location[]: [0] start (trigger + 8 grid ids), [1..] checkpoints  # AI cop count, always equals len(cops) in career events


class Inst:
    def __init__(self, bundle_bytes):
        self.b = Bundle(bundle_bytes)
        self.ent = self.b.find(411487)
        self.d = bytes(self.ent['data'])
        e = self.ent['e']
        self.imp_off, = struct.unpack_from('<I', e, 0x40)
        self.imp_cnt, = struct.unpack_from('<H', e, 0x48)
        assert self.imp_off + 16 * self.imp_cnt == len(self.d)
        self.imports = [struct.unpack_from('<IIII', self.d, self.imp_off + 16 * k) for k in range(self.imp_cnt)]
        self.imp_at = {off & 0x7FFFFFFF: (a, f) for a, f, off, z in self.imports}
        defs = load_defs_from_bytes(bundle_bytes)
        self.byhash = {v[0]: v for v in defs.values()}
        self.sizes = {h: max(fo + fs * fc for _, _, fc, fo, fs in v[2]) for h, v in self.byhash.items()}
        root_ptr, self.root_cnt = struct.unpack_from('<QI', self.d, 0x30)
        self.root_ptr = root_ptr
        self.events = {}
        for k in range(self.root_cnt):
            p, = struct.unpack_from('<Q', self.d, root_ptr + 8 * k)
            dp, h, i = struct.unpack_from('<QII', self.d, p + 0x10)
            assert h == EV_HASH and dp == p + 0x30
            self.events[i] = p
        self.new = bytearray()
        self.new_imports = []
        self.new_events = {}

    # ---- reading
    def field(self, h):
        for f in self.byhash[EV_HASH][2]:
            if f[0] == h:
                return f
        raise KeyError(hex(h))

    def inst_data(self, p):
        dp, h, i = struct.unpack_from('<QII', self.d, p + 0x10)
        return h, i, self.d[dp:dp + self.sizes[h]]

    def array(self, p_event, h):
        _, ft, _, fo, _ = self.field(h)
        ap, cnt, es = struct.unpack_from('<QII', self.d, p_event + 0x30 + fo)
        return [struct.unpack_from('<Q' if ft == 0x1008 else '<I', self.d, ap + es * k)[0] for k in range(cnt)]

    def scalar(self, p_event, h):
        """Raw scalar field value: float for types 1/9, byte for type 2, else u32."""
        _, ft, _, fo, _ = self.field(h)
        if ft == 2: return self.d[p_event + 0x30 + fo]
        if ft in (1, 9): return struct.unpack_from('<f', self.d, p_event + 0x30 + fo)[0]
        return struct.unpack_from('<I', self.d, p_event + 0x30 + fo)[0]

    # ---- writing (offsets are absolute in the final blob)
    def alloc(self, n):
        while len(self.new) % 16:
            self.new.append(0)
        off = self.imp_off + len(self.new)
        self.new += bytes(n)
        return off

    def w(self, off, fmt, *v):
        struct.pack_into(fmt, self.new, off - self.imp_off, *v)

    def wb(self, off, data):
        self.new[off - self.imp_off:off - self.imp_off + len(data)] = data

    def add_import(self, rid, flags, off):
        self.new_imports.append((rid, flags, 0x80000000 | off, 0))

    def new_instance(self, h, iid, data, sub_flags):
        P = self.alloc(0x30 + len(data))
        self.add_import(DEF_ID, sub_flags, P)          # first qword: the schema
        self.w(P + 0x10, '<QII', P + 0x30, h, iid)
        self.wb(P + 0x30, data)
        return P

    def clone_sub(self, p_sub, patch=None):
        h, i, data = self.inst_data(p_sub)
        flags = self.imp_at[p_sub][1]
        data = bytearray(data)
        if patch:
            patch(data)
        return self.new_instance(h, i, bytes(data), flags)

    def ptr_array(self, ptrs):
        off = self.alloc(max(8 * len(ptrs), 8))
        for k, p in enumerate(ptrs):
            self.w(off + 8 * k, '<Q', p)
        return off

    def u32_array(self, vals):
        off = self.alloc(max(4 * len(vals), 4))
        for k, v in enumerate(vals):
            self.w(off + 4 * k, '<I', v)
        return off

    # ---- the generator
    def make_event(self, new_id, route_id, mode, racers, cops, intro, overrides=None, grid_order=None):
        src = self.events[route_id]
        h, _, data = self.inst_data(src)
        data = bytearray(data)
        P = self.alloc(0x30 + len(data))
        self.add_import(DEF_ID, self.imp_at[src][1], P)
        self.w(P + 0x10, '<QII', P + 0x30, EV_HASH, new_id)
        D = P + 0x30
        for fh, ft, fc, fo, fs in self.byhash[EV_HASH][2]:
            if ft == 6:  # import reference
                rid, flags = self.imp_at[src + 0x30 + fo]
                if fh == F_MODE:
                    rid = MODES[mode]
                self.add_import(rid, flags, D + fo)
            elif ft == 0x1008:
                if fh in (F_OPP, F_COPS):
                    subs = racers if fh == F_OPP else cops
                elif fh == F_LOCATIONS and grid_order:
                    # Location[0] = start: 8 grid position ids at +4..+0x24; competitor i takes grid slot i
                    def reorder(b):
                        ids = struct.unpack_from('<8I', b, 4)
                        struct.pack_into('<8I', b, 4, *[ids[k] for k in grid_order])
                    locs = self.array(src, fh)
                    subs = [self.clone_sub(locs[0], reorder)] + [self.clone_sub(p) for p in locs[1:]]
                else:
                    subs = [self.clone_sub(p) for p in self.array(src, fh)]
                ap = self.ptr_array(subs)
                es = struct.unpack_from('<I', data, fo + 12)[0] or 8
                struct.pack_into('<QII', data, fo, ap, len(subs), es)
            elif ft == 0x1007:
                vals = [] if fh == F_CARS else self.array(src, fh)
                ap = self.u32_array(vals)
                es = struct.unpack_from('<I', data, fo + 12)[0] or 4
                struct.pack_into('<QII', data, fo, ap, len(vals), es)
        struct.pack_into('<I', data, self.field(F_RACERS)[3], len(racers))
        struct.pack_into('<I', data, self.field(F_COPCOUNT)[3], len(cops))
        struct.pack_into('<I', data, self.field(F_INTRO)[3], intro)
        for fh, v in (overrides or {}).items():  # scalar fields: byte (type 2), float (types 1/9 given as float) or u32
            _, ft, _, fo, _ = self.field(fh)
            if ft == 2: data[fo] = v
            elif isinstance(v, float): struct.pack_into('<f', data, fo, v)
            else: struct.pack_into('<I', data, fo, v)
        self.wb(D, bytes(data))
        self.new_events[new_id] = P
        return P

    def opponent(self, template_p, vehicle=None, pct=None, trig=None, f2a48=None, flags=None):
        def patch(b):
            if vehicle is not None: struct.pack_into('<I', b, 0x14, vehicle)
            if pct is not None: struct.pack_into('<f', b, 0x04, pct)
            if trig is not None: struct.pack_into('<I', b, 0x08, trig)
            if f2a48 is not None: struct.pack_into('<I', b, 0x0C, f2a48)
            if flags is not None: b[0x18], b[0x19] = flags
        return self.clone_sub(template_p, patch)

    def finish(self):
        # new root list: old + new events, sorted by id
        allev = sorted(list(self.events.items()) + list(self.new_events.items()))
        rp = self.ptr_array([p for _, p in allev])
        root = bytearray(self.d[:self.imp_off])
        struct.pack_into('<QI', root, 0x30, rp, len(allev))
        while len(self.new) % 16:
            self.new.append(0)
        imps = bytearray()
        for t in list(self.imports) + self.new_imports:
            imps += struct.pack('<IIII', *t)
        blob = bytes(root) + bytes(self.new) + bytes(imps)
        e = self.ent['e']
        struct.pack_into('<I', e, 0x40, self.imp_off + len(self.new))
        struct.pack_into('<H', e, 0x48, len(self.imports) + len(self.new_imports))
        self.ent['data'] = bytearray(blob)
        return self.b.build()


def load_defs_from_bytes(raw):
    import tempfile, os
    with tempfile.NamedTemporaryFile(delete=False, suffix='.bndl') as t:
        t.write(raw)
        name = t.name
    try:
        return load_defs(name)
    finally:
        os.unlink(name)
