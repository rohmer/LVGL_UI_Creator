"""Device export rejects incompatible widget properties before writing output."""
import argparse
import json
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--compiler', required=True)
parser.add_argument('--work', type=Path, required=True)
parser.add_argument('--xml', action='store_true')
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=True)

def document(settings):
    return {'lvglVersion': '9.6.0', 'canvas': {'width': 320, 'height': 240}, 'variables': [],
            'obj': [{'oid': 0, 'par': -1, 'base': {}, **settings}]}

cases = [
    ('curve', {'chart': {'chartType': 'curve', 'type': 2}}, '9.3', '9.5'),
    ('cover', {'img': {'innerAlign': 15, 'imageFit': 'cover', 'srcType': 2, 'sym': 'Image'}}, '9.1', '9.3'),
    ('downscale', {'img': {'innerAlign': 14, 'imageFit': 'contain_downscale', 'srcType': 2, 'sym': 'Image'}}, '9.5', '9.6'),
    ('recolor', {'text': 'Ready #ff0000 alarm#', 'recolor': True}, '9.2', 'inline colors'),
    ('needle', {'scale': {'mode': 8, 'needleType': 'image'}}, '8.3', 'image scale needle'),
]
checks = 0
for name, settings, target, message in cases:
    source = args.work / (name + '.json')
    source.write_text(json.dumps(document(settings)), encoding='utf-8')
    for output_format in (['protobuf', 'xml'] if args.xml else ['protobuf']):
        for existing in (False, True):
            output = args.work / (name + '-' + output_format + ('-existing' if existing else '-missing')) / 'project.bin'
            if output.exists():
                output.unlink()
            if existing:
                output.parent.mkdir(parents=True, exist_ok=True)
                output.write_bytes(b'previous valid export')
            result = subprocess.run([args.compiler, str(source), '--target', target, '--format', output_format,
                                     '--output', str(output)], capture_output=True, text=True, timeout=60)
            assert result.returncode != 0 and message in result.stderr, (name, output_format, result.stdout, result.stderr)
            assert output.read_bytes() == b'previous valid export' if existing else not output.exists()
            checks += 1

source = args.work / 'supported.json'
source.write_text(json.dumps(document({'img': {'imageFit': 'cover', 'innerAlign': 15, 'srcType': 2, 'sym': 'Image'}})), encoding='utf-8')
for target in ('9.3', '9.5', '9.6', '8.3'):
    output = args.work / ('supported-' + target + '.pb')
    result = subprocess.run([args.compiler, str(source), '--target', target, '--format', 'protobuf', '--output', str(output)],
                            capture_output=True, text=True, timeout=60)
    assert result.returncode == 0 and output.stat().st_size > 0, (target, result.stdout, result.stderr)
    checks += 1
print(f'{checks} device property export/compatibility and output-preservation checks passed')
