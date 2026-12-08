# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the synthetic seed datasets of the wh-assets fuzz targets
(fuzz/assets/dataset/<target>/). Every seed is built here from
scratch; no retail file is copied.

    python make_fuzz_seeds.py <fuzz/assets/dataset>
"""
import argparse
import struct
from pathlib import Path

IMG = 0x1A474D49
SPR = 0x1A525053
DIR = 0x1A524944
LND = 0x1A444E4C
LND_RLE = 0x1B444E4C


def u16(value):
    return struct.pack('<H', value & 0xFFFF)


def u32(value):
    return struct.pack('<I', value & 0xFFFFFFFF)


def align4(data):
    return data + b'\0' * ((4 - len(data) % 4) % 4)


def image(flags, width, height, pixels, colours=(), description=b'', align=False):
    body = u32(IMG) + u32(0) + description + (b'\0' if description else b'') + u16(flags)
    if flags & 0x8000:
        body += u16(len(colours)) + b''.join(bytes(colour) for colour in colours)
    body += u16(width) + u16(height)
    if align:
        body = align4(body)
    body += pixels
    return body[:4] + u32(len(body)) + body[8:]


def sprite(compressed, colours, frames, pixels, slots=(), frame_count_word=None, playback=1):
    body = u32(SPR) + u32(0) + u16(0xC008 if compressed else 0x8008) + u16(len(colours))
    body += b''.join(bytes(colour) for colour in colours)
    if compressed:
        body = align4(body + u16(len(slots)))
        for offset, size in slots:
            body += u32(offset) + u32(0) + u32(size)
    count = len(frames) if frame_count_word is None else frame_count_word
    body = align4(body + u32(0x10000) + u16(playback) + u16(8) + u16(8) + u16(count))
    for offset, left, top, right, bottom in frames:
        body += u32(offset) + struct.pack('<hhhh', left, top, right, bottom)
    body += pixels
    return body[:4] + u32(len(body)) + body[8:]


def name_hash(name):
    value = 0
    for byte in name.encode('latin-1'):
        value = (((((value >> 9) & 1) | (value << 1)) & 0x3FF) + byte) % 1024
    return value


def archive(entries):
    body = bytearray(u32(DIR) + u32(0) + u32(0))
    offsets = []
    for _, record in entries:
        offsets.append(len(body))
        body += record
        body = bytearray(align4(bytes(body)))
    table = len(body)
    links, position = [], 4 + 4096
    for name, _ in entries:
        links.append(position)
        position += 12 + len(name) + 1
    heads = [0] * 1024
    nexts = [0] * len(entries)
    for index in reversed(range(len(entries))):
        bucket = name_hash(entries[index][0])
        nexts[index] = heads[bucket]
        heads[bucket] = links[index]
    body += u32(0) + b''.join(u32(head) for head in heads)
    for index, (name, record) in enumerate(entries):
        body += u32(nexts[index]) + u32(offsets[index]) + u32(len(record)) + name.encode('latin-1') + b'\0'
    body[4:8] = u32(len(body))
    body[8:12] = u32(table)
    return bytes(body)


def land(points, art, collision, mask, theme=b'Data\\Level\\Snow', water=b'Data\\water\\blue'):
    body = u32(LND) + u32(0) + u32(8) + u32(4) + u32(1) + u32(10) + u32(18) + u32(len(points))
    for x, y in points:
        body += struct.pack('<ii', x, y)
    body += art + collision + mask + bytes([len(theme)]) + theme + bytes([len(water)]) + water
    return body[:4] + u32(len(body)) + body[8:]


FNT = 0x1A544E46
FEX_CELL = 10
# The HUD fonts' extension characters.
FEX_CHARSET = bytes([0xBF, 0xA1] + list(range(0x80, 0x95)) + list(range(0x96, 0x9F)) + [0xA2] +
                    list(range(0xA5, 0xB9)) + [0x0A] + list(range(0xB9, 0xBF)))


def editor_dat(magic, art, width, height, packed=b''):
    """A .dat as the Map editor reads it: the header, two entries, the art,
    and for "LND\x1B" its rle stream from the next multiple of 4."""
    body = u32(magic) + u32(0) + u32(width) + u32(height) + u32(1) + u32(25) + u32(18) + u32(2) + b'\0' * 16 + art
    if packed:
        body = align4(body) + packed
    return body


def editor_dat_old(art, width, height):
    """The older .dat layout: 12 entries counted at +20, a dword, then the
    art with one byte more before its flags."""
    body = u32(LND) + u32(0) + u32(width) + u32(height) + u32(1) + u32(12) + b'\0' * 96 + u32(0)
    return body + art[:8] + b'\xee' + art[8:]


def font(colours, glyphs, cell=FEX_CELL):
    """A FNT record: glyphs are (character, top, width, height, pixels)."""
    body = u32(FNT) + u32(0) + u16(0x8008) + u16(len(colours)) + b''.join(bytes(colour) for colour in colours)
    char_map = bytearray(256)
    for index, glyph in enumerate(glyphs):
        char_map[ord(glyph[0])] = index + 1
    body = align4(body + bytes(char_map) + u16(cell) + u16(len(glyphs)))
    offset = 0
    for _, top, width, height, pixels in glyphs:
        body += u16(0) + u16(top) + u16(width) + u16(height) + u32(offset)
        offset += len(pixels)
    body = align4(body + b''.join(glyph[4] for glyph in glyphs))
    return body[:4] + u32(len(body)) + body[8:]


def fex(cell=FEX_CELL):
    """One cell per extension character, a 3 x 4 block of ink in each."""
    rows = cell + 1 if cell >= 16 else cell
    data = bytearray()
    for index in range(len(FEX_CHARSET)):
        cells = bytearray(rows * cell)
        for row in range(2, 6):
            for column in range(1 + index % 4, 4 + index % 4):
                cells[row * cell + column] = 64 + row * 20
        data += cells
    return bytes(data)


def font_input(record, extension=b''):
    """The font fuzz target's input: the record's length, the record, a .fex file."""
    return u16(len(record)) + record + extension


def chunk(name, data):
    return name + u32(len(data)) + data + (b'\0' if len(data) % 2 else b'')


def wav(channels, rate, bits, data, extra_chunks=b'', format_size=16):
    block = channels * bits // 8
    fmt = u16(1) + u16(channels) + u32(rate) + u32(rate * block) + u16(block) + u16(bits)
    fmt += b'\0' * (format_size - 16)
    body = b'WAVE' + chunk(b'fmt ', fmt) + extra_chunks + chunk(b'data', data)
    return b'RIFF' + u32(len(body)) + body


def scheme_body(version):
    options = bytearray(36)
    options[0x00:0x05] = bytes([5, 3, 5, 0, 1])
    options[0x09] = 1
    options[0x0A] = 2
    options[0x15] = 100
    options[0x16] = 45
    options[0x17] = 15
    options[0x18] = 2
    weapons = bytearray()
    for weapon in range(45):
        weapons += bytes([weapon % 11, 2 if weapon < 39 else 1, weapon % 3, weapon % 5])
    body = bytes(options) + bytes(weapons)
    if version >= 2:
        supers = bytearray(76)
        supers[4 * 10] = 1                      # select worm
        supers[4 * 3 + 3] = 2                   # girder starter pack's crate
        body += bytes(supers)
    return body


def scheme(version, extended=b''):
    return b'SCHM' + bytes([version]) + scheme_body(version) + extended


def team_record(name, grave=0, custom=b''):
    record = name.ljust(17, b'\0') + b''.join((b'Worm %d' % i).ljust(17, b'\0') for i in range(1, 9))
    record += bytes([2]) + b'English'.ljust(32, b'\0') + bytes([1]) + b'Simple'.ljust(32, b'\0') + bytes([1])
    record += bytes([grave & 0xFF]) + custom + bytes([6])
    record += b''.join(u32(i) + u32(i + 1) for i in range(5))
    record += b''.join(bytes([i % 3, 0, 0, 0]) + u32(i % 4) for i in range(33))
    record += b'United Kingdom'.ljust(32, b'\0') + bytes([1])
    record += b''.join(bytes([i, 255 - i, i // 2, 0]) for i in range(256)) + bytes(i % 7 for i in range(340))
    record += bytes([3]) + b''.join(u32(i * 10) for i in range(16)) + bytes(i % 4 for i in range(16)) + bytes(28)
    return record


def grave_block():
    return (b'skull'.ljust(32, b'\0') + b''.join(bytes([i, 0, 255 - i, 0]) for i in range(256)) +
            bytes(i % 5 for i in range(768)))


def team_file(records, unlocks=b'\0' * 5):
    return b'WGT' + bytes([0, 4, len(records)]) + unlocks + b''.join(records)


def bmp(width, height, colours=0):
    table = colours or 256
    pixels = b''.join(bytes((x + y) % table for x in range(width)) for y in reversed(range(height)))
    info = struct.pack('<IiiHHIIiiII', 40, width, height, 1, 8, 0, len(pixels), 2835, 2835, colours, 0)
    palette = b''.join(bytes([7, 255 - i, i, 0]) for i in range(table))
    offset = 14 + len(info) + len(palette)
    return b'BM' + u32(offset + len(pixels)) + u32(0) + u32(offset) + info + palette + pixels


def frontend_bmp(width, height, rows, bits=8, colours=256, compression=0, raw=None):
    """A front-end BMP: 40-byte header, colour i = (i, i, i), rows top first."""
    if raw is None:
        stride = ((width * bits + 31) // 32) * 4
        raw = b''.join(bytes(row) + bytes(stride - len(row)) for row in reversed(rows))
    info = struct.pack('<IiiHHIIiiII', 40, width, height, 1, bits, compression, len(raw), 0, 0, colours, 0)
    table = b''.join(bytes([i & 0xFF, i & 0xFF, i & 0xFF, 0]) for i in range(colours))
    offset = 14 + len(info) + len(table)
    return b'BM' + u32(offset + len(raw)) + u32(0) + u32(offset) + info + table + raw


def riff_palette(count):
    """A RIFF "PAL " file, entry i = (i, 2i, 3i, 0)."""
    entries = b''.join(bytes([i & 0xFF, (2 * i) & 0xFF, (3 * i) & 0xFF, 0]) for i in range(count))
    data = u16(0x300) + u16(count) + entries
    body = b'PAL ' + b'data' + u32(len(data)) + data
    return b'RIFF' + u32(len(body)) + body


RED, GREEN, BLUE =(200, 10, 20), (30, 200, 40), (50, 60, 200)
STREAM = bytes([0x01, 0x02, 0x88, 0x01, 0x80, 0x02, 0x02, 0x80, 0x00])


def seeds():
    raw8 = image(0x8008, 3, 2, bytes([0, 1, 2, 3, 2, 1]), [RED, GREEN, BLUE])
    raw1 = image(0x0001, 10, 2, bytes([0b101, 0b10, 0, 1]))
    packed = image(0xC008, 4, 2, STREAM + b'\x01' * 3 + b'\x80\x00', [RED, GREEN], align=True)
    described = image(0x0008, 2, 1, b'\x07\x09', description=b'a picture')
    raw_sprite = sprite(False, [RED, GREEN], [(0, 0, 0, 2, 2), (4, 1, 1, 4, 2)], bytes([1, 2, 0, 1, 2, 5, 1, 0]))
    packed_sprite = sprite(True, [RED], [(0, 0, 0, 2, 1), (2, 0, 0, 2, 2)],
                           bytes([0x01, 0x00, 0x01, 0x01, 0x00, 0x01, 0x80, 0x00]), slots=[(0, 6)])
    blend_sprite = sprite(False, [], [(0, 0, 0, 1, 1)], b'\0' * 4, frame_count_word=0x8000 | (3 << 8) | 7, playback=3)
    return {
        'rle_fuzz': {
            'end-only': b'\x10\x00\x80\x00',
            'literals': b'\x10\x00\x00\x05\x7f\x80\x00',
            'copies': b'\x40\x00' + STREAM,
            'overflow': b'\x01\x00\x01\x01\x01\x01\x01\x80\x00',
        },
        'image_fuzz': {
            'paletted-8bit': raw8,
            'one-bit': raw1,
            'compressed-aligned': packed,
            'description': described,
        },
        'sprite_fuzz': {
            'uncompressed': raw_sprite,
            'compressed': packed_sprite,
            'blend': blend_sprite,
        },
        'dir_archive_fuzz': {
            'three-records': archive([('a.img', raw8), ('masks.img', packed), ('wwalk.spr', raw_sprite)]),
            'shared-bucket': archive([('a', b'\1'), ('a', b'\2\2')]),
            'theme': archive([('index.txt', b'a b\r\n'), ('a.inf', b'1 0 0 1 1 3\r\n'), ('b.inf', b'4 1 0 1 0 0'),
                              ('a.img', image(0x0008, 8, 8, bytes(range(64)), align=True)),
                              ('b.img', image(0x8008, 16, 8, bytes((x // 4) % 2 for x in range(128)), [RED],
                                              align=True))]),
        },
        'font_fuzz': {
            'letters-and-clock': font_input(font([RED, (250, 250, 250)], [
                ('A', 1, 3, 2, bytes([1, 2, 1, 0, 1, 0])),
                ('8', 0, 3, 5, bytes([2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2])),
                ('-', 2, 3, 2, bytes([1, 1, 1, 1, 1, 1])),
                (':', 1, 1, 6, bytes([0, 2, 0, 0, 2, 0])),
            ])),
            'with-extension': font_input(font([RED], [('B', 0, 2, 3, bytes([1, 1, 0, 0, 1, 1]))]), fex()),
        },
        'wav_fuzz': {
            'mono-8bit': wav(1, 11025, 8, bytes((i * 7) % 256 for i in range(300))),
            'stereo-16bit-list': wav(2, 22050, 16, bytes(i % 251 for i in range(512)),
                                     extra_chunks=chunk(b'LIST', b'INFOx')),
            'format-18': wav(1, 22050, 16, bytes(range(256)) * 2, format_size=18),
        },
        'scheme_fuzz': {
            'v1': scheme(1),
            'v2': scheme(2),
            'v3-wind': scheme(3, bytes([0, 0, 0, 0, 1])),
            'v2-rubberworm': scheme(2)[:5 + 0xD8 + 4 * 17 + 3] + bytes([0x41]) + scheme(2)[5 + 0xD8 + 4 * 17 + 4:],
        },
        'team_fuzz': {
            'empty': team_file([]),
            'two-teams': team_file([team_record(b'Seed'), team_record(b'Grave', -1, grave_block())],
                                   unlocks=bytes([0x01, 0x10, 0x02, 0x01, 0x08])),
            'flag-bmp': bmp(20, 17),
            'grave-bmp-255': bmp(24, 32, 255),
        },
        'frontend_graphics_fuzz': {
            # 4 wide, two 4-row bands with ink: a two-glyph font sheet.
            'font-sheet': frontend_bmp(4, 8, [[0, 0, 0, 0], [0, 0xFF, 0xFF, 0], [0, 0xFF, 0, 0], [0, 0, 0, 0],
                                              [0, 0, 0, 0], [0, 0, 0, 0], [0xFE, 0, 0, 0xFE], [0, 0, 0, 0]]),
            'rle8': frontend_bmp(5, 2, None, compression=1,
                                 raw=bytes([2, 9, 0, 3, 1, 2, 3, 0, 0, 0, 0, 5, 4, 5, 6, 7, 8, 0, 0, 1])),
            'rle4': frontend_bmp(3, 2, None, bits=4, colours=16, compression=2,
                                 raw=bytes([3, 0x12, 0, 0, 2, 0x45, 0, 1])),
            'one-bit': frontend_bmp(8, 1, None, bits=1, colours=2, raw=b'\xa5\0\0\0'),
            'short-table': frontend_bmp(2, 2, [[1, 2], [3, 4]], colours=255),
            'palette': riff_palette(256),
            'short-palette': riff_palette(12),
        },
        'level_objects_fuzz': {
            'index': b'beer\r\ncoke\r\nBOARD\r\n!\r\nafter\r\n',
            'info': b'1\r\n0\r\n0\r\n1\r\n1\r\n3\r\n\r\n\r\n',
            'info-old-tail': b'10\r\n0\r\n0\r\n1\r\n1\r\n2\r\nrock1.img\r\n0\r\n',
            'info-bom': b'\xef\xbb\xbf4 0 0 1 1 0',
            'object-picture': image(0x8008, 12, 9, bytes(1 if (x + y) % 3 else 0 for y in range(9) for x in range(12)),
                                    [RED], align=True),
        },
        'editor_picture_fuzz': {
            'img-raw': image(0x8008, 8, 2, bytes([1, 2] * 8), [RED, BLUE], align=True),
            'img-rle': image(0xC008, 8, 2, bytes([1, 2, 0x98, 1, 0x80, 0]), [RED, BLUE], align=True),
            'dat': editor_dat(LND, image(0x8008, 4, 2, bytes([1, 2, 1, 2, 2, 1, 2, 1]), [RED, BLUE]), 4, 2),
            'dat-old': editor_dat_old(image(0x8008, 4, 1, bytes([1, 2, 2, 1]), [RED, BLUE]), 4, 1),
            'dat-rle': editor_dat(LND_RLE, image(0xC008, 4, 2, b'', [RED, BLUE]), 4, 2,
                                  bytes([2, 1, 2, 0xFF, 0, 2, 6, 0xFF, 0, 0])),
        },
        'land_fuzz': {
            'small': land([(1, 2), (-3, 4)], image(0x8008, 8, 4, bytes(range(32)), [RED, BLUE]),
                          image(0x0001, 8, 4, b'\x0f\xf0\x0f\xf0'), image(0x0001, 8, 4, b'\x01\x02\x03\x04')),
        },
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('dataset', type=Path)
    args = parser.parse_args()
    for target, files in seeds().items():
        folder = args.dataset / target
        folder.mkdir(parents=True, exist_ok=True)
        for name, data in files.items():
            (folder / name).write_bytes(data)
            print(f'{target}/{name}: {len(data)} bytes')


if __name__ == '__main__':
    main()
