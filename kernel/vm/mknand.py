# A NAND image for qemu-hd2 with Starnet's image flashed as the OS (2 Dec 2026): what HSPL would leave on the
# phone, so the emulator's copy of the SPL loads it the way the real one does (a Windows CE partition table at
# block 0x212, type 0x23 for the OS, then the image's pages). Nothing else is on it.
#   python3 -I mknand.py starnet-hd2.bin nand.img
import sys

PAGE, RAW, BLOCK = 2048, 2112, 64
ROM = 0x212 * BLOCK                      # the ROM area's first page, as qemu-hd2's htcleo.c reads it
SIZE = 512 * 1024 * 1024 // PAGE         # pages in the HD2's 512 MiB NAND

def raw(data):
    """2048 bytes as the controller keeps them: four 512 byte codewords in 528 byte slots, the spare bytes erased,
    and the two bytes that sit on the bad-block marker moved to the end of the last slot."""
    data = data.ljust(PAGE, b'\xff')
    r = bytearray(b'\xff' * RAW)
    for cw in range(4):
        r[cw * 528:cw * 528 + 512] = data[cw * 512:cw * 512 + 512]
    r[3 * 528 + 464], r[3 * 528 + 465] = 0xff, 0xff
    r[3 * 528 + 526], r[3 * 528 + 527] = data[3 * 512 + 464], data[3 * 512 + 465]
    return bytes(r)

image = open(sys.argv[1], 'rb').read()
pages = (len(image) + PAGE - 1) // PAGE
if pages > 0x4000:
    sys.exit('too big for the OS partition')
mbr = bytearray(b'\0' * PAGE)
mbr[0:3] = b'\xe9\xfd\xff'
mbr[0x1be + 4] = 0x23                    # the XIP (OS) partition
mbr[0x1be + 8:0x1be + 12] = (BLOCK).to_bytes(4, 'little')      # starts one block in
mbr[0x1be + 12:0x1be + 16] = pages.to_bytes(4, 'little')
mbr[510:512] = b'\x55\xaa'
with open(sys.argv[2], 'wb') as f:
    f.truncate(SIZE * RAW)
    f.seek(ROM * RAW)
    f.write(raw(bytes(mbr)))
    f.seek((ROM + BLOCK) * RAW)
    for p in range(pages):
        f.write(raw(image[p * PAGE:(p + 1) * PAGE]))
    # the rest stays zero: only the SPL's two reads touch it, and this kernel has no NAND driver
print(f'nand: {pages} pages of the OS image at block {hex(0x212 + 1)}')
