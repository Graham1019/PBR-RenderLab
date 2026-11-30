"""Exercise the real CPU importer on temporary glTF variations and missing resources."""
import copy
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib


def suite(executable, source, temp):
    root = temp / '模型 files'
    shutil.copytree(source.parent, root)
    base = json.loads(source.read_text(encoding='utf-8'))
    binary = (root / 'diagnostic.bin').read_bytes()
    png = (root / 'channels.png').read_bytes()
    outside = temp / 'outside.bin'
    outside.write_bytes(binary)
    case_path = root / 'case.gltf'
    verified = []

    def run_case(name, doc, accepted=False, reason=None):
        case_path.write_text(json.dumps(doc), encoding='utf-8')
        run = subprocess.run([executable, '--probe', 'case.gltf'], cwd=root, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, timeout=20)
        output = run.stdout.decode('utf-8', errors='replace')
        if run.returncode != (0 if accepted else 2) or (not accepted and 'case.gltf' not in output):
            raise AssertionError(f'{name}: exit {run.returncode}, diagnostic={output!r}')
        if reason and reason not in output:
            raise AssertionError(f'{name}: missing {reason!r} in diagnostic={output!r}')
        verified.append(name)

    def mutate(name, path, value, accepted=False, reason=None):
        doc = copy.deepcopy(base)
        obj = doc
        for key in path[:-1]:
            obj = obj[key]
        if value is None:
            del obj[path[-1]]
        else:
            obj[path[-1]] = value
        run_case(name, doc, accepted, reason)

    run_case('valid external in non-ASCII directory', base, True)
    scale = ['materials', 0, 'normalTexture', 'scale']
    for value in (0, 3.402823466e38, -3.402823466e38):
        mutate(f'finite normalScale {value}', scale, value, True)
    mutate('normalScale outside float', scale, 1e100, reason='invalid normalScale')
    mutate('translated panels near world limit', ['nodes', 0, 'translation'], [9999,0,0], True)
    mutate('finite extreme translation', ['nodes', 0, 'translation'], [1e35,0,0], reason='translation outside')
    mutate('transformed bounds exceed world', ['nodes', 0, 'translation'], [10000,0,0], reason='transformed mesh bounds')
    mutate('finite extreme stretch', ['nodes', 0, 'scale'], [1e30,1,1], reason='transform stretch')
    mutate('tiny inverse scale', ['nodes', 0, 'scale'], [1e-20,1,1], reason='inverse stretch')
    mutate('ill-conditioned normal matrix', ['nodes', 0, 'scale'], [100, .005, 1], reason='condition number')
    hierarchy = copy.deepcopy(base)
    hierarchy['nodes'][0]['scale'] = [200,200,200]
    hierarchy['nodes'][1]['scale'] = [200,200,200]
    run_case('composed world scale exceeds per-node budget', hierarchy, reason='transform stretch')
    small = copy.deepcopy(base)
    small['nodes'] = [{'mesh':0, 'translation':[9999,0,0], 'scale':[.002,.002,.002]}]
    run_case('unresolvable offset and camera', small, reason='too small relative to frame center')
    mutate('scene zero when no default is given', ['scene'], None, True)
    (root / '贴图.png').write_bytes(png)
    mutate('Unicode external image filename', ['images', 0, 'uri'], '贴图.png', True)
    (root / '模型.bin').write_bytes(binary)
    mutate('Unicode external buffer filename', ['buffers', 0, 'uri'], '模型.bin', True)
    # The escape targets contain valid bytes: a missing file cannot mask a traversal bug.
    paths = ['../outside.bin', str(outside.resolve()), 'http://invalid.example/outside.bin',
             'file:///outside.bin', 'data:application/octet-stream;base64,AA==',
             '%2e%2e/outside.bin', 'C:/outside.bin', '\\\\server\\share\\outside.bin']
    for uri in paths:
        mutate('reject URI ' + uri, ['buffers', 0, 'uri'], uri)
    try:
        (root / 'linked.bin').symlink_to(outside)
    except (OSError, NotImplementedError):
        print('SKIP symlink case (directory policy does not permit links)')
    else:
        mutate('reject escaping symlink', ['buffers', 0, 'uri'], 'linked.bin')

    primitive = ['meshes', 0, 'primitives', 0]
    attribute = primitive + ['attributes']
    for name, path, value in [
        ('version', ['asset', 'version'], '1.0'),
        ('required extension', ['extensionsRequired'], ['KHR_draco_mesh_compression']),
        ('points topology', primitive + ['mode'], 0),
        ('missing position', attribute + ['POSITION'], None),
        ('missing normal', attribute + ['NORMAL'], None),
        ('missing textured UV', attribute + ['TEXCOORD_0'], None),
        ('multiple UV sets', attribute + ['TEXCOORD_1'], 2),
        ('vertex color', attribute + ['COLOR_0'], 1),
        ('bad mesh index', ['nodes', 1, 'mesh'], 99),
        ('bad child index', ['nodes', 0, 'children'], [99]),
        ('bad material index', primitive + ['material'], 99),
        ('bad texture index', ['materials', 0, 'normalTexture', 'index'], 99),
        ('bad image index', ['textures', 0, 'source'], 99),
        ('out-of-range accessor', attribute + ['POSITION'], 99),
        ('negative offset', ['bufferViews', 0, 'byteOffset'], -1),
        ('overflow-size view', ['bufferViews', 0, 'byteLength'], 18446744073709551615),
        ('view offset', ['bufferViews', 0, 'byteOffset'], len(binary)),
        ('excess view length', ['bufferViews', 0, 'byteLength'], len(binary)),
        ('accessor offset', ['accessors', 0, 'byteOffset'], len(binary)),
        ('accessor count', ['accessors', 0, 'count'], 50000000),
        ('short normal accessor', ['accessors', 1, 'count'], 3),
        ('invalid stride', ['bufferViews', 0, 'byteStride'], 2),
        ('wrong position component', ['accessors', 0, 'componentType'], 5122),
        ('unnormalized integer UV', ['accessors', 2, 'normalized'], False),
        ('wrong tangent shape', ['accessors', 3, 'type'], 'VEC3'),
        ('indexed line', ['accessors', 4, 'count'], 5),
        ('no buffer', ['buffers', 0, 'uri'], 'missing.bin'),
        ('short buffer', ['buffers', 0, 'byteLength'], len(binary) + 10),
        ('missing image', ['images', 0, 'uri'], 'missing.png'),
        ('unavailable texture set', ['materials', 0, 'normalTexture', 'texCoord'], 1),
        ('missing textureInfo index', ['materials', 0, 'normalTexture'], {}),
        ('unknown alpha mode', ['materials', 0, 'alphaMode'], 'INVALID'),
        ('explicit zero min filter', ['samplers', 0, 'minFilter'], 0),
        ('explicit zero mag filter', ['samplers', 0, 'magFilter'], 0),
        ('conflicting shared image MIME', ['images', 1], {'uri': 'channels.png', 'mimeType': 'image/jpeg'}),
        ('fractional byteOffset', ['accessors', 0, 'byteOffset'], 4.25),
        ('alpha blend', ['materials', 0, 'alphaMode'], 'BLEND'),
        ('nonopaque double-sided material', ['materials', 0, 'doubleSided'], True),
        ('invalid metallic factor', ['materials', 0, 'pbrMetallicRoughness', 'metallicFactor'], 1.5),
        ('invalid AO strength', ['materials', 0, 'occlusionTexture', 'strength'], -.25),
        ('invalid sampler mag filter', ['samplers', 0, 'magFilter'], 9987),
        ('invalid sampler wrap', ['samplers', 0, 'wrapT'], 12345),
        ('alpha mask', ['materials', 0, 'alphaMode'], 'MASK'),
        ('negative scale', ['nodes', 1, 'scale'], [-1, 1, 1]),
        ('singular matrix', ['nodes', 2, 'matrix'], [0] * 15 + [1]),
        ('nonaffine matrix', ['nodes', 2, 'matrix'], [1,0,0,1, 0,1,0,0, 0,0,1,0, 0,0,0,1]),
        ('sparse attribute', ['accessors', 0, 'sparse'], {
            'count': 1, 'indices': {'bufferView': 1, 'byteOffset': 4, 'componentType': 5121},
            'values': {'bufferView': 0, 'byteOffset': 4}}),
        ('morph target', primitive + ['targets'], [{'POSITION': 0}]),
        ('animations', ['animations'], [{'samplers': [{'input': 4, 'output': 0}],
            'channels': [{'sampler': 0, 'target': {'node': 1, 'path': 'translation'}}]}]),
        ('skin', ['skins'], [{'joints': [0]}]),
        ('material extension', ['materials', 0, 'extensions'], {'KHR_materials_unlit': {}}),
    ]:
        mutate(name, path, value)

    def mutate_bin(name, spec, offset, values, doc=base):
        original = bytearray(binary)
        struct.pack_into(spec, original, offset, *values)
        (root / 'diagnostic.bin').write_bytes(original)
        run_case(name, doc)
        (root / 'diagnostic.bin').write_bytes(binary)

    vert = base['bufferViews'][0]['byteOffset']
    for name, spec, offset, values in [
        ('nonfinite position', '<f', 4, [float('inf')]),
        ('finite extreme position', '<f', 4, [1e35]),
        ('nonfinite normal', '<f', 16, [float('nan')]),
        ('zero normal', '<3f', 16, [0,0,0]),
        ('nonfinite tangent', '<f', 32, [float('nan')]),
        ('zero tangent', '<3f', 32, [0,0,0]),
        ('invalid sign', '<f', 44, [0]),
    ]:
        mutate_bin(name, spec, vert + offset, values)
    iview = base['bufferViews'][1]['byteOffset']
    mutate_bin('index outside primitive', '<B', iview + 4, [8])
    # Each UV uses four-byte alignment within the existing interleaved layout.
    u8doc = copy.deepcopy(base)
    u8doc['accessors'][2]['componentType'] = 5121
    u8 = bytearray(binary)
    for i, uv in enumerate(((0, 255), (255, 255), (255, 0), (0, 0))):
        struct.pack_into('<2B', u8, vert + i * 48 + 28, *uv)
    (root / 'diagnostic.bin').write_bytes(u8)
    run_case('normalized uint8 TEXCOORD_0', u8doc, True)
    (root / 'diagnostic.bin').write_bytes(binary)

    floats = copy.deepcopy(base)
    tail = b''.join(struct.pack('<2f', *uv) for uv in [(0,1), (1,1), (1,0), (0,0)])
    start = (len(binary) + 3) // 4 * 4
    floats['bufferViews'].append({'buffer': 0, 'byteOffset': start, 'byteLength': len(tail), 'target': 34962})
    floats['accessors'][2] = {'bufferView': len(floats['bufferViews']) - 1, 'componentType': 5126,
                              'count': 4, 'type': 'VEC2'}
    floats['buffers'][0]['byteLength'] = start + len(tail)
    floating_buffer = binary.ljust(start, bytes(1)) + tail
    (root / 'diagnostic.bin').write_bytes(floating_buffer)
    run_case('float TEXCOORD_0', floats, True)
    (root / 'diagnostic.bin').write_bytes(floating_buffer[:start] + struct.pack('<f', float('nan')) + tail[4:])
    run_case('nonfinite float UV', floats)
    empty_uv = bytearray(binary)
    for i in range(4):
        struct.pack_into('<2H', empty_uv, vert + i * 48 + 28, 0, 0)
    (root / 'diagnostic.bin').write_bytes(empty_uv)
    generated = copy.deepcopy(base)
    del generated['meshes'][0]['primitives'][0]['attributes']['TANGENT']
    run_case('Mikk degenerate UV', generated)
    (root / 'diagnostic.bin').write_bytes(binary)

    # Valid checksum but too wide. Header inspection should refuse decoding.
    wide = bytearray(png)
    struct.pack_into('>I', wide, 16, 10000)
    struct.pack_into('>I', wide, 29, zlib.crc32(wide[12:29]))
    for name, invalid in [('bad image signature', b'not an image'), ('image width limit', wide),
                          ('truncated PNG', png[:40]), ('broken PNG checksum', png[:-1] + bytes([png[-1] ^ 1]))]:
        (root / 'channels.png').write_bytes(invalid)
        run_case(name, base)
    (root / 'channels.png').write_bytes(png)
    run_case('restore original', base, True)
    print(f'{len(verified)} importer cases passed (valid controls included)')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='PBR importer ') as work:
        suite(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(work))
