"""The engine's Linux changes, kept as a patch on top of third_party/gamebryo-1.2.2/port.patch.

    python3 linux/tools/enginepatch.py apply   after tools/gamebryo/port.py prepare: patch build/gamebryo/src
    python3 linux/tools/enginepatch.py save    rewrite linux/gamebryo-linux.patch from build/gamebryo/src
"""
import os, shutil, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'gamebryo'))
import port  # noqa: E402

PATCH = os.path.join(ROOT, 'linux', 'gamebryo-linux.patch')


def save():
    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, 'build')) as temp:
        base = os.path.join(temp, 'a')
        for lib, (sub, _) in port.LIBS.items():
            shutil.copytree(os.path.join(port.PRISTINE, *sub.split('/')), os.path.join(base, *sub.split('/')),
                            ignore=shutil.ignore_patterns('PS2'))
        subprocess.run(['git', 'apply', '--whitespace=nowarn', '-p1', '--directory',
                        os.path.relpath(base, ROOT), port.PATCH], cwd=ROOT, check=True)
        os.symlink(port.WORK, os.path.join(temp, 'b'))
        r = subprocess.run(['git', 'diff', '--no-index', '--no-color', '--binary', 'a', 'b/'], cwd=temp,
                           capture_output=True)
        open(PATCH, 'wb').write(r.stdout)
        print('%d files -> %s' % (r.stdout.count(b'\ndiff --git') + r.stdout.startswith(b'diff --git'), PATCH))


def apply():
    subprocess.run(['git', 'apply', '--whitespace=nowarn', '-p2', '--directory',
                    os.path.relpath(port.WORK, ROOT), PATCH], cwd=ROOT, check=True)
    print('applied %s' % PATCH)


{'save': save, 'apply': apply}[sys.argv[1]]()
