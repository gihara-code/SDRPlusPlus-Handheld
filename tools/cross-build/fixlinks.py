#!/usr/bin/env python3
"""Torna relativos os links simbolicos absolutos de um sysroot.

Um sysroot extraido tem links como usr/lib/.../libm.so -> /lib/.../libm.so.6, que no
computador de build apontariam para fora do sysroot.

Uso: fixlinks.py <sysroot>
"""
import os
import posixpath
import sys


def relative_target(link_dir, target, root):
    """Alvo relativo para um link em link_dir que apontava para target (absoluto) dentro de root."""
    return posixpath.relpath(posixpath.join(root, target.lstrip('/')), link_dir)


def main(root):
    root = os.path.abspath(root)
    changed = 0
    for directory, dirs, files in os.walk(root):
        for name in dirs + files:
            path = os.path.join(directory, name)
            if not os.path.islink(path):
                continue
            target = os.readlink(path)
            if not os.path.isabs(target) or target.startswith(root + '/'):
                continue
            os.remove(path)
            os.symlink(relative_target(directory, target, root), path)
            changed += 1
    print('fixlinks: %d links ajustados em %s' % (changed, root))


if __name__ == '__main__':
    if len(sys.argv) != 2 or not os.path.isdir(sys.argv[1]):
        sys.exit(__doc__)
    main(sys.argv[1])
