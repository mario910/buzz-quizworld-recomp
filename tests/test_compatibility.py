"""Fast checks for release defaults and coverage, without game files."""
from collections import Counter
import json
from pathlib import Path
import re
import unittest
import xml.etree.ElementTree as ET

from launcher.game_profiles import PROFILES, UPDATE_102_LANGUAGES, identify

ROOT = Path(__file__).resolve().parents[1]
UI = set("en pl de fr it es nl pt sv da no fi ru cs el hr".split())
MENU = UI | set("pt-BR hu tr uk ja ko zh".split())
LITERAL = r'"(?:[^"\\]|\\.)*"'
PLACEHOLDER = re.compile(r'%L?(?:\d+|n)')


def text(path):
    return (ROOT / path).read_text(encoding="utf-8-sig")


def literal_keys(app):
    """Collect literal T and Qt translate calls, including concatenated strings."""
    expression = r'((?:' + LITERAL + r'\s*)+)'
    for path in (ROOT / app / 'src').rglob('*'):
        if path.suffix not in ('.cpp', '.h'):
            continue
        code = text(path)
        helper = re.search(r'\bT\(const char\s*\*\s*\w+\)\s*\{\s*return\s+'
                           r'QCoreApplication::translate\("([^"]+)"', code)
        calls = re.findall(r'\b(?:QCoreApplication|QApplication)::translate\(\s*"([^"]+)"\s*,\s*'
                           + expression + r'[,)]', code)
        if helper:
            calls.extend((helper[1], expr) for expr in re.findall(r'\bT\(\s*' + expression + r'\)', code))
        for context, expr in calls:
            yield context, ''.join(json.loads(s) for s in re.findall(LITERAL, expr))


