"""Generate the M2 diagnostic assets using only Python 3's standard library."""

import argparse
import copy
import json
import math
from pathlib import Path
import struct
import zlib


def png(width, height, pixels):
    def chunk(kind, payload):
        crc = zlib.crc32(kind + payload)
        return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", crc)

    deflate = bytearray()
    for row in range(height):
        deflate.append(0)  # PNG filter None
        for pixel in pixels[row * width:(row + 1) * width]:
            deflate.extend(pixel)
    # A single stored DEFLATE block keeps generation byte-identical across zlib versions.
    length = len(deflate)
    stream = (b'\x78\x01\x01' + struct.pack('<HH', length, length ^ 65535) + deflate
              + struct.pack('>I', zlib.adler32(deflate)))
    header = struct.pack('>2I5B', width, height, 8, 6, 0, 0, 0)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) + chunk(b'IDAT', stream) + chunk(b'IEND', b'')


def gray_jpeg():
    # One baseline 8x8 gray block, DC difference 0, only the EOB symbol.
    def segment(marker, payload):
        return bytes([255, marker]) + struct.pack('>H', len(payload) + 2) + payload

    lengths = bytes([1] + [0] * 15)
    quant = segment(219, bytes([0] + [1] * 64))
    frame = segment(192, struct.pack('>BHHBBBB', 8, 8, 8, 1, 1, 17, 0))
    huffman = segment(196, b'\0' + lengths + b'\0' + b'\x10' + lengths + b'\0')
    scan = segment(218, bytes([1, 1, 0, 0, 63, 0]))
    return b'\xff\xd8' + quant + frame + huffman + scan + b'\x3f\xff\xd9'


class Fixture:
    def __init__(self):
        self.data = bytearray(b'PBR0')  # all bufferViews have a nonzero byteOffset
        self.doc = {
            'asset': {'version': '2.0', 'generator': 'PBR-RenderLab deterministic fixtures'},
            'buffers': [], 'bufferViews': [], 'accessors': [], 'meshes': [], 'nodes': [],
            'scenes': [{'nodes': [0]}], 'scene': 0,
        }

    def view(self, data, **properties):
        self.data.extend(b'\0' * (-len(self.data) % 4))
        views = self.doc['bufferViews']
        views.append({'buffer': 0, 'byteOffset': len(self.data), 'byteLength': len(data), **properties})
        self.data.extend(data)
        return len(views) - 1

    def accessor(self, view, offset, component, count, shape, **properties):
        accessors = self.doc['accessors']
        accessors.append({'bufferView': view, 'byteOffset': offset, 'componentType': component,
                          'count': count, 'type': shape, **properties})
        return len(accessors) - 1

    def primitive(self, positions, normals, uvs, tangents, indices=None, index_format='H', material=0):
        # Four-byte prefix, interleaved float attributes and normalized uint16 UV.
        # Keep unused tangent bytes in no-TANGENT cases to exercise non-packed accessors.
        records = bytearray()
        for i, position in enumerate(positions):
            uv = uvs[i] if uvs else (0, 0)
            tangent = tangents[i] if tangents else (0, 0, 0, 0)
            records.extend(struct.pack('<I6f2H4f', 0x12345678, *position, *normals[i],
                                       *(round(x * 65535) for x in uv), *tangent))
        view = self.view(records, byteStride=48, target=34962)
        count = len(positions)
        attributes = {
            'POSITION': self.accessor(view, 4, 5126, count, 'VEC3',
                                      min=list(map(min, zip(*positions))), max=list(map(max, zip(*positions)))),
            'NORMAL': self.accessor(view, 16, 5126, count, 'VEC3'),
        }
        if uvs:
            attributes['TEXCOORD_0'] = self.accessor(view, 28, 5123, count, 'VEC2', normalized=True)
        if tangents:
            attributes['TANGENT'] = self.accessor(view, 32, 5126, count, 'VEC4')
        result = {'attributes': attributes, 'mode': 4}
        if material is not None:
            result['material'] = material
        if indices is not None:
            raw = struct.pack('<' + index_format * len(indices), *indices)
            iview = self.view(b'\0' * 4 + raw, target=34963)
            component = {'B': 5121, 'H': 5123, 'I': 5125}[index_format]
            result['indices'] = self.accessor(iview, 4, component, len(indices), 'SCALAR')
        return result

    def save(self, output, name, images=None, embed=False):
        images = images or []
        external = copy.deepcopy(self.doc)
        external['buffers'] = [{'byteLength': len(self.data), 'uri': name + '.bin'}]
        if images:
            external['images'] = [{'uri': file} for file, _, _ in images]
        for file, data, _ in images:
            (output / file).write_bytes(data)
        (output / (name + '.bin')).write_bytes(self.data)
        (output / (name + '.gltf')).write_bytes((json.dumps(external, indent=2) + '\n').encode('ascii'))
        if not embed:
            return
        self.doc['images'] = [{'bufferView': self.view(data), 'mimeType': mime}
                              for _, data, mime in images]
        self.doc['buffers'] = [{'byteLength': len(self.data)}]
        meta = json.dumps(self.doc, separators=(',', ':')).encode('ascii')
        meta += b' ' * (-len(meta) % 4)
        body = self.data + b'\0' * (-len(self.data) % 4)
        chunks = struct.pack('<I4s', len(meta), b'JSON') + meta + struct.pack('<I4s', len(body), b'BIN\0') + body
        (output / (name + '.glb')).write_bytes(struct.pack('<4sII', b'glTF', 2, 12 + len(chunks)) + chunks)


