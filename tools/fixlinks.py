#!/usr/bin/env python3
"""Torna relativos os links absolutos de um sysroot.

Uso: fixlinks.py PASTA

No sysroot, "lib64 -> /usr/lib" apontaria para o sistema do PC; reescrito como
caminho relativo, o link continua dentro da pasta. Nada fora dela e tocado.
"""
import os
import sys


def main():
    if len(sys.argv) != 2 or not os.path.isdir(sys.argv[1]):
        sys.exit("uso: fixlinks.py PASTA")
    root = os.path.abspath(sys.argv[1])
    changed = 0
    for folder, dirs, files in os.walk(root):
        for name in dirs + files:
            path = os.path.join(folder, name)
            if not os.path.islink(path):
                continue
            target = os.readlink(path)
            if not target.startswith("/"):
                continue
            inside = os.path.normpath(root + "/" + target)
            os.unlink(path)
            os.symlink(os.path.relpath(inside, folder), path)
            changed += 1
    print("links corrigidos: %d" % changed)


if __name__ == "__main__":
    main()
