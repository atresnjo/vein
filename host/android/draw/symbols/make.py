# Writes VeinImageSymbols.java: which icon shows a symbol, and the icons' paths.
# usage: python3 -I make.py symbol_names.cpp symbol_paths.cpp VeinImageSymbols.java
# The two .cpp files are those of host/win/picture. Their signs of Segoe become the icons of segoe_rows.txt.
import os, re, sys

here = os.path.dirname(os.path.abspath(__file__))
ROW = re.compile(r'\{"((?:[^"\\]|\\.)*)",\s*"((?:[^"\\]|\\.)*)"\}')

def rows(path):
    with open(path, encoding='utf-8') as f:
        return ROW.findall(f.read())
def table(name):
    with open(os.path.join(here, name), encoding='utf-8') as f:
        return dict(line.rstrip('\n').split('\t') for line in f if '\t' in line)

names, paths = rows(sys.argv[1]), dict(rows(sys.argv[2]))
signs = table('segoe_rows.txt')
paths.update((k, v) for k, v in table('extra_paths.txt').items() if k not in paths)

out = []
for name, how in names:
    if re.fullmatch(r'[0-9A-F]{4,5}', how):
        if how not in signs:
            sys.exit('no icon for the sign %s of %s' % (how, name))
        how = signs[how]
    if how[0] not in "='" and how not in paths:
        sys.exit('no path for %s of %s' % (how, name))
    out.append((name, how))
# Those symbol.cpp and symbol_make.cpp ask for by themselves count as used, too.
used = {how for _, how in out if how[0] not in "='"}

def switch(what, all_rows, doc):
    parts, size = [], 400
    for i in range(0, len(all_rows), size):
        body = ''.join('            case "%s": return "%s";\n' % r for r in all_rows[i:i + size])
        parts.append('    private static String %s%d(String n) {\n        switch (n) {\n%s            default: return null;\n        }\n    }\n' % (what, i // size, body))
    chain = '        String s = %s0(n);\n' % what + ''.join('        if (s == null) s = %s%d(n);\n' % (what, i) for i in range(1, len(parts)))
    return '    /** %s */\n    static String %s(String n) {\n%s        return s;\n    }\n%s' % (doc, what, chain, ''.join(parts))

with open(sys.argv[3], 'w', encoding='utf-8') as f:
    f.write('// Adapted from other work and changed; see THIRD_PARTY.md. Written by host/android/draw/symbols/make.py.\n'
            'package io.github.atresnjo.vein;\n\n'
            '/** Which icon shows a symbol of SF Symbols, by its name, and the paths of the icons on a square of 1200. A text is read when it is asked for. */\n'
            'final class VeinImageSymbols {\n    private VeinImageSymbols() {}\n\n')
    f.write(switch('row', sorted(out), 'How a symbol is shown: a path by its name, a letter after a quote, or after `=` another name, and how it is changed. Null for one not here.'))
    f.write('\n')
    f.write(switch('path', sorted(paths.items()), 'A path of an icon, `NAME:r` regular or `NAME:f` filled; null for one not here.'))
    f.write('}\n')
print(len(out), 'symbols,', len(paths), 'paths,', len(set(paths) - used), 'not in a row of their own')
