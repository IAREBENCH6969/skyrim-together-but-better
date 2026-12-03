import struct, zlib, sys, json, collections

def parse(path):
    data = open(path, 'rb').read()
    recs = []  # (type, formid, flags, subrecords dict list, cellctx)
    def walk(off, end, ctx):
        while off < end:
            typ = data[off:off+4].decode('latin1')
            size, = struct.unpack_from('<I', data, off+4)
            if typ == 'GRUP':
                label = data[off+8:off+12]
                gtype, = struct.unpack_from('<i', data, off+12)
                nctx = dict(ctx)
                if gtype in (6, 8, 9, 10):  # cell children
                    nctx['cell'] = struct.unpack_from('<I', label)[0]
                if gtype == 1:
                    nctx['world'] = struct.unpack_from('<I', label)[0]
                nctx['gtype'] = gtype
                walk(off+24, off+size, nctx)
                off += size
            else:
                flags, fid = struct.unpack_from('<II', data, off+8)
                body = data[off+24:off+24+size]
                if flags & 0x40000:
                    body = zlib.decompress(body[4:])
                subs = []
                p = 0
                big = None
                while p < len(body):
                    st = body[p:p+4].decode('latin1')
                    sl, = struct.unpack_from('<H', body, p+4)
                    if big is not None:
                        sl = big; big = None
                    sd = body[p+6:p+6+sl]
                    p += 6 + sl
                    if st == 'XXXX':
                        big, = struct.unpack_from('<I', sd); continue
                    subs.append((st, sd))
                recs.append(dict(type=typ, fid=fid, flags=flags, subs=subs, cell=ctx.get('cell'), world=ctx.get('world'), gtype=ctx.get('gtype')))
                off += 24 + size
    walk(0, len(data), {})
    return recs

def sub(r, name):
    for s, d in r['subs']:
        if s == name: return d
    return None

def zstr(d):
    return d.split(b'\0')[0].decode('latin1') if d else None
