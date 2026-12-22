#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later — Copyright (C) 2026 Zachary Blauser
# macfat.py: one macOS universal binary from thin 64-bit Mach-O slices, laid out as
# `lipo -create` lays it out, on any system. The release builds the Mac slices with
# zig on Linux (tools/macos-zig.sh), where there is no lipo.
#   python3 tools/macfat.py OUT arm64=FILE x86_64=FILE x86_64h=FILE
# zig writes every x86_64 slice as subtype ALL; the one named x86_64h is marked as
# such (subtype 8), so macOS runs it on a Haswell or later Intel Mac. zig leaves
# x86_64 slices unsigned, so nothing signed is touched; the arm64 slice, signed ad hoc
# by zig's linker as Apple silicon requires, is copied byte for byte.
import os, struct, sys

CPU = {'x86_64': (0x01000007, 3, 12), 'x86_64h': (0x01000007, 8, 12), 'arm64': (0x0100000c, 0, 14)}

def main(argv):
	if len(argv) < 3:
		sys.exit('usage: macfat.py OUT arch=FILE ...   (arch: ' + ', '.join(CPU) + ')')
	out, slices = argv[1], []
	for a in argv[2:]:
		arch, _, path = a.partition('=')
		if arch not in CPU or not path:
			sys.exit(f'macfat: {a}: want arch=FILE, arch one of ' + ', '.join(CPU))
		ct, st, align = CPU[arch]
		data = bytearray(open(path, 'rb').read())
		if len(data) < 32 or struct.unpack_from('<I', data, 0)[0] != 0xfeedfacf:
			sys.exit(f'macfat: {path}: not a 64-bit Mach-O')
		got_ct, got_st = struct.unpack_from('<iI', data, 4)
		if got_ct != ct:
			sys.exit(f'macfat: {path}: cpu type {got_ct:#x}, not {arch}')
		if (got_st & 0x00ffffff) != st:
			if arch != 'x86_64h' or (got_st & 0x00ffffff) != 3:
				sys.exit(f'macfat: {path}: cpu subtype {got_st:#x}, not {arch}')
			struct.pack_into('<I', data, 8, (got_st & 0xff000000) | st)
		slices.append((ct, st, align, bytes(data)))
	if len({(s[0], s[1]) for s in slices}) != len(slices):
		sys.exit('macfat: two slices of one architecture')
	head = struct.pack('>II', 0xcafebabe, len(slices))
	off, table, body = 8 + 20 * len(slices), b'', b''
	for ct, st, align, data in slices:
		start = (off + (1 << align) - 1) & ~((1 << align) - 1)
		body += b'\0' * (start - off) + data
		table += struct.pack('>iIIII', ct, st, start, len(data), align)
		off = start + len(data)
	with open(out, 'wb') as f:
		f.write(head + table + body)
	os.chmod(out, 0o755)

if __name__ == '__main__':
	main(sys.argv)
