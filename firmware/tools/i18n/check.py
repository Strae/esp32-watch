#!/usr/bin/env python3
"""UI translations of the watch (components/pet_app/pet_i18n.h).

  python3 tools/i18n/check.py                 lists the keys found in the sources
  python3 tools/i18n/check.py lang/*.json     checks language files: missing and unknown
                                               keys, %-conversions that differ from the key
                                               (the firmware ignores those), glyphs the fonts
                                               lack
  python3 tools/i18n/check.py --chars ja.json  prints the characters of a file outside
                                               Latin-1 (for lv_font_conv --symbols)

Keys are the literals inside T("...") and N_("...") in components/ (C escapes resolved)."""
import json, re, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCES = ['components/pet_app', 'components/pet_game', 'components/maze_game']
CALL = re.compile(r'\b(?:T|N_)\(\s*"((?:[^"\\]|\\.)*)"\s*\)')
CONV = re.compile(r'%[-+ #0-9.*]*[lhzjt]*([a-zA-Z%])')
LATIN1 = set(range(0x20, 0x7F)) | set(range(0xA0, 0x100)) | {0x2026, 0x0A}


def c_unescape(s):
    return bytes(s, 'utf-8').decode('unicode_escape').encode('latin-1').decode('utf-8')


def keys():
    found = {}
    for d in SOURCES:
        for f in sorted((ROOT / d).glob('*.c')):
            text = f.read_text(encoding='utf-8')
            for m in CALL.finditer(text):
                k = c_unescape(m.group(1))
                found.setdefault(k, f'{f.name}:{text.count(chr(10), 0, m.start()) + 1}')
    return found


def convs(s):
    return ''.join(c for c in CONV.findall(s) if c != '%')


def check(path, ks):
    data = json.loads(Path(path).read_text(encoding='utf-8'))
    strings = data.get('strings', {})
    ok = True
    missing = [k for k in ks if k not in strings]
    unknown = [k for k in strings if k not in ks]
    bad = [k for k, v in strings.items() if v and convs(k) != convs(v)]
    empty = [k for k, v in strings.items() if not v]
    extra = sorted({c for v in strings.values() for c in v if ord(c) not in LATIN1})
    print(f'{path}: {data.get("name", "?")}, {len(strings)} texts, {len(missing)} missing, '
          f'{len(unknown)} unknown, {len(bad)} with wrong %-conversions, {len(empty)} empty')
    for k in missing[:20]:
        print(f'  missing: {k!r} ({ks[k]})')
    for k in unknown[:20]:
        print(f'  unknown: {k!r}')
    for k in bad:
        print(f'  WRONG %: {k!r} -> {strings[k]!r}')
        ok = False
    if extra and not data.get('font'):
        print(f'  {len(extra)} characters outside Latin-1 and no "font": they would not show')
        ok = False
    return ok and not missing


def main():
    args = sys.argv[1:]
    if args[:1] == ['--chars']:
        data = json.loads(Path(args[1]).read_text(encoding='utf-8'))
        chars = sorted({c for v in data['strings'].values() for c in v if ord(c) not in LATIN1})
        print(''.join(chars))
        return
    ks = keys()
    if not args:
        for k, where in ks.items():
            print(f'{where}\t{json.dumps(k, ensure_ascii=False)}')
        print(f'{len(ks)} keys', file=sys.stderr)
        return
    files = [p for p in args if Path(p).name != 'config.json']
    sys.exit(0 if all([check(p, ks) for p in files]) else 1)


main()
