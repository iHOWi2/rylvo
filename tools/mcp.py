#!/usr/bin/env python3
"""Model Context Protocol server for Rylvo: stdio, JSON-RPC 2.0, standard library only.

    rylvo mcp scene.json [--root DIR]
    python3 rylvo-mcp.py scene.json [--root DIR] [--exe PATH]

Every protocol op becomes an MCP tool whose input schema comes from the engine.
File access is confined to --root, which defaults to the scene's folder, and
relative paths resolve inside it.
"""
import importlib.util
import json
import os
import subprocess
import sys
from pathlib import Path

PROTOCOLS = ('2025-06-18', '2025-03-26', '2024-11-05')
INSTRUCTIONS = """Rylvo is a deterministic 3D world of islands, water and objects that you edit and
observe through tools. +Y is up and the water surface is y = 0; yaw 0 looks toward -Z and positive
yaw turns right toward +X. Time advances in ticks of 1/60 s with step.
Start with look (what the camera sees) or inspect (the scene). Use ground to find the height at
(x, z) before placing things, query for entities near a point, raycast and pick to test lines of
sight and pixels. Change the world with patch (JSON Merge Patch) or place. Take a checkpoint before
experiments and restore it to roll back. Read the rylvo://skills/* resources for detailed guides. render returns the frame as an image.
Entities with a "body" are simulated rigid bodies: they fall, collide, tumble and float by their
submerged volume; step reports their contacts. Moving entities without a body push bodies.
record renders the simulation to a video file (MP4, WebM, MOV, MKV or PNG frames); try a short,
small draft first, then raise size, fps and quality. For shots, set pitch/roll, aim with look_at, chase
with follow, and add keyframes under "animation" (camera, environment, entities) before recording. Entities of kind
"effect" emit smoke, fire, steam, sparks or splashes; "weather" adds rain, snow, fog, wind and waves.
asset_search and asset_fetch bring in free models, PBR materials (an entity's "material", for example on
asset "builtin:cube" or "builtin:plane") and HDRI skies ("sky": {"hdri": ...}); credits go to CREDITS.md.
"parent" attaches entities to others; "triggers" run actions when entities enter zones; "grade" colour-grades frames.
Kind "sound" entities play files or synthesized sounds; "listen" describes what a sound or the scene sounds like.
"controls" with a "character" player make scenes playable; "input" moves and looks like a player.
"hud" draws themed text, bars, crosshairs and buttons over frames; the hud op reads the layout.
"vars" hold game variables; triggers with "when"/"every" and set/if/after/log actions are the game rules;
goto/restart change levels and save_game/load_game keep progress; eval works out an expression
(skill rylvo-logic).
"prefab" makes an entity from a template (the prefabs op lists ready-made ones; parts are OWNER.PART).
"files" lists what a scene uses; "game" holds title, window and icon for builds."""


def log(*parts):
    print('rylvo-mcp:', *parts, file=sys.stderr, flush=True)


