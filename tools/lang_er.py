# SPDX-License-Identifier: GPL-3.0-or-later
"""The translations of the page "Frame rate" (the settings page's own words are src/common/lang_data.cpp's).

  python tools/lang_er.py check          per language: texts without a translation, lines no longer used, format mistakes
  python tools/lang_er.py build          packs lang/<code>.txt into standalone/lang_er_data.cpp
  python tools/lang_er.py take FOLDER..  fills lang/<code>.txt from other folders of such files (the first that has a text wins)

The files' form (tools/lang.py): "> English text", then "= translation". A mod that bundles the FPS Unlock brings its own.
"""
import io
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import lang  # noqa: E402

LANG = os.path.join(ROOT, 'lang')
OUT = os.path.join(ROOT, 'standalone', 'lang_er_data.cpp')
SOURCES = ('src/er/framerate.cpp', 'standalone/product.h')


def shown():
    out = []
    for path in SOURCES:
        for text, _ in lang.extract_file(os.path.join(ROOT, path)):
            if lang.esc(text) not in out:
                out.append(lang.esc(text))
    return out


def pairs(folder, code):
    path = os.path.join(folder, code + '.txt')
    return lang.read_pairs(path)[0] if os.path.exists(path) else {}


def packed():
    out = '// Made by tools/lang_er.py build from lang/<code>.txt: do not edit.\n#include "lang.h"\n\nnamespace {\n\n'
    tail = ''
    for i, code in enumerate(lang.CODES):
        data = ''.join('> %s\n= %s\n' % p for p in pairs(LANG, code).items()).encode('utf-8')
        out += 'const unsigned char k%d[] = {' % i
        for at in range(0, len(data), 40):
            out += '\n    ' + ','.join(str(b) for b in data[at:at + 40]) + ','
        out += '0};\n\n'
        tail += '    {"%s", k%d, %du},\n' % (code, i, len(data))
    return out + '}  // namespace\n\nextern const LangBlob kFrameRateLang[];\nconst LangBlob kFrameRateLang[] = {\n' + tail + '    {nullptr, nullptr, 0u},\n};\n'


def check():
    where, bad = shown(), 0
    for code in lang.CODES:
        have = pairs(LANG, code)
        missing = [k for k in where if k not in have]
        unused = [k for k in have if k not in where]
        wrong = [k for k in where if k in have and lang.specs(k) != lang.specs(have[k])]
        bad += len(missing) + len(unused) + len(wrong)
        for what, keys in (('missing', missing), ('unused', unused), ('conversions differ', wrong)):
            for k in keys:
                print('%s: %s: %s' % (code, what, k[:110]))
    behind = not os.path.exists(OUT) or io.open(OUT, encoding='utf-8').read() != packed()
    if behind:
        print('standalone/lang_er_data.cpp is behind lang/ (run: tools/lang_er.py build)')
    print('translations: %d texts in %d languages, %d fault(s)' % (len(where), len(lang.CODES), bad))
    return 1 if bad or behind else 0


def take(folders):
    os.makedirs(LANG, exist_ok=True)
    for code in lang.CODES:
        have = {}
        for f in folders:
            for k, v in pairs(f, code).items():
                have.setdefault(k, v)
        with io.open(os.path.join(LANG, code + '.txt'), 'w', encoding='utf-8', newline='\n') as f:
            f.write('# Elden Ring FPS Unlock, %s. The form of these files: tools/lang_er.py.\n' % code)
            for k in shown():
                if k in have:
                    f.write('\n> %s\n= %s\n' % (k, have[k]))


if __name__ == '__main__':
    do = sys.argv[1] if len(sys.argv) > 1 else ''
    if do == 'check':
        sys.exit(check())
    if do == 'build':
        io.open(OUT, 'w', encoding='utf-8', newline='\n').write(packed())
    elif do == 'take':
        take(sys.argv[2:])
    else:
        print(__doc__)