NEAREST = {'magFilter': 9728, 'minFilter': 9728, 'wrapS': 33071, 'wrapT': 33071}
TEX0 = {'index': 0}


def diagnostic(output):
    f = Fixture()
    p = []
    for left in (True, False):
        lo, hi = (-.9, -.1) if left else (.1, .9)
        pos = [(lo, -.6, 0), (hi, -.6, 0), (hi, .4, 0), (lo, .4, 0)]
        uv = [(0, 1), (1, 1), (1, 0), (0, 0)] if left else [(0, 0), (1, 0), (1, 1), (0, 1)]
        p.append(f.primitive(pos, [(0, 0, 1)] * 4, uv, [(1, 0, 0, -1 if left else 1)] * 4,
                             [0, 1, 2, 0, 2, 3], 'B' if left else 'H', int(not left)))
    f.doc['meshes'] = [{'name': 'Paired quads', 'primitives': p}]
    f.doc['nodes'] = [
        {'name': 'Root', 'translation': [.125, .2, 0], 'children': [1, 2]},
        {'name': 'Panels', 'translation': [-.125, -.1, 0], 'mesh': 0},
        {'name': 'Miniature', 'matrix': [.2, 0, 0, 0, 0, .2, 0, 0, 0, 0, .2, 0, -.125, .6, 0, 1], 'mesh': 0},
    ]
    f.doc['samplers'] = [NEAREST]
    f.doc['textures'] = [{'source': i, 'sampler': 0} for i in range(2)]
    f.doc['materials'] = [
        {'name': 'Data and color', 'pbrMetallicRoughness': {
            'baseColorTexture': TEX0, 'baseColorFactor': [1, .5, .25, .5],
            'metallicRoughnessTexture': TEX0, 'roughnessFactor': .25, 'metallicFactor': .5},
         'normalTexture': {'index': 1, 'scale': .5}, 'occlusionTexture': {'index': 0, 'strength': .5},
         'emissiveTexture': TEX0, 'emissiveFactor': [.5, 1, .25]},
        {'name': 'Factor and normal', 'pbrMetallicRoughness': {'baseColorFactor': [.25, .5, .75, 1]},
         'normalTexture': {'index': 1}},
    ]
    channels = png(2, 2, [(128, 64, 192, 128), (224, 32, 96, 160),
                           (32, 160, 64, 192), (64, 96, 224, 224)])
    normals = png(2, 2, [(128, 204, 230, 255), (128, 128, 255, 255)] + [(128, 204, 230, 255)] * 2)
    f.save(output, 'diagnostic', [('channels.png', channels, 'image/png'), ('normal.png', normals, 'image/png')], True)


def varying(output):
    f = Fixture()
    s = math.sqrt(.75)
    tri = f.primitive([(-.4, -1.6, 0), (.4, -1.6, 0), (0, 1.6, 0)],
                      [(s, 0, .5), (s, 0, .5), (0, 0, 1)], [(0, 1), (1, 1), (.5, 0)],
                      [(.5, 0, -s, -1), (.5, 0, -s, -1), (1, 0, 0, -1)], index_format='I')
    f.doc['meshes'] = [{'primitives': [tri]}]
    f.doc['nodes'] = [{'name': 'Nonuniform scale', 'scale': [2, .5, 1], 'mesh': 0}]
    f.doc['materials'] = [{'normalTexture': TEX0}]
    f.doc['textures'] = [{'source': 0}]
    diagonal = png(1, 1, [(204, 204, 196, 255)])
    f.save(output, 'varying', [('diagonal.png', diagonal, 'image/png')])


def seam(output):
    f = Fixture()
    pos = [(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0)]
    face = f.primitive(pos, [(0, 0, 1)] * 4, [(0, 0), (1, 0), (1, 1), (1, 0)], None,
                       [0, 1, 2, 0, 2, 3], 'I')
    plain = f.primitive(pos[:3], [(0, 0, 1)] * 3, None, None, material=None)
    f.doc['meshes'] = [{'primitives': [face, plain]}]
    f.doc['nodes'] = [{'mesh': 0, 'rotation': [0, 0, 1, 0]}]
    f.doc['textures'] = [{'source': 0}, {'source': 1}]
    f.doc['materials'] = [{'normalTexture': {'index': 0}, 'emissiveTexture': {'index': 1}}]
    normal = png(1, 1, [(128, 128, 255, 255)])
    f.save(output, 'seam', [('flat.png', normal, 'image/png'), ('gray.jpg', gray_jpeg(), 'image/jpeg')], True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path,
                        default=Path(__file__).resolve().parents[1] / 'assets/models/diagnostic')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    diagnostic(args.output)
    varying(args.output)
    seam(args.output)


if __name__ == '__main__':
    main()