class Engine:
    def __init__(self, args, cwd):
        self.args, self.cwd = args, cwd
        self.start()

    def start(self):
        self.proc = subprocess.Popen(self.args, cwd=self.cwd, text=True, encoding='utf-8',
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def call(self, request):
        if self.proc.poll() is not None:
            log('engine exited with', self.proc.returncode, '- restarting from the scene file')
            self.start()
        self.proc.stdin.write(json.dumps(request) + '\n')
        self.proc.stdin.flush()
        line = self.proc.stdout.readline()
        if not line:
            return {'ok': False, 'code': 'engine_stopped', 'error': 'the engine process exited'}
        return json.loads(line)


ASSET_TOOLS = [
    {'name': 'asset_search', 'description': 'Search free asset libraries: models (Poly Haven, Khronos samples; '
     'Sketchfab CC0/CC-BY with source sketchfab), PBR materials (Poly Haven, ambientCG) and HDRI skies '
     '(Poly Haven), and sounds (Freesound CC0/CC-BY, needs FREESOUND_TOKEN). Returns ids for asset_fetch '
     'with license and author.',
     'inputSchema': {'type': 'object', 'properties': {
         'query': {'type': 'string'}, 'type': {'enum': ['model', 'material', 'hdri', 'sound'], 'default': 'model'},
         'source': {'enum': ['polyhaven', 'ambientcg', 'khronos', 'sketchfab', 'freesound']},
         'limit': {'type': 'integer', 'minimum': 1, 'maximum': 100, 'default': 20}}},
     'annotations': {'readOnlyHint': True, 'openWorldHint': True}},
    {'name': 'asset_fetch', 'description': 'Download an asset by id (polyhaven:x, ambientcg:x, khronos:x, '
     'sketchfab:uid, freesound:id) into a folder under the scene, record its credits in CREDITS.md, and return the file '
     'path to use: a model asset, a material for an entity\'s "material", an HDRI for the scene "sky", or a sound file for a kind sound entity. '
     'Use it with patch or place.',
     'inputSchema': {'type': 'object', 'required': ['id'], 'properties': {
         'id': {'type': 'string'}, 'resolution': {'enum': ['1k', '2k', '4k'], 'default': '1k'},
         'folder': {'type': 'string', 'default': 'assets'}}},
     'annotations': {'readOnlyHint': False, 'openWorldHint': True}},
    {'name': 'asset_credits', 'description': 'List downloaded assets with authors and licenses and rebuild '
     'the folder\'s CREDITS.md.',
     'inputSchema': {'type': 'object', 'properties': {'folder': {'type': 'string', 'default': 'assets'}}},
     'annotations': {'readOnlyHint': False, 'openWorldHint': False}}]


def asset_library():
    here = Path(__file__).resolve().parent
    for name in ('rylvo-assets.py', 'assets.py'):
        if (here / name).exists():
            spec = importlib.util.spec_from_file_location('rylvo_assets', here / name)
            module = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(module)
            return module
    return None


def send(message):
    sys.stdout.buffer.write(json.dumps(message, separators=(',', ':')).encode() + b'\n')
    sys.stdout.buffer.flush()


def main(argv):
    args = list(argv)
    options = {}
    for flag in ('--root', '--exe'):
        if flag in args:
            i = args.index(flag)
            if i + 1 >= len(args):
                sys.exit(f'{flag} needs a value')
            options[flag] = args[i + 1]
            del args[i:i + 2]
    if len(args) != 1:
        sys.exit(__doc__)
    scene = Path(args[0]).resolve()
    root = Path(options.get('--root') or scene.parent).resolve()
    exe = options.get('--exe') or os.environ.get('RYLVO_EXE') or str(
        Path(__file__).resolve().with_name('rylvo.exe' if os.name == 'nt' else 'rylvo'))
    # MCP clients usually start servers with a minimal environment that lacks
    # DISPLAY, so rendering on Linux would fail. Use the first local X server.
    if sys.platform.startswith('linux') and not os.environ.get('DISPLAY') \
            and not os.environ.get('WAYLAND_DISPLAY'):
        sockets = sorted(Path('/tmp/.X11-unix').glob('X*'))
        if sockets:
            os.environ['DISPLAY'] = ':' + sockets[0].name[1:]
            log('DISPLAY was not set; using', os.environ['DISPLAY'])
        if not os.environ.get('XAUTHORITY'):
            for cookie in (Path.home() / '.Xauthority',
                           Path(f'/run/user/{os.getuid()}/gdm/Xauthority')):
                if cookie.exists():
                    os.environ['XAUTHORITY'] = str(cookie)
                    break
    engine = Engine([exe, 'serve', str(scene), '--root', str(root)], root)
    started = engine.call({'op': 'version'})
    if not started.get('ok'):
        sys.exit(f"rylvo-mcp: cannot start the engine: {started.get('error')}")
    info = started['result']
    ops = engine.call({'op': 'schema'})['result']
    tools = [{'name': op, 'description': spec['description'], 'inputSchema': spec['input'],
              'annotations': {'readOnlyHint': spec['readOnly'], 'openWorldHint': False}}
             for op, spec in ops['ops'].items()]
    library = asset_library()
    if library:
        tools += ASSET_TOOLS
    resources = [
        {'uri': 'rylvo://scene', 'name': 'scene', 'title': 'Current scene',
         'mimeType': 'application/json'},
        {'uri': 'rylvo://schema/scene', 'name': 'scene-schema', 'title': 'Scene JSON Schema',
         'mimeType': 'application/schema+json'}]
    # Agent skills: SKILL.md files beside the script, one level up, or in share/rylvo/skills.
    here = Path(__file__).resolve().parent
    skills = {}
    for folder in (here / 'skills', here.parent / 'skills', here.parent / 'share' / 'rylvo' / 'skills'):
        if folder.is_dir():
            for path in sorted(folder.glob('*/SKILL.md')):
                skills.setdefault(path.parent.name, path)
    for name, path in skills.items():
        text = path.read_text(encoding='utf-8')
        description = next((line.split(':', 1)[1].strip() for line in text.splitlines()
                            if line.startswith('description:')), '')
        resources.append({'uri': f'rylvo://skills/{name}', 'name': name, 'title': f'Skill: {name}',
                          'description': description, 'mimeType': 'text/markdown'})
    log(f"Rylvo {info['version']} serving {scene} (files confined to {root}, {len(skills)} skills)")

    def inside(folder):
        path = (scene.parent / folder).resolve()
        if not path.is_relative_to(root):
            raise ValueError(f'folder {folder} is outside {root}')
        return path

    def relative(value):
        """Paths in asset results, made relative to the scene folder as scenes expect."""
        if isinstance(value, dict):
            return {k: relative(v) if k in ('file', 'folder', 'asset', 'material', 'hdri', 'entity', 'sky',
                                            'use', 'models') else v for k, v in value.items()}
        if isinstance(value, list):
            return [relative(v) for v in value]
        if isinstance(value, str) and os.path.isabs(value):
            return Path(os.path.relpath(value, scene.parent)).as_posix()
        return value

    def call_asset_tool(name, arguments):
        a = dict(arguments or {})
        try:
            if name == 'asset_search':
                args = [a.get('query', '')]
                for key in ('type', 'source', 'limit'):
                    if key in a:
                        args += ['--' + key, str(a[key])]
                result = library.search(*args)
            elif name == 'asset_fetch':
                result = relative(library.fetch(str(a.get('id', '')), str(inside(a.get('folder', 'assets'))),
                                                '--resolution', a.get('resolution', '1k')))
            else:
                result = relative(library.credits(str(inside(a.get('folder', 'assets')))))
        except Exception as error:  # Network, license and validation errors go back to the agent
            return {'content': [{'type': 'text', 'text': f'asset_error: {error}'}], 'isError': True}
        return {'content': [{'type': 'text', 'text': json.dumps(result)}], 'structuredContent': result}

    def call_tool(name, arguments):
        if library and name in ('asset_search', 'asset_fetch', 'asset_credits'):
            return call_asset_tool(name, arguments)
        if name not in ops['ops']:
            raise LookupError(f'unknown tool: {name}')
        request = dict(arguments or {}, op=name)
        request.pop('tag', None)
        if name == 'render' and 'file' not in request:
            request['inline'] = True
        reply = engine.call(request)
        if not reply['ok']:
            text = f"{reply['code']}: {reply['error']}"
            if reply['code'] == 'gpu_unavailable' and sys.platform.startswith('linux'):
                text += ('. Pass DISPLAY and XAUTHORITY in the "env" of the MCP server config, or '
                         'start the client under xvfb-run. Queries such as look work without a GPU.')
            return {'content': [{'type': 'text', 'text': text}], 'isError': True}
        result = reply['result']
        content = [{'type': 'text', 'text': ''}]
        if isinstance(result, dict) and 'png' in result:
            content.append({'type': 'image', 'data': result.pop('png'), 'mimeType': 'image/png'})
        content[0]['text'] = json.dumps(result)
        response = {'content': content}
        if isinstance(result, dict):
            response['structuredContent'] = result
        return response

    def read_resource(uri):
        if uri == 'rylvo://scene':
            text = json.dumps(engine.call({'op': 'inspect'})['result'], indent=2)
        elif uri == 'rylvo://schema/scene':
            text = json.dumps(ops['scene'], indent=2)
        elif uri.startswith('rylvo://skills/') and uri[15:] in skills:
            text = skills[uri[15:]].read_text(encoding='utf-8')
        else:
            raise LookupError(f'unknown resource: {uri}')
        mime = next(r['mimeType'] for r in resources if r['uri'] == uri)
        return {'contents': [{'uri': uri, 'mimeType': mime, 'text': text}]}

    def handle(message):
        if not isinstance(message, dict) or message.get('jsonrpc') != '2.0':
            return {'jsonrpc': '2.0', 'id': None,
                    'error': {'code': -32600, 'message': 'invalid request'}}
        method, params, ident = message.get('method'), message.get('params') or {}, message.get('id')
        if ident is None:
            return None  # Notifications such as notifications/initialized need no reply.
        try:
            if method == 'initialize':
                asked = params.get('protocolVersion')
                result = {'protocolVersion': asked if asked in PROTOCOLS else PROTOCOLS[0],
                          'capabilities': {'tools': {'listChanged': False},
                                           'resources': {'listChanged': False}},
                          'serverInfo': {'name': 'rylvo', 'title': 'Rylvo',
                                         'version': info['version']},
                          'instructions': INSTRUCTIONS}
            elif method == 'ping':
                result = {}
            elif method == 'tools/list':
                result = {'tools': tools}
            elif method == 'tools/call':
                result = call_tool(params.get('name'), params.get('arguments'))
            elif method == 'resources/list':
                result = {'resources': resources}
            elif method == 'resources/read':
                result = read_resource(params.get('uri'))
            else:
                return {'jsonrpc': '2.0', 'id': ident,
                        'error': {'code': -32601, 'message': f'method not found: {method}'}}
        except LookupError as error:
            return {'jsonrpc': '2.0', 'id': ident,
                    'error': {'code': -32602, 'message': str(error)}}
        return {'jsonrpc': '2.0', 'id': ident, 'result': result}

    for raw in sys.stdin.buffer:
        if not raw.strip():
            continue
        try:
            message = json.loads(raw)
        except ValueError:
            send({'jsonrpc': '2.0', 'id': None, 'error': {'code': -32700, 'message': 'parse error'}})
            continue
        for item in message if isinstance(message, list) else [message]:
            reply = handle(item)
            if reply is not None:
                send(reply)


if __name__ == '__main__':
    main(sys.argv[1:])
