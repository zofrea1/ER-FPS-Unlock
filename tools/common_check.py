# SPDX-License-Identifier: GPL-3.0-or-later
"""src/common is the FPS Unlock for Dark Souls 1's, unchanged: python tools/common_check.py PATH-OF-THAT-REPOSITORY says which files differ."""
import os
import sys

HERE = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'src', 'common')
FROM_DSR = ('extension.h', 'overlay.h', 'remote.h', 'settingsmenu.h')


def text(path):
    with open(path, encoding='utf-8', newline='') as f:
        return f.read().replace('\r\n', '\n')


bad = 0
for name in sorted(os.listdir(HERE)):
    if name == 'LICENSE':
        continue
    there = os.path.join(sys.argv[1], 'src', 'dsr' if name in FROM_DSR else 'common', name)
    if not os.path.exists(there) or text(there) != text(os.path.join(HERE, name)):
        print('differs: src/common/%s and %s' % (name, there))
        bad += 1
print('src/common: %s' % ('%d file(s) differ' % bad if bad else 'the same'))
sys.exit(1 if bad else 0)
