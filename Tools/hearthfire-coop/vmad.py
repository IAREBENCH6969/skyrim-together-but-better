import struct
def wstr(d, p):
    n, = struct.unpack_from('<H', d, p); return d[p+2:p+2+n].decode('latin1'), p+2+n
def val(d, p, t, fmt):
    if t == 1:
        if fmt == 1: fid, al = struct.unpack_from('<Ih', d, p)
        else: _, al, fid = struct.unpack_from('<HhI', d, p)
        return ('obj', fid, al), p+8
    if t == 2: return wstr(d, p)
    if t == 3: return struct.unpack_from('<i', d, p)[0], p+4
    if t == 4: return struct.unpack_from('<f', d, p)[0], p+4
    if t == 5: return bool(d[p]), p+1
    if t in (11,12,13,14,15):
        n, = struct.unpack_from('<I', d, p); p += 4; out = []
        for i in range(n):
            v, p = val(d, p, t-10, fmt); out.append(v)
        return out, p
    raise ValueError(t)
def scripts(d):
    ver, fmt, cnt = struct.unpack_from('<hhH', d, 0); p = 6; out = []
    for i in range(cnt):
        name, p = wstr(d, p)
        if ver >= 4: p += 1
        pc, = struct.unpack_from('<H', d, p); p += 2
        props = {}
        for j in range(pc):
            pn, p = wstr(d, p); t = d[p]; p += 1
            if ver >= 4: p += 1
            v, p = val(d, p, t, fmt); props[pn] = v
        out.append((name, props))
    return out
