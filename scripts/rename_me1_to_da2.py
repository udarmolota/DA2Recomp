"""One-pass rename of a fresh copy of ME1Recomp's sources into DA2Recomp's names
(adapted from ME1Recomp's scripts/rename_sod_to_me1.py, itself from SoDRecomp's rename_dao_to_sod.py).

Identifiers only: ME1Recomp -> DA2Recomp, ME1_x -> DA2_x, Me1<Upper>x -> Da2..., me1_x -> da2_x,
me1<Upper>x -> da2..., the me1 namespace, me1-<target> CMake targets, and file and folder names
built the same way. Shared Xenia names (dao_*, DAO_*) are untouched. Prose saying "ME1" or
"Mass Effect" stays and is rewritten by hand.

usage: rename_me1_to_da2.py <folder>      (run once, on the fresh copy)
"""
import os
import re
import sys

TEXT = {'.c', '.cc', '.cpp', '.h', '.hpp', '.inl', '.hlsl', '.hlsli', '.xesl', '.xesli', '.txt', '.cmake',
        '.py', '.rc', '.md', '.in', '.json', '.toml', '.manifest'}

RULES = [
    (re.compile(r'ME1Recomp'), 'DA2Recomp'),
    (re.compile(r'me1recomp'), 'da2recomp'),
    (re.compile(r'\bME1_(?=\w)'), 'DA2_'),
    (re.compile(r'\bMe1(?=[A-Z])'), 'Da2'),
    (re.compile(r'\bme1_(?=\w)'), 'da2_'),
    (re.compile(r'\bme1(?=[A-Z])'), 'da2'),
    (re.compile(r'\bme1-(?=[a-z0-9])'), 'da2-'),
    (re.compile(r'\bme1\b'), 'da2'),
]


def rename(text):
    for pattern, repl in RULES:
        text = pattern.sub(repl, text)
    return text


def main():
    root = sys.argv[1]
    changed_files = renamed = 0
    # Contents first, then names (deepest paths first so parents rename last).
    for dirpath, _, files in os.walk(root):
        for name in files:
            if os.path.splitext(name)[1].lower() not in TEXT and name != 'CMakeLists.txt':
                continue
            path = os.path.join(dirpath, name)
            if os.sep + 'thirdparty' + os.sep in path or name.startswith('rename_'):
                continue  # SDL, antilag2, lmxxf-nr: not ours
            raw = open(path, 'rb').read()
            try:
                text = raw.decode('utf-8')
            except UnicodeDecodeError:
                continue
            new = rename(text)
            if new != text:
                open(path, 'wb').write(new.encode('utf-8'))
                changed_files += 1
    for dirpath, dirs, files in os.walk(root, topdown=False):
        if os.sep + 'thirdparty' in dirpath:
            continue
        for name in files + dirs:
            new = rename(name)
            if new != name:
                os.rename(os.path.join(dirpath, name), os.path.join(dirpath, new))
                renamed += 1
    print(f'{changed_files} files rewritten, {renamed} files/folders renamed')


if __name__ == '__main__':
    main()
