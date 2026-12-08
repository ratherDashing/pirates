"""Writes build/casefix/: symlinks for headers that the sources include under another letter case than the file
has on disk (Windows does not care; Linux does). Run after port.py prepare.

    python3 linux/tools/casefix.py [extra include dir ...]
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, 'build', 'casefix')
SOURCES = [os.path.join(ROOT, 'build', 'gamebryo', 'src'), os.path.join(ROOT, 'src')]
HEADER_DIRS = [os.path.join(ROOT, 'linux', 'compat', 'include')] + sys.argv[1:]

have = {}   # lower-case name -> path, for every header the build can reach by a plain name
for top in SOURCES:
    for dirpath, _, names in os.walk(top):
        for n in names:
            if n.lower().endswith(('.h', '.inl')):
                have.setdefault(n.lower(), os.path.join(dirpath, n))
for d in HEADER_DIRS:
    if os.path.isdir(d):
        for n in os.listdir(d):
            have.setdefault(n.lower(), os.path.join(d, n))

os.makedirs(OUT, exist_ok=True)
for n in os.listdir(OUT):
    os.unlink(os.path.join(OUT, n))
count = 0
for top in SOURCES:
    for dirpath, _, names in os.walk(top):
        for n in names:
            if not n.lower().endswith(('.h', '.inl', '.cpp')):
                continue
            text = open(os.path.join(dirpath, n), encoding='latin1').read()
            for inc in re.findall(r'^[ \t]*#[ \t]*include[ \t]*[<"]([^>"]+)[>"]', text, re.M):
                if '/' in inc or '\\' in inc:
                    continue
                real = have.get(inc.lower())
                if os.path.exists('/usr/include/' + inc):
                    continue
                if real and os.path.basename(real) != inc and not os.path.lexists(os.path.join(OUT, inc)):
                    os.symlink(real, os.path.join(OUT, inc))
                    count += 1
print('%d case fixes -> %s' % (count, OUT))
