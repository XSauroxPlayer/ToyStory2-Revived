"""Print decompiled functions from decomp/<dir>/all.c: python tools/fn.py <dir> NAME_OR_ADDR [...]"""
import sys, re
src = open(f"decomp/{sys.argv[1]}/all.c", encoding="utf-8").read() if not sys.argv[1].endswith(".c") else open(sys.argv[1], encoding="utf-8").read()
blocks = src.split("\n// ===== ")
for want in sys.argv[2:]:
    for b in blocks:
        head = b.split("\n", 1)[0]
        if re.match(rf"(FUN_)?{want}\b", head) or f"@ {want.lower()}" in head.lower():
            print("// ===== " + b.rstrip() + "\n")
