import re
import subprocess

syms = {}
for line in open("/host_kallsyms", "r", errors="ignore"):
    p = line.strip().split()
    if len(p) >= 3 and p[1] in ("T", "R", "D", "B"):
        try:
            syms[p[2].split("\t")[0]] = int(p[0], 16)
        except ValueError:
            pass

out = subprocess.check_output(
    ["grep", "-rnE", "EX