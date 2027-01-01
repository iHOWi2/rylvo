"""Optional Rylvo CLI operations. Python 3.9+, standard library only."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
from urllib.parse import urlsplit
from urllib.request import Request, urlopen

API = 'https://api.polyhaven.com/'
AGENT = 'Rylvo/0.3.1 (https://github.com/iHOWi2/rylvo; 3D asset browser)'
SOURCE = {'provider': 'Poly Haven', 'license': 'CC0'}


def request(url, limit=16 << 20):
    if urlsplit(url).netloc not in ('api.polyhaven.com', 'dl.polyhaven.org') or not url.startswith('https://'):
        raise ValueError('unexpected download URL')
    with urlopen(Request(url, headers={'User-Agent': AGENT}), timeout=45) as response:
        data = response.read(limit + 1)
    if len(data) > limit:
        raise ValueError('download exceeds size limit')
    return data


def search(query='', limit='20'):
    cache = Path(os.getenv('XDG_CACHE_HOME') or Path.home() / '.cache') / 'rylvo/models.json'
    stale = False
    if not cache.exists() or time.time() - cache.stat().st_mtime >= 86400:
        try:
            data = request(API + 'assets?type=models')
            json.loads(data)
            cache.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(dir=cache.parent) as tmp:
                path = Path(tmp) / 'index'
                path.write_bytes(data)
                path.replace(cache)
        except OSError:
            if not cache.exists():
                raise
            stale = True
    models = json.loads(cache.read_bytes())
    hits = []
    for key, model in models.items():
        text = f"{key} {model['name']} {model.get('tags')} {model.get('categories')}".casefold()
        if all(word in text for word in query.casefold().split()):
            hits.append(dict(id=key, name=model['name'], polygons=model.get('polycount'),
                             page='https://polyhaven.com/a/' + key))
    return dict(SOURCE, stale=stale, total=len(hits), items=hits[:max(1, min(100, int(limit)))])


def local(root, name):
    if not re.fullmatch(r'[A-Za-z0-9_ .\-/]+', name) or any(
            not part or part.endswith(('.', ' ')) for part in name.split('/')):
        raise ValueError('invalid package path')
    path = root / name
    if not path.resolve().is_relative_to(root.resolve()):
        raise ValueError('package path escaped its folder')
    return path


def check(data, info):
    if len(data) != info['size'] or hashlib.md5(data, usedforsecurity=False).hexdigest() != info['md5']:
        raise ValueError('incomplete or corrupt package; use a clean destination')


def fetch(key, directory='assets', resolution='1k'):
    if not re.fullmatch('[A-Za-z0-9_-]+', key) or resolution not in ('1k', '2k', '4k'):
        raise ValueError('expected Poly Haven ID and 1k, 2k or 4k')
    dest = Path(directory) / f'{key}-{resolution}'
    result = dict(SOURCE, file=(dest / 'model.gltf').as_posix(), page='https://polyhaven.com/a/' + key)
    if dest.exists():
        manifest = json.loads((dest / 'rylvo.json').read_bytes())
        for name, info in manifest['files'].items():
            check(local(dest, name).read_bytes(), info)
        return dict(result, cached=True)
    formats = json.loads(request(API + 'files/' + key))
    package = formats.get('gltf', {}).get(resolution, {}).get('gltf')
    if not package:
        raise ValueError('no glTF package at this resolution')
    files = {**package.get('include', {}), 'model.gltf': package}
    # The glTF bundle uses JPEG even on plants; the cutout is a separate download.
    alpha = formats.get('Alpha', {}).get(resolution, {}).get('png')
    if alpha:
        files['rylvo-alpha.png'] = alpha
    if len(files) > 128 or sum(info['size'] for info in files.values()) > 192 << 20:
        raise ValueError('package too large; try a lower resolution')
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        stage = Path(tmp) / 'package'
        for name, info in files.items():
            path = local(stage, name)
            data = request(info['url'], info['size'])
            check(data, info)
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        (stage / 'rylvo.json').write_text(json.dumps(dict(result, files=files)), encoding='utf8')
        stage.rename(dest)
    return dict(result, cached=False)


EXPORT = '''
import bpy, pathlib, sys
source, target = sys.argv[-2:]
ext = pathlib.Path(source).suffix.lower()
if ext == '.blend':
    bpy.ops.wm.open_mainfile(filepath=source, load_ui=False, use_scripts=False)
else:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    op = {'.fbx': bpy.ops.import_scene.fbx, '.obj': bpy.ops.wm.obj_import,
          '.stl': bpy.ops.wm.stl_import, '.ply': bpy.ops.wm.ply_import,
          '.usd': bpy.ops.wm.usd_import, '.usda': bpy.ops.wm.usd_import,
          '.usdc': bpy.ops.wm.usd_import, '.usdz': bpy.ops.wm.usd_import,
          '.gltf': bpy.ops.import_scene.gltf, '.glb': bpy.ops.import_scene.gltf}[ext]
    op(filepath=source)
if not any(o.type == 'MESH' for o in bpy.context.scene.objects):
    raise ValueError('no mesh in source')
bpy.ops.export_scene.gltf(filepath=target, export_animations=False, export_apply=True,
                          export_skins=False, export_morph=False, use_visible=True,
                          use_active_scene=True)
'''


def convert(source, target):
    src, out = Path(source).resolve(strict=True), Path(target)
    if out.suffix.lower() != '.glb' or out.exists():
        raise ValueError('choose a new .glb destination')
    shared = Path.home() / 'Blender' if hasattr(sys, 'getandroidapilevel') or 'com.termux' in sys.prefix else None

    def mapped(path):
        if shared and not path.is_relative_to(shared):
            raise ValueError('place source and dependencies under ~/Blender for the Termux wrapper')
        return str(Path('/workspace') / path.relative_to(shared) if shared else path)

    with tempfile.TemporaryDirectory(dir=shared) as tmp:
        glb = Path(tmp) / 'export.glb'
        command = [os.getenv('BLENDER', 'blender'), '-b', '--factory-startup', '--disable-autoexec',
                   '--python-exit-code', '1', '--python-expr', EXPORT, '--', mapped(src), mapped(glb)]
        run = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if run.returncode or not glb.exists():
            raise ValueError(run.stdout[-1600:].decode('utf8', 'replace'))
        out.parent.mkdir(parents=True, exist_ok=True)
        with out.open('xb') as dest, glb.open('rb') as data:
            shutil.copyfileobj(data, dest)
    return {'file': out.as_posix(), 'bytes': out.stat().st_size}


if __name__ == '__main__':
    try:
        operations = {'search': search, 'fetch': fetch, 'convert': convert}
        value = operations[sys.argv[1]](*sys.argv[2:])
        print(json.dumps({'ok': True, 'result': value}))
    except Exception as error:
        print(json.dumps({'ok': False, 'error': str(error)}))
        sys.exit(1)
