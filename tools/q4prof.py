#!/usr/bin/env python3
# RISC OS port, copyright David Sharp 2026
# Summarises an openQ4$Profile run: <prof> holds (R12, PC) word pairs; <prof>x names samples in
# shared libraries (Mesa); <syms> is `nm -C -n` of the unstripped program. In UnixLib's swi_call
# R12 is the SWI number. Prints the top functions, libraries and SWIs.
#   tools/q4prof.py prof.bin profx.txt syms.txt [N]
import sys, struct, bisect, collections
prof, profx, symf = sys.argv[1:4]
top = int(sys.argv[4]) if len(sys.argv) > 4 else 40
addrs, names = [], []
for line in open(symf, errors="replace"):
    p = line.rstrip("\n").split(" ", 2)
    if len(p) == 3:
        addrs.append(int(p[0], 16)); names.append(p[2])
lib = {}
for line in open(profx, errors="replace"):
    p = line.split()
    if len(p) >= 2:
        pc = int(p[0], 16)
        lib[pc] = (p[1].split("/")[-1] + " " + (p[4] if len(p) > 4 else "?")) if p[1] != "?" else "? (unknown)"
data = open(prof, "rb").read()
fn = collections.Counter(); area = collections.Counter(); swi = collections.Counter()
n = 0
for i in range(0, len(data) - 7, 8):
    r12, pc = struct.unpack_from("<II", data, i)
    n += 1
    if pc in lib:
        name = lib[pc]; area[name.split()[0]] += 1
    else:
        j = bisect.bisect_right(addrs, pc) - 1
        name = names[j] if j >= 0 else "?"
        area["openQ4"] += 1
        if name in ("swi_call", "__os_swi", "_kernel_swi") or "swi" in name.lower() and len(name) < 20:
            swi["&%X" % r12] += 1
    fn[name] += 1
print("samples", n)
print("-- by area"); [print("%5.1f%% %s" % (100.0 * c / n, a)) for a, c in area.most_common()]
print("-- SWIs (R12 in swi_call)"); [print("%5.1f%% %s" % (100.0 * c / n, a)) for a, c in swi.most_common(10)]
print("-- top functions")
for name, c in fn.most_common(top):
    print("%5.1f%% %s" % (100.0 * c / n, name[:110]))
