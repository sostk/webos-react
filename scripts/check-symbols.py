#!/usr/bin/env python3
"""check-symbols.py LIBDIR BINARY...: will these binaries load on a firmware?

LIBDIR holds that firmware's shared libraries (scripts/beanjar/firmware-libs.sh copies them out of
a Beanjar VM). Every library a binary names (NEEDED) must be there, unless it is one of the
binaries themselves (the modules' libNitroModules.so), and every symbol it imports must be
defined by one of them, at the version it asks for (memcpy@GLIBC_2.4). Weak imports may be
missing (the code checks for them). Exit status 1 if anything is missing.
"""
import os
import re
import subprocess
import sys

READELF = os.environ.get('READELF') or os.path.expanduser(
    '~/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot/bin/arm-webos-linux-gnueabi-readelf')
# Num: Value Size Type Bind Vis Ndx Name; Type may be "<OS specific>: 10" (an IFUNC: glibc's
# clock_gettime in librt on webOS 2-3.5)
SYM = re.compile(r'^\s*\d+:\s+[0-9a-f]+\s+\d+\s+(.+?)\s+(GLOBAL|WEAK|LOCAL|UNIQUE|<[^>]+>)\s+\w+\s+(\w+)\s+(\S+)')


def readelf(*args):
    return subprocess.run([READELF, '-W', *args], capture_output=True, text=True, check=True).stdout


def needed(path):
    return re.findall(r'\(NEEDED\).*\[(.+?)\]', readelf('-d', path))


def symbols(path):
    """(imports: [(name, version or None, weak)], exports: {name: set(versions, None = unversioned)})"""
    imports, exports = [], {}
    for line in readelf('--dyn-syms', path).splitlines():
        m = SYM.match(line)
        if not m:
            continue
        typ, bind, ndx, name = m.groups()
        name = name.split(' (')[0]
        base, _, ver = name.replace('@@', '@').partition('@')
        if ndx == 'UND':
            if base:
                imports.append((base, ver or None, bind == 'WEAK'))
        elif typ != 'SECTION' and base:
            exports.setdefault(base, set()).add(ver or None)
    return imports, exports


def main():
    libdir, binaries = sys.argv[1], sys.argv[2:]
    ours = {os.path.basename(b): b for b in binaries}
    cache = {}
    failed = 0
    for binary in binaries:
        imports, _ = symbols(binary)
        libs, missing_libs = [], []
        for lib in needed(binary):
            path = ours.get(lib) or os.path.join(libdir, lib)
            if os.path.exists(path):
                libs.append(path)
            else:
                missing_libs.append(lib)
        for path in libs:
            if path not in cache:
                cache[path] = symbols(path)[1]
        missing = []
        for name, ver, weak in imports:
            ok = any(name in cache[p] and (ver is None or ver in cache[p][name]) for p in libs)
            if not ok and not weak:
                missing.append(f'{name}@{ver}' if ver else name)
        status = 'ok' if not missing and not missing_libs else 'MISSING'
        print(f'{os.path.basename(binary)}: {status} ({len(imports)} imports from {len(libs)} libraries)')
        for lib in missing_libs:
            print(f'  library not found: {lib}')
        for sym in sorted(set(missing)):
            print(f'  symbol not found: {sym}')
        failed |= bool(missing or missing_libs)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
