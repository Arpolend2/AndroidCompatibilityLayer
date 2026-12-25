#!/usr/bin/env python3
"""
Boot classes changed in their bytecode for ART, which cannot change a class as it loads as Megler's runtime does
(tools/android9-art-boot.sh builds them into megler-art-boot.jar, ahead of the files they come from on ART's boot class
path). Each is the system image's own class, read out of its DEX file (tools/dexasm.py's listing turned back into smali,
checked to assemble to the same code), changed, and assembled into one DEX file. Annotations and debug information are
not kept.

  com.android.org.conscrypt.Platform  (conscrypt) -- setSSLParameters and getSSLParameters copy the application
      protocols too: ALPN through javax.net.ssl.SSLParameters (extend_ssl_parameters in core/src/dvm/mg_dvm_art.c).
  android.icu.util.MeasureUnit  (core-libart) -- the methods of an object that megler.members.android.icu.util.MeasureUnit
      adds (core/framework-overlay/megler/members; "methods a boot class lacks" in core/src/dvm/mg_dvm_class.c), each
      calling the framework's static method through reflection: the boot class path does not see the framework.

    boot-classes.py BOOT_DEX_FOLDER OUT.dex
"""
import contextlib
import io
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import dexasm  # noqa: E402

PARAMS = 'Ljavax/net/ssl/SSLParameters;'
IMPL = 'Lcom/android/org/conscrypt/SSLParametersImpl;'


def listing(dex, cls):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        dexasm.dump_dex(dex, True, cls, True)
    text = out.getvalue().splitlines()
    if not text:
        sys.exit('boot-classes: no class %s' % cls)
    return text


def to_smali(lines):
    """The listing as smali: a label at every instruction's offset (and the code's end), the catches by label."""
    out, method, body, ends = [], None, [], 0
    for line in lines:
        if ' = ?unsupported' in line:
            sys.exit('boot-classes: a static value the listing cannot write: %s' % line)
        if line.startswith('.method'):
            method, body, ends = line, [], 0
            continue
        if method is None:
            out.append(line)
            continue
        if line.startswith('.end method'):
            out.append(method)
            out.extend(body)
            if body:
                out.append(':L%d' % ends)
                out.append('    nop')
            out.append(line)
            method = None
            continue
        m = re.match(r'\s*\.registers (\d+)\s*#\s*ins (\d+), outs \d+, (\d+) code units', line)
        if m:
            body.append('    .registers %s' % m.group(1))
            ends = int(m.group(3))
            continue
        m = re.match(r'(\s*\.catch(?:all)?(?: \S+)?) \{(\d+) \.\. (\d+)\} :L(\d+)$', line)
        if m:
            body.append('%s {:L%s .. :L%s} :L%s' % m.groups())
            continue
        m = re.match(r'\s*(\d+): (.*)$', line)
        if m:
            body.append(':L%s' % m.group(1))
            body.append('    ' + m.group(2).rstrip())
            continue
        body.append(line)
    return out


def assemble(name, smali, work):
    path = work / (name.strip('L;').replace('/', '.') + '.smali')
    path.write_text('\n'.join(smali) + '\n', encoding='utf-8')
    return dexasm.parse_smali(str(path), path.read_text(encoding='utf-8'))


def comparable(lines):
    return [l for l in lines if not l.startswith('    .registers') and '.catch' not in l and not re.match(r'\s*\d+: nop\s*$', l)]


def copied(dex, cls, work):
    """The class as smali, after checking that the smali assembles to what the DEX file has."""
    plain = to_smali(listing(dex, cls))
    again = dexasm.build_dex([assemble(cls, plain, work)])
    a, b = comparable(listing(dex, cls)), comparable(listing(again, cls))
    if a != b:
        for x, y in zip(a, b):
            if x != y:
                sys.exit('boot-classes: %s does not survive the round trip:\n  %s\n  %s' % (cls, x, y))
        sys.exit('boot-classes: %s does not survive the round trip (%d lines, %d)' % (cls, len(a), len(b)))
    return plain


