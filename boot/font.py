#!/usr/bin/env python3
"""GNU Unifont, cut down to what programs use or are likely to, as C.

    python3 font.py unifont.hex programs... > font.inc      what goes into the system
    python3 font.py unifont.hex --all > font.bin            everything, for the stick

Every character of the programs, and whole blocks where a neighbour is likely
to be wanted next. A line of the .hex is `code:bitmap`, 16 rows of 8 or 16 bits.
"""
import struct, subprocess, sys

BLOCKS = [(0x20, 0x7E), (0xA0, 0x24F), (0x2B0, 0x2FF), (0x370, 0x52F), (0x2010, 0x205E), (0x2070, 0x209C),
          (0x20A0, 0x20BF), (0x2100, 0x23FF), (0x2460, 0x27BF), (0x27C0, 0x29FF), (0x2B00, 0x2BFF),
          (0x2800, 0x28FF), (0x1400, 0x167F), (0x3000, 0x30FF), (0xE0A0, 0xE0B3), (0xFFFD, 0xFFFD)]


def everything():
    glyphs = []
    for line in open(sys.argv[1]):
        code, bitmap = line.strip().split(':')
        if int(code, 16) != 0x2800:
            glyphs.append((int(code, 16), bytes.fromhex(bitmap)))
    glyphs.sort()
    at, index, bits = 0, [], []
    for code, data in glyphs:
        index.append(struct.pack('<II', code, at | (len(data) == 32) << 31))
        bits.append(data)
        at += len(data)
    sys.stdout.buffer.write(struct.pack('<I', len(glyphs)) + b''.join(index + bits))


def main():
    files = subprocess.run(['git', 'ls-files', '-z', '--', *sys.argv[2:]], capture_output=True, check=True).stdout
    wanted = set()
    for f in files.split(b'\0'):
        if f.endswith(b'.cfg'):
            wanted |= {ord(c) for c in open(f, encoding='utf8', errors='replace').read() if ord(c) >= 32}
    for a, b in BLOCKS:
        wanted |= set(range(a, b + 1))
    glyphs, bits, at = [], [], 0
    for line in open(sys.argv[1]):
        code, bitmap = line.strip().split(':')
        code = int(code, 16)
        if code not in wanted:
            continue
        wanted.discard(code)
        data = bytes.fromhex(bitmap)
        if code == 0x2800:      # drawn with faint dots, but programs take it for a blank
            data = bytes(len(data))
        glyphs.append('{0x%x,%d,%d}' % (code, at, len(data) == 32))
        bits.append(','.join(map(str, data)))
        at += len(data)
    print('struct Glyph { u32 code; u32 at : 31, wide : 1; };')
    print('static const Glyph GLYPHS[] = {\n' + ',\n'.join(glyphs) + '};')
    print('static const u8 BITS[] = {\n' + ',\n'.join(bits) + '};')
    print(f'{len(glyphs)} glyphs, {at} bytes', file=sys.stderr)
    missing = [c for c in wanted if not any(a <= c <= b for a, b in BLOCKS)]
    if missing:
        print('no glyph for', ' '.join('U+%04X' % c for c in sorted(missing)), file=sys.stderr)


everything() if sys.argv[2] == '--all' else main()