class Coverage(unittest.TestCase):
    def test_ui_registries(self):
        for path, anchor in [('studio/src/localization.cpp', 'list = {'),
                             ('preparation/src/wizard.cpp', 'interfaceLanguages[] = {')]:
            block = text(path).split(anchor, 1)[1].split('};', 1)[0]
            self.assertCountEqual(re.findall(r'[{]\s*"([^"]+)"', block), UI, path)

    def test_qt(self):
        for app, prefix, source in [('studio', 'studio', 'pl'), ('preparation', 'buzzsetup', 'en')]:
            files = sorted((ROOT / app / 'i18n').glob(prefix + '_*.ts'))
            self.assertEqual({p.stem.split('_', 1)[1] for p in files}, UI - {source})
            reference = None
            literals = set(literal_keys(app))
            for path in files:
                keys = set()
                active = set()
                for ctx in ET.parse(path).findall('context'):
                    for msg in ctx.findall('message'):
                        src = msg.findtext('source')
                        key = (ctx.findtext('name'), src)
                        label = f'{path.name}: {key!r}'
                        tr = msg.find('translation')
                        self.assertIsNotNone(tr, label)
                        keys.add(key)
                        if tr.get('type') in ('obsolete', 'vanished'):
                            continue
                        self.assertNotEqual(tr.get('type'), 'unfinished', label)
                        for form in tr.findall('numerusform') or [tr]:
                            value = form.text or ''
                            self.assertTrue(value.strip(), label)
                            self.assertEqual(Counter(PLACEHOLDER.findall(src)),
                                             Counter(PLACEHOLDER.findall(value)), label)
                            self.assertEqual(src.count('\n'), value.count('\n'), label)
                        active.add(key)
                self.assertTrue(keys, path)
                if reference is None:
                    reference = keys
                self.assertEqual(keys, reference, path.name)
                missing = literals - active
                self.assertFalse(missing, f'{path.name}: missing translations: {sorted(missing)}')

    def test_menu_and_voice_languages(self):
        header = text('port/mod_strings.h')
        columns = re.findall(r'const char\s*\*\s*(\w+);', header.split('tabs()')[0])
        self.assertIn('code', columns)
        languages = []
        english = None
        table = header.split('Strings catalog[] = {')[1].split('};')[0]
        for row in re.findall(r'\{(.*?)\},', table, re.S):
            values = [json.loads(v) for v in re.findall(LITERAL, row)]
            self.assertEqual(len(values), len(columns), values[:1])
            if english is None:
                self.assertEqual(values[0], 'en')
                english = dict(zip(columns, values))
            languages.append(values[0])
            for key, value in zip(columns, values):
                self.assertTrue(value.strip(), f'{values[0]}.{key}')
                self.assertCountEqual(PLACEHOLDER.findall(value), PLACEHOLDER.findall(english[key]),
                                      f'{values[0]}.{key}')
        self.assertCountEqual(languages, MENU)
        manifest = json.loads(text('mods/classic-rounds/manifest.json'))
        presentation = manifest['presentation']
        discs, reactions = presentation['discs'], presentation['reactions']
        self.assertCountEqual(discs, manifest['provides'])
        self.assertGreaterEqual(len(discs), 9)
        self.assertEqual(len(discs), len(set(discs)))
        self.assertGreaterEqual(len(reactions), 16)
        self.assertEqual(len(reactions), len(set(reactions)))
        cue_count = len(discs) + len(reactions)
        voices = MENU | {'en-AU', 'en-IE', 'en-US'}
        seen = []
        cursor = 0
        for line in text('mods/classic-rounds/clips.tsv').splitlines():
            locale, number, offset, length, title = line.split('\t')
            seen.append((locale, int(number)))
            self.assertEqual(int(offset), cursor, line)
            self.assertGreater(int(length), 0, line)
            cursor += int(length)
            if int(number) <= len(discs):
                self.assertTrue(title.strip(), line)
        self.assertEqual(cursor, (ROOT / "mods/classic-rounds/rounds.adpcm").stat().st_size)
        self.assertCountEqual(seen, [(lang, n) for lang in voices for n in range(1, cue_count + 1)])

    def test_editions(self):
        titles = set('BCES00647 BCES00644 BCES00645 BCES00440 BCES00646 BCUS98209'.split())
        self.assertEqual(set(UPDATE_102_LANGUAGES), titles)
        rows = re.findall(r'\{"([A-Z]{4}\d{5})",\s*\{([^}]+)\}\}', text('port/mod_resources.h'))
        self.assertCountEqual([title for title, _ in rows], titles)
        for title, values in rows:
            self.assertCountEqual(re.findall(r'"([A-Z]{3})"', values), UPDATE_102_LANGUAGES[title], title)
        self.assertCountEqual([p.key for p in PROFILES],
                              [t.lower() + suffix for t in titles for suffix in ('-disc', '-102')])
        required = set('NativeSpuFloat NativeCompletion NativeImage40 NativeImage39 NativeImage36 '
                       'ResultGuardFP StageF NativeImage7 MStreamModules'.split())
        for p in PROFILES:
            with self.subTest(profile=p.key):
                self.assertTrue(p.buildable)
                self.assertEqual(p.key.split('-')[0], p.title_id.lower())
                self.assertEqual(identify(p.title_id, p.elf_sha256), p)
                disc = p.key.endswith('-disc')
                family = 'quizworld-us100' if p.title_id.startswith('BCUS') else 'quizworld-eu100'
                self.assertEqual(p.adapter_family, family if disc else 'quizworld-102-verified')
                for name in required:
                    self.assertIs(p.compiler_options().get(name), True, name)
                recipe = json.loads(text(f'android/module-recipes/{p.adapter_family}.json'))
                self.assertEqual((recipe['family'], recipe['elf_sha256']), (p.adapter_family, p.elf_sha256))
                self.assertTrue(recipe['flag_sets'])
                for flags in recipe['flag_sets']:
                    self.assertEqual([x for x in flags if x.startswith('-O')][-1:], ['-O2'])
                    self.assertIn('-DBUZZ_ANDROID_GAME_MODULE=1', flags)
                    self.assertIn(f'-DBUZZ_DISC_COMPLETION={int(disc)}', flags)

    def test_release_defaults(self):
        rows = re.findall(r'^X\((\w+),\s*"([^"]+)"\)', text('port/runtime_defaults.inc'), re.M)
        defaults = dict(rows)
        self.assertEqual(len(rows), len(defaults))
        for name in ('BUZZ_STAGEF', 'BUZZ_GEOMETRY_JOB', 'BUZZ_ANIMATION_JOB',
                     'PS3RECOMP_VK_TEXTURE_REUSE', 'PS3RECOMP_VK_DRAW_RING'):
            self.assertEqual(defaults.get(name), '1', name)
        self.assertEqual(defaults.get('BUZZ_NATIVE_COMPLETION'), '2')
        self.assertEqual(defaults.get('PS3RECOMP_VK_PRESENT_READBACK'), '0')
        release = text('tools/android/build-release.sh')
        self.assertIn('android/profiles/mobile-cpu.properties', release)
        self.assertIn('"${profile[@]}"', release)
        mobile = dict(re.findall(r'^(buzz\w+)=(\S+)', text('android/profiles/mobile-cpu.properties'), re.M))
        for name in ('buzzGeometryMobileKernels', 'buzzNeonAudioDsp', 'buzzNeonVideoIdct',
                     'buzzNativeImage39Bounds', 'buzzNativeImage39Request', 'buzzSpuRecords'):
            self.assertEqual(mobile.get(name), 'true', name)
        self.assertEqual(mobile.get('buzzAnimationJob'), '1')
        self.assertEqual(mobile.get('buzzNativeOptimization'), '2')
