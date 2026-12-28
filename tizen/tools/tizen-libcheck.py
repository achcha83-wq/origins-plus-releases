#!/usr/bin/env python3
"""What libstremioorigin.so asks of a Samsung TV, checked at build time so it starts on every Tizen from 4.0:
- the libraries it needs: only the C library family and GLES (SDL and zlib are linked in; EGL and the TV's player,
  window and settings libraries are opened by name at run time, never needed up front: a TV without one of those
  file names still loads the library and says so);
- no C library symbol newer than Tizen 4's (glibc 2.24);
- both symbol hash tables (old and GNU), whichever loader reads it;
- no thread-local storage segment (the TVs' loaders of 4.0-5.5 and our own in-memory loader do not set one up);
- ARM, 32-bit, the soft-float calling convention of the TVs' system libraries.
Usage: tizen-libcheck.py <lib.so>   (exit 1 with the reasons when it fails)"""
import struct, sys

ALLOWED = {"libc.so.6", "libm.so.6", "libpthread.so.0", "libdl.so.2", "librt.so.1", "ld-linux.so.3",
           "libGLESv2.so.2"}
GLIBC_MAX = (2, 24)
PT_DYNAMIC, PT_TLS = 2, 7
DT_NEEDED, DT_HASH, DT_STRTAB, DT_STRSZ, DT_GNU_HASH, DT_VERNEED, DT_VERNEEDNUM = 1, 4, 5, 10, 0x6FFFFEF5, 0x6FFFFFFE, 0x6FFFFFFF
EF_ARM_ABI_FLOAT_HARD = 0x400


def main(path):
    d = open(path, "rb").read()
    bad = []
    if d[:4] != b"\x7fELF" or d[4] != 1 or d[5] != 1:
        return ["not a 32-bit little-endian ELF file"]
    e_machine, = struct.unpack_from("<H", d, 18)
    e_flags, = struct.unpack_from("<I", d, 36)
    e_phoff, = struct.unpack_from("<I", d, 28)
    e_phentsize, e_phnum = struct.unpack_from("<HH", d, 42)
    if e_machine != 40:
        bad.append("not ARM (machine %d)" % e_machine)
    if e_flags & EF_ARM_ABI_FLOAT_HARD:
        bad.append("hard-float calling convention (the TVs use soft-float)")
    phs = [struct.unpack_from("<IIIIIIII", d, e_phoff + i * e_phentsize) for i in range(e_phnum)]
    loads = [p for p in phs if p[0] == 1]

    def off(vaddr):  # a virtual address to a file offset
        for p in loads:
            if p[2] <= vaddr < p[2] + p[4]:
                return vaddr - p[2] + p[1]
        raise ValueError("address 0x%x outside the file" % vaddr)

    if any(p[0] == PT_TLS for p in phs):
        bad.append("a thread-local storage segment (use pthread keys on SB_TIZEN)")
    dyn = [p for p in phs if p[0] == PT_DYNAMIC]
    if not dyn:
        return bad + ["no dynamic section"]
    tags = []
    o = dyn[0][1]
    while True:
        tag, val = struct.unpack_from("<iI", d, o)
        o += 8
        if tag == 0:
            break
        tags.append((tag & 0xFFFFFFFF, val))
    get = lambda t: [v for k, v in tags if k == t]
    # Mirrors the TV host's in-memory ARM loader in platform/tizen/elfload.c.
    if get(7) or get(36) or (get(20) and get(20) != [17]):
        bad.append("unsupported relocation format")
    for address, size in ((17, 18), (23, 2)):  # REL, JMPREL
        if get(address):
            start = off(get(address)[0])
            length = get(size)[0]
            if length % 8 or start + length > len(d):
                bad.append("malformed relocation table")
                continue
            types = {d[pos + 4] for pos in range(start, start + length, 8)}
            for code in sorted(types - {0, 2, 17, 18, 21, 22, 23}):
                bad.append("unsupported ARM relocation %d" % code)
    strtab = off(get(DT_STRTAB)[0])
    cstr = lambda i: d[strtab + i:d.index(b"\0", strtab + i)].decode()
    needed = [cstr(v) for v in get(DT_NEEDED)]
    for n in needed:
        if n not in ALLOWED:
            bad.append("needs %s from the TV (link it in, or open it by name at run time)" % n)
    if not get(DT_HASH):
        bad.append("no old-style hash table (-Wl,--hash-style=both)")
    if not get(DT_GNU_HASH):
        bad.append("no GNU hash table (-Wl,--hash-style=both)")
    newest = (0, 0)
    if get(DT_VERNEED):
        o = off(get(DT_VERNEED)[0])
        for _ in range(get(DT_VERNEEDNUM)[0]):
            vn_version, vn_cnt, vn_file, vn_aux, vn_next = struct.unpack_from("<HHIII", d, o)
            a = o + vn_aux
            for _ in range(vn_cnt):
                vna_hash, vna_flags, vna_other, vna_name, vna_next = struct.unpack_from("<IHHII", d, a)
                name = cstr(vna_name)
                if name.startswith("GLIBC_") and name[6:7].isdigit():
                    v = tuple(int(x) for x in name[6:].split(".")[:2])
                    newest = max(newest, v)
                    if v > GLIBC_MAX:
                        bad.append("%s (from %s) is newer than Tizen 4's C library (GLIBC_%d.%d)" % (name, cstr(vn_file), *GLIBC_MAX))
                a += vna_next
                if not vna_next:
                    break
            o += vn_next
            if not vn_next:
                break
    print("%s: needs %s; newest C library symbol GLIBC_%d.%d" % (path, ", ".join(needed), *newest))
    return bad


if __name__ == "__main__":
    reasons = main(sys.argv[1])
    for r in reasons:
        print("  FAIL: " + r, file=sys.stderr)
    sys.exit(1 if reasons else 0)