def platform_alpn(smali):
    """Before each return-void of setSSLParameters and getSSLParameters (two of each): the protocols copied, if any."""
    out, which, regs, n = [], None, 0, 0
    for line in smali:
        if line.startswith('.method'):
            which = None
            for name, setter in (('setSSLParameters', True), ('getSSLParameters', False)):
                if ' %s(%s%s' % (name, PARAMS, IMPL) in line:
                    which = setter
        elif line.startswith('    .registers') and which is not None:
            regs = int(line.split()[1])
        elif line.strip() == 'return-void' and which is not None:
            params, impl = 'v%d' % (regs - 3), 'v%d' % (regs - 2)
            n += 1
            skip = ':Lmegler%d' % n
            src, dst = (params, impl) if which else (impl, params)
            src_cls, dst_cls = (PARAMS, IMPL) if which else (IMPL, PARAMS)
            out += ['    invoke-virtual {%s}, %s->getApplicationProtocols()[Ljava/lang/String;' % (src, src_cls),
                    '    move-result-object v0',
                    '    if-eqz v0, %s' % skip,
                    '    invoke-virtual {%s, v0}, %s->setApplicationProtocols([Ljava/lang/String;)V' % (dst, dst_cls),
                    skip]
        out.append(line)
    if n != 4:
        sys.exit('boot-classes: %d returns of Platform\'s four methods found, not 4' % n)
    return out


def member(cls, name, params, ret):
    """A method of cls's objects that calls megler.members.<cls>'s static name(cls, params...) through reflection. The
    parameters and the result are references (or the result void): the members classes have no other."""
    if any(p[0] not in 'L[' for p in params) or ret[0] not in 'L[V':
        sys.exit('boot-classes: %s.%s: only references are passed here' % (cls, name))
    members = 'megler.members.' + cls[1:-1].replace('/', '.')
    n = len(params) + 1
    locals_ = 6
    this = 'v%d' % locals_
    lines = ['.method public %s(%s)%s' % (name, ''.join(params), ret),
             '    .registers %d' % (locals_ + n),
             '    const-string v0, "%s"' % members,
             '    const/4 v1, 1',
             '    invoke-static {}, Ljava/lang/ClassLoader;->getSystemClassLoader()Ljava/lang/ClassLoader;',
             '    move-result-object v2',
             '    invoke-static {v0, v1, v2}, Ljava/lang/Class;->forName(Ljava/lang/String;ZLjava/lang/ClassLoader;)Ljava/lang/Class;',
             '    move-result-object v0',
             '    const-string v1, "%s"' % name,
             '    const/16 v2, %d' % n,
             '    new-array v3, v2, [Ljava/lang/Class;',
             '    new-array v4, v2, [Ljava/lang/Object;']
    for i, t in enumerate([cls] + params):
        lines += ['    const/16 v2, %d' % i,
                  '    const-class v5, %s' % t,
                  '    aput-object v5, v3, v2',
                  '    aput-object v%d, v4, v2' % (locals_ + i)]
    lines += ['    invoke-virtual {v0, v1, v3}, Ljava/lang/Class;->getMethod(Ljava/lang/String;[Ljava/lang/Class;)Ljava/lang/reflect/Method;',
              '    move-result-object v0',
              '    const/4 v1, 0',
              ':Ltry',
              '    invoke-virtual {v0, v1, v4}, Ljava/lang/reflect/Method;->invoke(Ljava/lang/Object;[Ljava/lang/Object;)Ljava/lang/Object;',
              ':Ltried',
              '    move-result-object v0']
    lines += ['    return-void'] if ret == 'V' else ['    check-cast v0, %s' % ret, '    return-object v0']
    # (what the method threw, as it threw it)
    lines += [':Lthrew',
              '    move-exception v0',
              '    invoke-virtual {v0}, Ljava/lang/reflect/InvocationTargetException;->getCause()Ljava/lang/Throwable;',
              '    move-result-object v0',
              '    throw v0',
              '    .catch Ljava/lang/reflect/InvocationTargetException; {:Ltry .. :Ltried} :Lthrew',
              '.end method']
    del this
    return lines


def main():
    boot, target = Path(sys.argv[1]), Path(sys.argv[2])
    work = target.parent / 'boot-classes'
    work.mkdir(parents=True, exist_ok=True)
    classes = []
    conscrypt = (boot / 'conscrypt.dex').read_bytes()
    classes.append(assemble('Platform', platform_alpn(copied(conscrypt, 'Lcom/android/org/conscrypt/Platform;', work)), work))
    libart = (boot / 'core-libart.dex').read_bytes()
    mu = 'Landroid/icu/util/MeasureUnit;'
    smali = copied(libart, mu, work)
    classes.append(assemble(mu, smali + member(mu, 'getIdentifier', [], 'Ljava/lang/String;'), work))
    out = dexasm.build_dex(classes)
    if b'Landroid/icu/number/' in out:
        # (core-libart's android.icu.number is renamed in ART's copy: tools/android9-art-run.sh, own_icu_number)
        sys.exit('boot-classes: the classes name android.icu.number, which ART\'s core-libart has renamed')
    dexasm.check_dex(out, str(target))
    target.write_bytes(out)
    print('boot-classes: %s, %d classes, %d bytes' % (target, len(classes), len(out)))


if __name__ == '__main__':
    main()
