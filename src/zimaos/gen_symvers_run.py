import re
syms = {}
for l in open("/host_kallsyms", "r", errors="ignore"):
    p = l.strip().split()
    if len(p) >= 3 and p[1] in ("T", "R", "D"):
        name = p[2].split("\t")[0]
        if re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name):
            try:
                syms[name] = int(p[0], 16)
            except ValueError:
                pass
rows = [f"{syms[n]:08x}\t{n}\tvmlinux\tEXPORT_SYMBOL\t\n" for n in sorted(syms)]
open("Module.symvers", "w").writelines(rows)
print("Simboli scritti:", len(rows))
