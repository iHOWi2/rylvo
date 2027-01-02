"""Rylvo asset libraries: search, fetch, import and credit free 3D assets.

Python 3.9+, standard library only. Sources:
  polyhaven  models, PBR textures and HDRI skies (CC0)       no account
  ambientcg  PBR materials (CC0)                             no account
  khronos    glTF sample models (per-model licenses)         no account
  sketchfab  downloadable CC0 / CC-BY / CC-BY-SA models      SKETCHFAB_TOKEN
  freesound  CC0 / CC-BY sounds                             FREESOUND_TOKEN
Kenney packs (CC0) are not downloaded automatically (kenney.nl opts out of automated
access); download a pack yourself and add it with "import".

Every package gets a rylvo.json manifest, and the folder's CREDITS.md is rebuilt from
all manifests after each fetch or import.
"""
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
import zipfile
from urllib.parse import quote, urlsplit
from urllib.error import HTTPError
from urllib.request import HTTPRedirectHandler, Request, build_opener

AGENT = 'Rylvo/0.19 (https://github.com/iHOWi2/rylvo; 3D asset browser)'
HOSTS = ('api.polyhaven.com', 'dl.polyhaven.org', 'ambientcg.com', 'acg-download.struffelproductions.com',
         'raw.githubusercontent.com', 'api.sketchfab.com', 'freesound.org', 'cdn.freesound.org')
KHRONOS = 'https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/main/Models/'
TYPES = ('model', 'material', 'hdri', 'sound')
SOURCES = {'model': ('polyhaven', 'khronos'), 'material': ('polyhaven', 'ambientcg'), 'hdri': ('polyhaven',),
           'sound': ('freesound',)}
AUDIO = ('.wav', '.mp3', '.ogg', '.flac')
OPEN_LICENSES = {'cc0': 'CC0', 'by': 'CC-BY-4.0', 'by-sa': 'CC-BY-SA-4.0'}


def allowed(url):
    parts = urlsplit(url)
    host = parts.hostname or ''
    return parts.scheme == 'https' and (host in HOSTS or host.endswith(('.sketchfab.com', '.amazonaws.com')))


def local_url(url):
    """Tests point every source at one local server: RYLVO_ASSETS_SERVER/host/path."""
    server = os.getenv('RYLVO_ASSETS_SERVER')
    if not server:
        return url
    parts = urlsplit(url)
    return server.rstrip('/') + '/' + parts.hostname + parts.path + ('?' + parts.query if parts.query else '')


