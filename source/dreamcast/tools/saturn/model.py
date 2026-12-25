"""Parser for the Saturn models' own section: Sega SGL structures, big-endian.

    header   count, 1, root OBJECT, TEXTURE table, then `count` XPDATA pointers
    XPDATA   point table, point count, polygon table, polygon count,
             attribute table, vertex normal table
    POINT    3 x FIXED (16.16)
    POLYGON  normal (3 x FIXED), four vertex indices (16-bit)
    ATTR     flag, sort, texture number, atrb, colour number, gouraud, dir
    OBJECT   XPDATA, id, position, angle, scale, child, sibling
    TEXTURE  width, height, address / 8, size word; ends with 0xFFFF....
"""
import struct



class Part:
    pass


def fixed(v):
    return v / 65536.0


def parse(mesh):
    count, one, root, textable = struct.unpack_from('>4I', mesh, 0)
    parts = []
    for i in range(count):
        at = struct.unpack_from('>I', mesh, 16 + i * 4)[0]
        pn, npn, pl, npl, attr, vn = struct.unpack_from('>6I', mesh, at)
        p = Part()
        p.address = at
        p.points = [struct.unpack_from('>3i', mesh, pn + k * 12) for k in range(npn)]
        p.polygons = []
        for k in range(npl):
            normal = struct.unpack_from('>3i', mesh, pl + k * 20)
            verts = struct.unpack_from('>4H', mesh, pl + k * 20 + 12)
            flag, sort, texno, atrb, colno, gstb, direction = struct.unpack_from('>BBHHHHH', mesh, attr + k * 12)
            p.polygons.append(dict(normal=normal, verts=verts, flag=flag, sort=sort, texno=texno,
                                   atrb=atrb, colno=colno, gstb=gstb, dir=direction))
        p.normals = [struct.unpack_from('>3i', mesh, vn + k * 12) for k in range(npn)] if vn else []
        parts.append(p)
    textures = []
    at = textable
    while at + 8 <= len(mesh):
        w, h, adr, size = struct.unpack_from('>4H', mesh, at)
        if w == 0xFFFF:
            break
        textures.append((w, h, adr * 8))
        at += 8
    # the OBJECT list: 48 bytes each
    objects = {}

    def walk(at, parent):
        while at:
            pat, ident, pad = struct.unpack_from('>IHH', mesh, at)
            pos = struct.unpack_from('>3i', mesh, at + 8)
            ang = struct.unpack_from('>3h', mesh, at + 20)
            scl = struct.unpack_from('>3i', mesh, at + 28)
            child, sibling = struct.unpack_from('>2I', mesh, at + 40)
            objects[at] = dict(pat=pat, id=ident, pos=pos, ang=ang, scl=scl, parent=parent, child=child, sibling=sibling)
            if child:
                walk(child, at)
            at = sibling

    walk(root, 0)
    return parts, textures, objects
