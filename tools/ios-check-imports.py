#!/usr/bin/env python3
"""Checks that a program for iOS imports nothing iOS 6 lacks.

    python3 tools/ios-check-imports.py PROGRAM NM

dyld refuses to start a program one of whose imports no library has: on the
device that is a program that does not start, with no crash report. The SDK
the program is built with is iOS 9.3's, and the core's objects are compiled
for an iOS 9 triple (docs/IOS-ABI.md), so the compiler may reach for a function
that came later (__exp10 from pow(10, x), __sincos_stret from sin and cos of
one value) and the linker finds it.

Where tools/ios6-symbols.txt exists (every symbol iOS 6.1's shared libraries
export, taken from a device: tools/ios6-symbols.sh), every import must be in
it. Without it, the imports are checked against the functions known to have
come after iOS 6 (LATER below). Exit status 1 when one is found.
"""
import os
import subprocess
import sys

LATER = {
    # iOS 7
    '___exp10', '___exp10f', '___sincos_stret', '___sincosf_stret', '___sincospi_stret', '___sincospif_stret', '_memset_s',
    # iOS 8
    '_fdopendir', '_fstatat', '_openat', '_unlinkat', '_mkdirat', '_renameat', '_readlinkat', '_faccessat', '_fchmodat',
    '_fchownat', '_linkat', '_symlinkat', '__tlv_bootstrap', '_tlv_get_addr',
    # iOS 10
    '_clock_gettime', '_clock_gettime_nsec_np', '_clock_getres', '_clock_settime', '_mach_continuous_time', '___ulock_wait',
    '___ulock_wake', '_os_unfair_lock_lock', '_os_unfair_lock_unlock', '_getentropy', '_timingsafe_bcmp', '_os_log_create',
    '__os_log_impl', '_os_log_type_enabled',
    # later
    '____chkstk_darwin', '___chkstk_darwin',
}


def main():
    program, nm = sys.argv[1], sys.argv[2]
    out = subprocess.run([nm, '-u', program], capture_output=True, text=True, check=True).stdout.split()
    imports = sorted(set(s for s in out if s and not s.startswith('dyld_stub_binder')))
    known = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'ios6-symbols.txt')
    bad = []
    if os.path.exists(known):
        have = set(line.strip() for line in open(known, encoding='utf-8') if line.strip())
        bad = [s for s in imports if s not in have]
        how = 'iOS 6.1 exports (tools/ios6-symbols.txt)'
    else:
        bad = [s for s in imports if s in LATER]
        how = 'the functions known to have come after iOS 6'
    for s in bad:
        print('check-imports: %s imports %s, which iOS 6 does not have: dyld would refuse to start it' % (os.path.basename(program), s))
    print('check-imports: %d imports checked against %s: %s' % (len(imports), how, 'FAILED' if bad else 'ok'))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