class Redirects(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not allowed(newurl) and not os.getenv('RYLVO_ASSETS_SERVER'):
            raise ValueError('download redirected to an unexpected host')
        new = super().redirect_request(req, fp, code, msg, headers, newurl)
        if new is not None and urlsplit(newurl).hostname != urlsplit(req.full_url).hostname:
            new.remove_header('Authorization')  # Never send a token to another host
        return new


def request(url, limit=16 << 20, headers=None):
    if not allowed(url):
        raise ValueError('unexpected download URL')
    opener = build_opener(Redirects)
    for attempt in range(3):  # Asset sites sometimes answer 5xx briefly
        try:
            with opener.open(Request(local_url(url), headers={'User-Agent': AGENT, **(headers or {})}),
                             timeout=60) as response:
                data = response.read(limit + 1)
            break
        except HTTPError as error:
            if error.code < 500 or attempt == 2:
                raise
            time.sleep(1 + attempt)
    if len(data) > limit:
        raise ValueError('download exceeds size limit')
    return data


def get_json(url, headers=None):
    return json.loads(request(url, 32 << 20, headers))


def cache_file(name):
    return Path(os.getenv('XDG_CACHE_HOME') or Path.home() / '.cache') / 'rylvo' / name


def cached_json(name, url):
    """A day-old index is refreshed; an older copy is used (stale) when offline."""
    path, stale = cache_file(name), False
    if os.getenv('RYLVO_ASSETS_SERVER'):
        path = cache_file('test-' + name)
    if not path.exists() or time.time() - path.stat().st_mtime >= 86400:
        try:
            data = request(url, 64 << 20)
            json.loads(data)
            path.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
                staged = Path(tmp) / 'index'
                staged.write_bytes(data)
                staged.replace(path)
        except OSError:
            if not path.exists():
                raise
            stale = True
    return json.loads(path.read_bytes()), stale


def local(root, name):
    if not re.fullmatch(r'[A-Za-z0-9_ .\-/()+,]+', name) or any(
            not part or part in ('.', '..') or part.endswith(('.', ' ')) for part in name.split('/')):
        raise ValueError('invalid package path: ' + name)
    path = root / name
    if not path.resolve().is_relative_to(root.resolve()):
        raise ValueError('package path escaped its folder')
    return path


def digest(data):
    return {'size': len(data), 'sha256': hashlib.sha256(data).hexdigest()}


def check(data, info):
    if len(data) != info['size']:
        raise ValueError('incomplete or corrupt package; use a clean destination')
    if 'sha256' in info:
        ok = hashlib.sha256(data).hexdigest() == info['sha256']
    else:
        ok = hashlib.md5(data, usedforsecurity=False).hexdigest() == info['md5']
    if not ok:
        raise ValueError('incomplete or corrupt package; use a clean destination')


def words(query):
    return query.casefold().split()


def matches(query, *texts):
    text = ' '.join(str(t) for t in texts).casefold()
    return all(word in text for word in words(query))



# ---------------------------------------------------------------- search

POLYHAVEN_TYPES = {'model': 'models', 'material': 'textures', 'hdri': 'hdris'}


def search_polyhaven(query, kind):
    index, stale = cached_json(f'polyhaven-{kind}.json', 'https://api.polyhaven.com/assets?type=' +
                               POLYHAVEN_TYPES[kind])
    hits = []
    for key, item in index.items():
        if matches(query, key, item['name'], item.get('tags'), item.get('categories')):
            hit = dict(id='polyhaven:' + key, name=item['name'], type=kind, source='polyhaven', license='CC0',
                       authors=sorted(item.get('authors', {})), page='https://polyhaven.com/a/' + key)
            if kind == 'model':
                hit['polygons'] = item.get('polycount')
            hits.append(hit)
    return hits, stale


def search_ambientcg(query, kind):
    url = ('https://ambientcg.com/api/v2/full_json?type=Material&limit=100&include=tagData&sort=Popular&q=' +
           quote(query))
    data = get_json(url)
    hits = []
    for item in data.get('foundAssets', []):
        hits.append(dict(id='ambientcg:' + item['assetId'], name=item.get('displayName') or item['assetId'],
                         type='material', source='ambientcg', license='CC0', authors=['ambientCG'],
                         page='https://ambientcg.com/view?id=' + item['assetId']))
    return hits, False


def search_khronos(query, kind):
    index, stale = cached_json('khronos-models.json', KHRONOS + 'model-index.json')
    hits = []
    for item in index:
        if 'glTF-Binary' in item.get('variants', {}) and matches(query, item['name'], item.get('label'),
                                                                  item.get('tags')):
            hits.append(dict(id='khronos:' + item['name'], name=item.get('label') or item['name'], type='model',
                             source='khronos', license='see metadata', tags=item.get('tags', []),
                             page='https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/' +
                             item['name']))
    return hits, stale


def search_sketchfab(query, kind):
    hits = []
    for slug in OPEN_LICENSES:
        data = get_json('https://api.sketchfab.com/v3/search?type=models&downloadable=true&count=24&license=' +
                        slug + '&q=' + quote(query))
        for item in data.get('results', []):
            hits.append(dict(id='sketchfab:' + item['uid'], name=item['name'], type='model', source='sketchfab',
                             license=OPEN_LICENSES[slug], authors=[item.get('user', {}).get('displayName', '')],
                             polygons=item.get('faceCount'), animated=bool(item.get('animationCount')),
                             page=item.get('viewerUrl')))
    return hits, False


def freesound_token():
    token = os.getenv('FREESOUND_TOKEN') or os.getenv('RYLVO_FREESOUND_TOKEN')
    if not token:
        raise ValueError('Freesound needs a free API key: set FREESOUND_TOKEN '
                         '(freesound.org > Settings > API credentials)')
    return token


def freesound_license(url):
    url = url or ''
    if 'publicdomain/zero' in url:
        return 'CC0'
    match = re.search(r'/licenses/by/(\d\.\d)', url)
    return f'CC-BY-{match.group(1)}' if match else None


def search_freesound(query, kind):
    token = freesound_token()
    data = get_json('https://freesound.org/apiv2/search/text/?page_size=50&fields=id,name,username,license,'
                    'duration,tags&filter=' + quote('license:("Creative Commons 0" OR "Attribution")') +
                    '&query=' + quote(query) + '&token=' + quote(token))
    hits = []
    for item in data.get('results', []):
        license_id = freesound_license(item.get('license'))
        if license_id:
            hits.append(dict(id=f"freesound:{item['id']}", name=item['name'], type='sound', source='freesound',
                             license=license_id, authors=[item.get('username', '')],
                             seconds=item.get('duration'), tags=item.get('tags', [])[:8],
                             page=f"https://freesound.org/people/{item.get('username', '')}/sounds/{item['id']}/"))
    return hits, False


SEARCH = {'polyhaven': search_polyhaven, 'ambientcg': search_ambientcg, 'khronos': search_khronos,
          'sketchfab': search_sketchfab, 'freesound': search_freesound}


def options(args, names, positional):
    """--name value options plus positional values (legacy forms)."""
    result, rest = {}, []
    args = list(args)
    while args:
        arg = args.pop(0)
        if arg.startswith('--'):
            key = arg[2:]
            if key not in names or not args:
                raise ValueError(f'unknown or incomplete option {arg}; expected ' +
                                 ', '.join('--' + n for n in names))
            result[key] = args.pop(0)
        else:
            rest.append(arg)
    if len(rest) > len(positional):
        raise ValueError('too many arguments')
    for name, value in zip(positional, rest):
        result.setdefault(name, value)
    return result


def search(*args):
    opt = options(args, ('type', 'source', 'limit'), ('query', 'limit'))
    query, kind = opt.get('query', ''), opt.get('type', 'model')
    if kind not in TYPES:
        raise ValueError('--type: expected model, material, hdri or sound')
    limit = int(opt.get('limit', 20))
    if not 1 <= limit <= 100:
        raise ValueError('--limit: expected 1 to 100')
    sources = [opt['source']] if 'source' in opt else list(SOURCES[kind])
    for source in sources:
        if source not in SEARCH or (source != 'sketchfab' and source not in SOURCES[kind]) or \
                (source == 'sketchfab' and kind != 'model'):
            raise ValueError(f'--source: {kind} sources are ' + ', '.join(SOURCES[kind] + (
                ('sketchfab',) if kind == 'model' else ())))
    items, stale = [], False
    for source in sources:
        hits, old = SEARCH[source](query, kind)
        items += hits
        stale |= old
    return dict(query=query, type=kind, sources=sources, stale=stale, total=len(items), items=items[:limit])


# ---------------------------------------------------------------- fetch

def stage_package(dest, files, manifest):
    """Writes files (name -> bytes) and the manifest into dest atomically."""
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        stage = Path(tmp) / 'package'
        stage.mkdir()
        manifest['files'] = {}
        for name, data in files.items():
            path = local(stage, name)
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            manifest['files'][name] = digest(data)
        (stage / 'rylvo.json').write_text(json.dumps(manifest, indent=1), encoding='utf8')
        stage.rename(dest)


def verified(dest):
    manifest = json.loads((dest / 'rylvo.json').read_bytes())
    for name, info in manifest['files'].items():
        check(local(dest, name).read_bytes(), info)
    return manifest


def polyhaven_downloads(key, resolution):
    info = get_json('https://api.polyhaven.com/info/' + key)
    formats = get_json('https://api.polyhaven.com/files/' + key)
    kind = {0: 'hdri', 1: 'material', 2: 'model'}[info['type']]
    pick = lambda *path: _dig(formats, *path)
    downloads = {}
    if kind == 'model':
        package = pick('gltf', resolution, 'gltf')
        if not package:
            raise ValueError('no glTF package at this resolution')
        downloads = {**package.get('include', {}), 'model.gltf': package}
        alpha = pick('Alpha', resolution, 'png')  # Plants: the cutout is a separate download
        if alpha:
            downloads['rylvo-alpha.png'] = alpha
        main = 'model.gltf'
    elif kind == 'material':
        for field, name in (('Diffuse', 'albedo.jpg'), ('nor_gl', 'normal.jpg'), ('arm', 'arm.jpg')):
            item = pick(field, resolution, 'jpg')
            if item:
                downloads[name] = item
        if 'albedo.jpg' not in downloads:
            raise ValueError('no textures at this resolution')
        main = 'material.json'
    else:
        item = pick('hdri', resolution, 'hdr')
        if not item:
            raise ValueError('no HDRI at this resolution')
        downloads['sky.hdr'] = item
        main = 'sky.hdr'
    return info, kind, downloads, main


def _dig(data, *path):
    for key in path:
        if not isinstance(data, dict) or key not in data:
            return None
        data = data[key]
    return data


def fetch_polyhaven(key, folder, resolution):
    dest = folder / f'{key}-{resolution}'
    if dest.exists():
        return dest, verified(dest), True
    info, kind, downloads, main = polyhaven_downloads(key, resolution)
    if len(downloads) > 128 or sum(d['size'] for d in downloads.values()) > 192 << 20:
        raise ValueError('package too large; try a lower resolution')
    files = {}
    for name, item in downloads.items():
        data = request(item['url'], item['size'])
        check(data, item)
        files[name] = data
    if kind == 'material':
        material = {k: v for k, v in (('albedo', 'albedo.jpg'), ('normal', 'normal.jpg'), ('arm', 'arm.jpg'))
                    if v in files}
        files['material.json'] = json.dumps(material, indent=1).encode()
    manifest = dict(id='polyhaven:' + key, type=kind, name=info.get('name', key), provider='Poly Haven',
                    license='CC0', authors=sorted(info.get('authors', {})), page='https://polyhaven.com/a/' + key,
                    file=main)
    stage_package(dest, files, manifest)
    return dest, manifest, False


def unzip(data, wanted, limit=512 << 20):
    """name -> bytes for members accepted by wanted(name) (which returns a new name or None)."""
    out, total = {}, 0
    with zipfile.ZipFile(__import__('io').BytesIO(data)) as archive:
        members = archive.infolist()
        if len(members) > 4000:
            raise ValueError('archive has too many files')
        for member in members:
            if member.is_dir():
                continue
            name = wanted(member.filename.replace('\\', '/'))
            if not name:
                continue
            total += member.file_size
            if total > limit:
                raise ValueError('archive too large')
            out[name] = archive.read(member)
    return out


def fetch_ambientcg(key, folder, resolution):
    if not re.fullmatch('[A-Za-z0-9_]+', key):
        raise ValueError('expected an ambientCG asset id such as Ground111')
    dest = folder / f'ambientcg-{key}-{resolution}'
    if dest.exists():
        return dest, verified(dest), True
    data = get_json('https://ambientcg.com/api/v2/full_json?type=Material&include=downloadData&id=' + key)
    assets = data.get('foundAssets', [])
    if not assets:
        raise ValueError('unknown ambientCG material ' + key)
    asset = assets[0]
    attribute = resolution.upper() + '-JPG'
    download = None
    for folder_info in asset.get('downloadFolders', {}).values():
        for category in folder_info.get('downloadFiletypeCategories', {}).values():
            for item in category.get('downloads', []):
                if item.get('attribute') == attribute:
                    download = item
    if not download:
        raise ValueError('no JPEG material at this resolution')
    archive = request(download['downloadLink'], 256 << 20)
    maps = {'Color': 'albedo.jpg', 'NormalGL': 'normal.jpg', 'Roughness': 'roughness.jpg',
            'Metalness': 'metallic.jpg'}

    def wanted(name):
        match = re.fullmatch(r'[^/]*_(Color|NormalGL|Roughness|Metalness)\.jpg', name)
        return maps[match.group(1)] if match else None

    files = unzip(archive, wanted)
    if 'albedo.jpg' not in files:
        raise ValueError('the archive has no color map')
    material = {k: v for k, v in (('albedo', 'albedo.jpg'), ('normal', 'normal.jpg'),
                                  ('roughness_map', 'roughness.jpg'), ('metallic_map', 'metallic.jpg'))
                if v in files}
    files['material.json'] = json.dumps(material, indent=1).encode()
    manifest = dict(id='ambientcg:' + key, type='material', name=asset.get('displayName') or key,
                    provider='ambientCG', license='CC0', authors=['ambientCG'],
                    page='https://ambientcg.com/view?id=' + key, file='material.json')
    stage_package(dest, files, manifest)
    return dest, manifest, False


def fetch_khronos(name, folder, resolution):
    if not re.fullmatch('[A-Za-z0-9_-]+', name):
        raise ValueError('expected a Khronos sample model name such as Fox')
    dest = folder / f'khronos-{name}'
    if dest.exists():
        return dest, verified(dest), True
    index, _ = cached_json('khronos-models.json', KHRONOS + 'model-index.json')
    item = next((i for i in index if i['name'] == name), None)
    if not item or 'glTF-Binary' not in item.get('variants', {}):
        raise ValueError('unknown Khronos sample model ' + name + ' (or no GLB variant)')
    glb = item['variants']['glTF-Binary']
    data = request(KHRONOS + f'{name}/glTF-Binary/{glb}', 192 << 20)
    try:
        legal = get_json(KHRONOS + f'{name}/metadata.json').get('legal', [])
    except (OSError, ValueError):
        legal = []
    licenses = sorted({entry.get('spdx') or entry.get('license', '') for entry in legal} - {''})
    authors = sorted({entry.get('artist', '') for entry in legal} - {''})
    manifest = dict(id='khronos:' + name, type='model', name=item.get('label') or name,
                    provider='Khronos glTF Sample Assets', license=', '.join(licenses) or 'see source page',
                    authors=authors, page='https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/' +
                    name, file='model.glb', legal=legal)
    stage_package(dest, {'model.glb': data}, manifest)
    return dest, manifest, False


def fetch_sketchfab(uid, folder, resolution):
    if not re.fullmatch('[0-9a-f]{32}', uid):
        raise ValueError('expected a 32-character Sketchfab model uid')
    dest = folder / f'sketchfab-{uid}'
    if dest.exists():
        return dest, verified(dest), True
    token = os.getenv('SKETCHFAB_TOKEN') or os.getenv('RYLVO_SKETCHFAB_TOKEN')
    if not token:
        raise ValueError('Sketchfab downloads need an API token: set SKETCHFAB_TOKEN '
                         '(sketchfab.com > Settings > Password & API)')
    info = get_json('https://api.sketchfab.com/v3/models/' + uid)
    slug = (info.get('license') or {}).get('slug')
    if slug not in OPEN_LICENSES:
        raise ValueError('license ' + str((info.get('license') or {}).get('label')) +
                         ' is not allowed; only CC0, CC-BY and CC-BY-SA models are fetched')
    links = get_json(f'https://api.sketchfab.com/v3/models/{uid}/download', {'Authorization': 'Token ' + token})
    if 'glb' in links:
        files = {'model.glb': request(links['glb']['url'], 256 << 20)}
        main = 'model.glb'
    elif 'gltf' in links:
        archive = request(links['gltf']['url'], 256 << 20)
        files = unzip(archive, lambda name: name if re.fullmatch(r'[A-Za-z0-9_ .\-/()+,]+', name) else None)
        gltfs = sorted(n for n in files if n.endswith('.gltf'))
        if not gltfs:
            raise ValueError('the archive has no glTF file')
        main = gltfs[0]
    else:
        raise ValueError('no glTF download offered for this model')
    user = info.get('user') or {}
    manifest = dict(id='sketchfab:' + uid, type='model', name=info.get('name', uid), provider='Sketchfab',
                    license=OPEN_LICENSES[slug], authors=[user.get('displayName') or user.get('username', '')],
                    page=info.get('viewerUrl') or 'https://sketchfab.com/models/' + uid, file=main)
    stage_package(dest, files, manifest)
    return dest, manifest, False


def fetch_freesound(key, folder, resolution):
    if not re.fullmatch('[0-9]+', key):
        raise ValueError('expected a numeric Freesound sound id')
    dest = folder / f'freesound-{key}'
    if dest.exists():
        return dest, verified(dest), True
    token = freesound_token()
    info = get_json(f'https://freesound.org/apiv2/sounds/{key}/?fields=id,name,username,license,previews'
                    '&token=' + quote(token))
    license_id = freesound_license(info.get('license'))
    if not license_id:
        raise ValueError('license ' + str(info.get('license')) + ' is not allowed; only CC0 and CC-BY sounds '
                         'are fetched')
    preview = (info.get('previews') or {}).get('preview-hq-mp3')
    if not preview:
        raise ValueError('no MP3 preview offered for this sound')
    data = request(preview, 64 << 20)  # The token is never sent to the file host
    manifest = dict(id='freesound:' + key, type='sound', name=info.get('name', key), provider='Freesound',
                    license=license_id, authors=[info.get('username', '')],
                    page=f"https://freesound.org/people/{info.get('username', '')}/sounds/{key}/", file='sound.mp3')
    stage_package(dest, {'sound.mp3': data}, manifest)
    return dest, manifest, False


FETCH = {'polyhaven': fetch_polyhaven, 'ambientcg': fetch_ambientcg, 'khronos': fetch_khronos,
         'sketchfab': fetch_sketchfab, 'freesound': fetch_freesound}


def fetch(*args):
    opt = options(args, ('resolution',), ('id', 'folder', 'resolution'))
    if 'id' not in opt:
        raise ValueError('usage: fetch ID [FOLDER] [--resolution 1k|2k|4k]')
    source, _, key = opt['id'].rpartition(':')
    source = source or 'polyhaven'
    resolution = opt.get('resolution', '1k')
    if source not in FETCH:
        raise ValueError('unknown source ' + source + '; expected ' + ', '.join(FETCH))
    if resolution not in ('1k', '2k', '4k'):
        raise ValueError('--resolution: expected 1k, 2k or 4k')
    if source == 'polyhaven' and not re.fullmatch('[A-Za-z0-9_-]+', key):
        raise ValueError('expected a Poly Haven id such as rocky_terrain_02')
    folder = Path(opt.get('folder', 'assets'))
    dest, manifest, cached = FETCH[source](key, folder, resolution)
    credits(str(folder))
    return dict(id=manifest['id'], type=manifest.get('type', 'model'), name=manifest.get('name', key),
                provider=manifest.get('provider'), license=manifest.get('license'),
                authors=manifest.get('authors', []), page=manifest.get('page'),
                file=(dest / manifest['file']).as_posix(), folder=dest.as_posix(), cached=cached,
                use=usage(manifest.get('type', 'model'), (dest / manifest['file']).as_posix()))


def usage(kind, file):
    """How to use a package in a scene, with the path relative to the scene folder."""
    if kind == 'material':
        return {'entity': {'kind': 'model', 'asset': 'builtin:cube', 'material': file}}
    if kind == 'hdri':
        return {'sky': {'hdri': file}}
    if kind == 'sound':
        return {'entity': {'kind': 'sound', 'position': [0, 0, 0], 'sound': {'file': file}}}
    return {'entity': {'kind': 'model', 'asset': file}}



# ---------------------------------------------------------------- import and credits

def import_pack(*args):
    """Adds a pack downloaded by hand (for example from kenney.nl) as one package per model."""
    opt = options(args, ('name', 'license', 'author', 'page'), ('zip', 'folder'))
    if 'zip' not in opt:
        raise ValueError('usage: import PACK.zip [FOLDER] [--name N] [--license L --author A --page URL]')
    source = Path(opt['zip']).resolve(strict=True)
    data = source.read_bytes()
    if len(data) > 1 << 30:
        raise ValueError('archive too large')
    texts = unzip(data, lambda n: n if re.search(r'(^|/)licen[cs]e[^/]*\.txt$', n, re.I) else None, 1 << 20)
    license_text = ' '.join(t.decode('utf8', 'replace') for t in texts.values())
    kenney = 'kenney' in (license_text + source.name).casefold()
    license_id = opt.get('license') or ('CC0' if re.search(r'CC0|Creative Commons Zero|public domain',
                                                           license_text, re.I) else None)
    if not license_id:
        raise ValueError('no CC0 license file found in the pack; give --license, --author and --page')
    author = opt.get('author') or ('Kenney' if kenney else None)
    if not author:
        raise ValueError('give --author for this pack')
    name = opt.get('name') or re.sub(r'[^a-z0-9]+', '-', source.stem.casefold()).strip('-')
    page = opt.get('page') or ('https://kenney.nl/assets/' + re.sub(r'^kenney-', '', name) if kenney else '')
    models = unzip(data, lambda n: n if n.lower().endswith(('.glb', '.gltf', '.bin', '.png', '.jpg') + AUDIO)
                   and re.fullmatch(r'[A-Za-z0-9_ .\-/()+,]+', n) else None)
    glbs = sorted(n for n in models if n.lower().endswith(('.glb', '.gltf')))
    sounds = sorted(n for n in models if n.lower().endswith(AUDIO))
    # Prefer the GLB folder of packs that ship several formats.
    preferred = [n for n in glbs if 'glb' in n.casefold().rsplit('/', 1)[0]] or glbs
    if not preferred and not sounds:
        raise ValueError('the pack has no glTF/GLB models or sounds')
    if len(preferred) > 2000 or len(sounds) > 4000:
        raise ValueError('the pack has too many files')
    folder = Path(opt.get('folder', 'assets'))
    dest = folder / f'pack-{name}'
    if dest.exists():
        raise ValueError(f'{dest} exists; remove it to import again')
    roots = {n.rsplit('/', 1)[0] if '/' in n else '' for n in preferred}
    files = {n: d for n, d in models.items() if (n.rsplit('/', 1)[0] if '/' in n else '') in roots or
             not n.lower().endswith(('.glb', '.gltf'))}
    manifest = dict(id='pack:' + name, type='pack', name=name, provider='Kenney' if kenney else author,
                    license=license_id, authors=[author], page=page, file=(preferred or sounds)[0],
                    models=preferred, sounds=sounds)
    stage_package(dest, files, manifest)
    credits(str(folder))
    return dict(id=manifest['id'], folder=dest.as_posix(), license=license_id, authors=[author],
                models=[(dest / n).as_posix() for n in preferred], sounds=[(dest / n).as_posix() for n in sounds])


def credits(folder='assets'):
    root = Path(folder)
    entries = []
    for manifest_path in sorted(root.glob('*/rylvo.json')):
        try:
            m = json.loads(manifest_path.read_bytes())
        except (OSError, ValueError):
            continue
        entries.append(dict(package=manifest_path.parent.name, name=m.get('name', manifest_path.parent.name),
                            type=m.get('type', 'model'), provider=m.get('provider', 'Poly Haven'),
                            license=m.get('license', 'CC0'), authors=m.get('authors', []),
                            page=m.get('page', '')))
    if entries:
        lines = ['# Asset credits', '',
                 'Generated by Rylvo from the rylvo.json manifests in this folder. Keep this file with the',
                 'assets, scenes and renders you share. CC-BY and CC-BY-SA assets require this attribution.', '',
                 '| Asset | Type | Author | License | Source |', '|---|---|---|---|---|']
        clean = lambda text: str(text).replace('|', '/').replace('\n', ' ')
        for e in entries:
            source = f"[{clean(e['provider'])}]({e['page']})" if e['page'] else clean(e['provider'])
            lines.append(f"| {clean(e['name'])} ({clean(e['package'])}) | {e['type']} | "
                         f"{clean(', '.join(e['authors']) or e['provider'])} | {clean(e['license'])} | {source} |")
        text = '\n'.join(lines) + '\n'
        staged = root / 'CREDITS.md.rylvo-tmp'
        staged.write_text(text, encoding='utf8')
        staged.replace(root / 'CREDITS.md')
    return dict(folder=root.as_posix(), file=(root / 'CREDITS.md').as_posix() if entries else None,
                assets=entries)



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
        operations = {'search': search, 'fetch': fetch, 'import': import_pack, 'credits': credits,
                      'convert': convert}
        if len(sys.argv) < 2 or sys.argv[1] not in operations:
            raise ValueError('expected one of ' + ', '.join(operations))
        value = operations[sys.argv[1]](*sys.argv[2:])
        print(json.dumps({'ok': True, 'result': value}))
    except Exception as error:
        print(json.dumps({'ok': False, 'error': str(error)}))
        sys.exit(1)
