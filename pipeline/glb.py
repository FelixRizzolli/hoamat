"""A small glTF binary writer: one primitive per material, up to four UV channels."""
import collections, json, os, struct
import numpy as np


def empty():
    return dict(pos=[], nor=[], uv=[], idx=[], count=0)


class Mesh:
    DIGITS = 3        # corners closer than this many decimals of a metre are shared
    MIN_AREA = 1e-6   # smaller triangles are dropped (twice the area, m2)

    def __init__(self):
        self.parts = collections.defaultdict(empty)

    def add(self, material, pos, nor, uv, tri):
        """pos, nor: n x 3; uv: list of n x 2 arrays; tri: m x 3 indices. Front faces follow the normals."""
        p = self.parts[material]
        pos, nor, tri = np.asarray(pos, float), np.asarray(nor, float), np.asarray(tri, int).reshape(-1, 3)
        if not len(tri):
            return
        face = np.cross(pos[tri[:, 1]] - pos[tri[:, 0]], pos[tri[:, 2]] - pos[tri[:, 0]])
        back = np.einsum('ij,ij->i', face, nor[tri].sum(1)) < 0
        tri = np.where(back[:, None], tri[:, ::-1], tri)
        keep = np.linalg.norm(face, axis=1) > self.MIN_AREA
        uv = [np.asarray(u, float) for u in uv] + [np.zeros((len(pos), 2))] * (4 - len(uv))
        p['pos'].append(pos)
        p['nor'].append(nor)
        p['uv'].append(uv)
        p['idx'].append(tri[keep] + p['count'])
        p['count'] += len(pos)

    def save(self, path):
        blob, views, acc, prims, mats = bytearray(), [], [], [], []

        def put(a, target, kind, comp):
            raw = a.tobytes()
            views.append(dict(buffer=0, byteOffset=len(blob), byteLength=len(raw), target=target))
            blob.extend(raw + b'\0' * (-len(raw) % 4))
            o = dict(bufferView=len(views) - 1, componentType=comp, count=len(a), type=kind)
            if kind == 'VEC3':
                o.update(min=a.min(0).tolist(), max=a.max(0).tolist())
            acc.append(o)
            return len(acc) - 1
        f = lambda parts: np.concatenate(parts).astype('<f4')
        for name, p in sorted(self.parts.items()):
            # neighbouring quads share their corners
            data = np.column_stack([f(p['pos']), f(p['nor']), *(f([u[k] for u in p['uv']]) for k in range(4))])
            _, first, same = np.unique(np.round(data, self.DIGITS), axis=0, return_index=True, return_inverse=True)
            data = data[first]
            attr = dict(POSITION=put(data[:, :3].copy(), 34962, 'VEC3', 5126),
                        NORMAL=put(data[:, 3:6].copy(), 34962, 'VEC3', 5126))
            for k in range(4):
                attr[f'TEXCOORD_{k}'] = put(data[:, 6 + 2 * k:8 + 2 * k].copy(), 34962, 'VEC2', 5126)
            tri = same.ravel()[np.concatenate(p['idx'])]
            i = put(tri.ravel().astype('<u4'), 34963, 'SCALAR', 5125)
            prims.append(dict(attributes=attr, indices=i, material=len(mats)))
            mats.append(dict(name=name))
        name = os.path.splitext(os.path.basename(path))[0]
        doc = json.dumps(dict(asset=dict(version='2.0'), scene=0, scenes=[dict(nodes=[0])],
                              nodes=[dict(mesh=0, name=name)], meshes=[dict(name=name, primitives=prims)],
                              materials=mats, accessors=acc, bufferViews=views,
                              buffers=[dict(byteLength=len(blob))])).encode()
        doc += b' ' * (-len(doc) % 4)
        with open(path, 'wb') as out:
            out.write(struct.pack('<4sII', b'glTF', 2, 28 + len(doc) + len(blob)))
            out.write(struct.pack('<I4s', len(doc), b'JSON') + doc)
            out.write(struct.pack('<I4s', len(blob), b'BIN\0') + bytes(blob))
