#!/usr/bin/env python3
"""Write docs/schema/*.json from the engine, or check that they are current.

    python3 tools/schema.py build/rylvo           # write
    python3 tools/schema.py build/rylvo --check   # exit 1 if stale
"""
import json
import subprocess
import sys
from pathlib import Path

FOLDER = Path(__file__).resolve().parent.parent / 'docs' / 'schema'


def documents(exe):
    schema = json.loads(subprocess.run([exe, 'schema'], capture_output=True, text=True,
                                       check=True).stdout)
    requests = []
    for op, spec in schema['ops'].items():
        item = json.loads(json.dumps(spec['input']))
        item['title'] = op
        item['description'] = spec['description']
        item['properties'] = {'op': {'const': op}, 'tag': {'description': 'Echoed in the reply.'},
                              **item['properties']}
        item['required'] = ['op', *item.get('required', [])]
        requests.append(item)
    protocol = {
        '$schema': 'https://json-schema.org/draft/2020-12/schema',
        '$id': 'https://github.com/iHOWi2/rylvo/blob/main/docs/schema/request.schema.json',
        'title': 'Rylvo request',
        'description': 'One line of the rylvo serve protocol.',
        'oneOf': requests}
    return {'scene.schema.json': schema['scene'], 'request.schema.json': protocol}


def main(argv):
    if not argv:
        sys.exit(__doc__)
    stale = []
    for name, document in documents(argv[0]).items():
        text = json.dumps(document, indent=2) + '\n'
        path = FOLDER / name
        if '--check' in argv:
            if not path.exists() or path.read_text(encoding='utf-8') != text:
                stale.append(name)
        else:
            FOLDER.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding='utf-8')
    if stale:
        sys.exit(f'stale: {", ".join(stale)}; run python3 tools/schema.py {argv[0]}')


if __name__ == '__main__':
    main(sys.argv[1:])
