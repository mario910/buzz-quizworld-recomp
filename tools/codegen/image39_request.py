"""Pinned disc and 1.02 descriptor-request hooks and standalone retained oracle."""
import argparse
import hashlib
from pathlib import Path
import re

EU100_SHA256 = 'c8e0e95c527ac062d019f5385b27fdafba20d08306e32f4977fbdf313ea79611'
UPDATE102_SHA256 = '599125db31e1195056c4d176e3344cdd453afaab073ae1794d4bdddf7b976854'
PREFIX = 'buzz_job_c0bc_spu_func_0000'
REQUEST_PCS = ('0A90', '0AD0', '0B30', '0B40', '3A10', '3AB0', '3B40', '3B70')


def request_version(original):
    return {EU100_SHA256: 100, UPDATE102_SHA256: 102}.get(hashlib.sha256(original).hexdigest())


def wrap_request(source, original):
    version = request_version(original)
    if version is None:
        raise ValueError('Unreviewed image39 descriptor-request source')
    name = PREFIX + ('39E0' if version == 102 else '3A10')
    entry = f'void {name}(spu_context* ctx) {{'
    if source.count(entry) != 1:
        raise ValueError('Expected one retained descriptor-request entry')
    wrapper = f'''#define BUZZ_IMAGE39_REQUEST_PROFILE {version}
#include "native_image39_request.h"
static void {name}_reference(spu_context* ctx);
void {name}(spu_context* ctx) {{
    if (!buzz_image39_native_request(ctx)) {name}_reference(ctx);
}}
static void {name}_reference(spu_context* ctx) {{'''
    return source.replace(entry, wrapper)


def oracle(original):
    version = request_version(original)
    if version is None:
        raise ValueError('Unreviewed image39 descriptor-request oracle')
    source = original.decode('utf-8').replace('\r\n', '\n')
    declarations, bodies = [], []
    pcs = ('0AA0', '0AE0', '0B40', '39E0', '3A80', '3B10', '3B40') if version == 102 else REQUEST_PCS
    for pc in pcs:
        name = PREFIX + pc
        start = re.search(r'^void ' + name + r'\(spu_context\* ctx\) \{', source, re.M)
        if not start:
            raise ValueError('Missing retained request block ' + pc)
        body = source[start.end():source.index('\n}', start.end())]
        if 'SPU_RET(ctx);' in body:
            body = body[:body.index('SPU_RET(ctx);') + len('SPU_RET(ctx);')]
        declarations.append(f'static void {name}(spu_context* ctx);\n')
        bodies.append(f'static void {name}(spu_context* ctx) {{' + body + '\n}\n')
    entry = PREFIX + ('39E0' if version == 102 else '3A10')
    return (f'#define BUZZ_IMAGE39_REQUEST_PROFILE {version}\n#define BUZZ_IMAGE39_ORACLE {entry}\n'
            + ''.join(declarations + bodies))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.write_text(oracle(args.reference.read_bytes()), encoding='utf-8')
