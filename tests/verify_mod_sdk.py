"""Exercise the pinned, independently released SDK against the Studio under test."""
import argparse
import importlib.util
import json
from pathlib import Path
import tempfile

from launcher.game_profiles import UPDATE_102_LANGUAGES


def verify(args):
    spec = importlib.util.spec_from_file_location('buzzmod', args.mods / 'sdk/buzzmod.py')
    sdk = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sdk)
    expected = {key: sorted(values) for key, values in UPDATE_102_LANGUAGES.items()}
    if expected != {key: sorted(values) for key, values in sdk.EDITIONS.items()}:
        raise ValueError(f'SDK and game disagree on languages: {sdk.EDITIONS} vs {expected}')
    with tempfile.TemporaryDirectory() as tmp:
        runtime = Path(tmp)
        (runtime / 'dev_hdd0').mkdir()
        for folder in ('examples/api5-menu', 'examples/api5-round', 'examples/api5-questions',
                       'examples/api6-wasm', 'mods/character-roster'):
            print('Checking', folder, flush=True)
            package = runtime / 'example.buzzmod'
            data = sdk.build(args.mods / folder, package)
            mod_id = data['id']
            result = sdk.invoke(args, runtime, 'install', '--file', package)
            item = next(mod for mod in result['mods'] if mod['id'] == mod_id)
            if item['version'] != data['version']:
                raise ValueError(f'{mod_id}: installed version mismatch')
            if 'studio' in data:
                sdk.invoke(args, runtime, 'tool', '--id', mod_id)
            if folder == 'examples/api6-wasm':
                output = runtime / 'test.txt'
                sdk.invoke(args, runtime, 'build-resources', '--id', mod_id, '--file', output,
                           '--inputs', json.dumps({'message': 'Quiz 42'}))
                if output.read_text(encoding='utf-8').strip() != 'QUIZ 42':
                    raise ValueError('Unexpected WASM output')
            result = sdk.invoke(args, runtime, 'uninstall', '--id', mod_id)
            if any(mod['id'] == mod_id for mod in result['mods']):
                raise ValueError(f'{mod_id}: still installed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--studio', type=Path, required=True)
    parser.add_argument('--mods', type=Path, required=True)
    verify(parser.parse_args())
