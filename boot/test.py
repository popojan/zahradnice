#!/usr/bin/env python3
"""The engine on UEFI against the engine on Linux: same program, seed and keys,
same trace and same screen, byte for byte. Runs in QEMU.

    python3 test.py [program ...]      from the repository; default: a mixed bag
"""
import os, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(HERE)
QEMU = os.environ.get('QEMU', 'qemu-system-x86_64')
OVMF = os.environ.get('OVMF', '/usr/share/edk2/ovmf')
STEPS = 3000
CASES = [                               # program, keys
    ('programs/index.cfg', 'TTTTTTTTsswTBTeTTTTTTTTTsTBq' * 5),         # from menu to menu
    ('programs/games/snake/index.cfg', 'T' * 40 + 'dBTBTBTsBTBTaBTBTwBT' * 90),
    ('programs/games/tetris/index.cfg', 'T' * 40 + 'TBTaTBdTBwTBsT' * 200),
    ('programs/games/plosinovka.cfg', 'TMTMdTMwTM' * 200),
    ('programs/games/mines.cfg', 'TTTTTTTTTTdsdsewe' * 40),
    ('programs/living/ants.cfg', 'T' * 3000),
    ('programs/living/petri.cfg', 'iTeop' * 600),
    ('programs/math/sandpile.cfg', 'T' * 3000),
    ('demos/05-weights.cfg', 'T' * 500 + 'M' * 200),
    ('demos/nihao.cfg', 'TTTTT'),
]


def sh(*args, **kw):
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **kw).stdout


def main():
    cases = [(p, 'TMB' * 400) for p in sys.argv[1:]] or [c for c in CASES if os.path.exists(f'{TOP}/{c[0]}')]
    with tempfile.TemporaryDirectory(dir=os.environ.get('TMPDIR', '/var/tmp')) as d:
        lines = []
        for i, (program, keys) in enumerate(cases):
            open(f'{d}/{i}.key', 'w').write(keys)
            lines.append(f'{program} --seed {i + 7} --screen 25,80 --max-steps {STEPS} '
                         f'--input @{i}.key --trace {i}.trc --dump-screen {i}.txt')
        open(f'{d}/boot.args', 'w').write('\n'.join(lines + ['poweroff', '']))
        image = f'{d}/stick.img'
        subprocess.run(['truncate', '-s', '64M', image], check=True)
        sh('mformat', '-i', image, '-F', '::')
        sh('mmd', '-i', image, '::/EFI', '::/EFI/BOOT')
        sh('mcopy', '-i', image, f'{HERE}/build/headless.efi', '::/EFI/BOOT/BOOTX64.EFI')
        sh('mcopy', '-i', image, f'{d}/boot.args', *[f'{d}/{i}.key' for i in range(len(cases))], '::/')
        files = sh('git', 'ls-files', '-z', '--', 'programs/*.cfg', 'demos/*.cfg', cwd=TOP).decode().split('\0')
        tree = f'{d}/tree'
        os.mkdir(tree)
        subprocess.run(['xargs', '-0', 'cp', '--parents', '-t', tree], cwd=TOP, check=True,
                       input='\0'.join(f for f in files if f and 'sokoban' not in f).encode())
        sh('mcopy', '-s', '-i', image, f'{tree}/programs', f'{tree}/demos', '::/')
        sh('cp', f'{OVMF}/OVMF_VARS.fd', f'{d}/vars.fd')
        began = time.time()
        qemu = subprocess.Popen([QEMU, '-machine', 'q35', '-cpu', 'max', '-accel', 'kvm,kernel-irqchip=split', '-accel', 'tcg', '-m', '256',
                              '-nic', 'none', '-display', 'none', '-serial', f'file:{d}/serial', '-no-reboot',
                              '-drive', f'if=pflash,format=raw,readonly=on,file={OVMF}/OVMF_CODE.fd',
                              '-drive', f'if=pflash,format=raw,file={d}/vars.fd',
                              '-drive', f'format=raw,file={image}'],
                             stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        try:
            out = qemu.communicate(timeout=25)[0]
        except subprocess.TimeoutExpired:
            qemu.kill()
            out = qemu.communicate()[0]
            print('FAIL boot/hangs')
        print(f'QEMU ran {time.time() - began:.1f} s')
        bad = qemu.returncode != 0
        for i, (line, (program, _)) in enumerate(zip(lines, cases)):
            args = line.replace(f'@{i}.key', f'@{d}/{i}.key').replace(f'{i}.trc', f'{d}/want.trc').replace(f'{i}.txt', f'{d}/want.txt')
            subprocess.run([f'{TOP}/zahradnice-headless', *args.split()], cwd=TOP, stderr=subprocess.DEVNULL)
            for kind in 'trc', 'txt':
                want = open(f'{d}/want.{kind}', 'rb').read()
                got = subprocess.run(['mtype', '-i', image, f'::/{i}.{kind}'], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout
                ok = got == want and want
                bad += not ok
                print('PASS' if ok else 'FAIL', f'boot/{program}', f'{kind} {len(want)} bytes, {want.count(10)} lines')
                if not ok:
                    a, b = want.split(b'\n'), got.split(b'\n')
                    k = next((k for k, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
                    print('   line', k + 1, a[k:k + 1], b[k:k + 1])
        if bad:
            print(out[-1500:].decode('utf8', 'replace'))
    return bad > 0


sys.exit(main())
