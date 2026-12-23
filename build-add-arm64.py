#!/usr/bin/env python3
"""Duplicate every x64 configuration block of a .vcxproj as an ARM64 block."""
import re
import sys


def find_block(lines, i):
    m = re.match(r"\s*<([A-Za-z0-9_]+)\b", lines[i])
    if not m:
        return None
    tag = m.group(1)
    if lines[i].rstrip().endswith("/>"):
        return i, i
    depth = 0
    for j in range(i, len(lines)):
        depth += len(re.findall(r"<%s\b" % tag, lines[j]))
        depth -= len(re.findall(r"</%s>" % tag, lines[j]))
        if depth <= 0:
            return i, j
    return None


def convert(lines):
    out = list(lines)
    inserts = []
    i = 0
    while i < len(out):
        line = out[i]
        hit = ("|x64" in line and ("Condition=" in line or "ProjectConfiguration Include=" in line)) \
            or "'$(Platform)'=='x64'" in line
        if not hit:
            i += 1
            continue
        r = find_block(out, i)
        if not r:
            i += 1
            continue
        a, b = r
        dup = []
        for l in out[a:b + 1]:
            l = l.replace("|x64'", "|ARM64'").replace('|x64"', '|ARM64"')
            l = l.replace("<Platform>x64</Platform>", "<Platform>ARM64</Platform>")
            l = l.replace("'$(Platform)'=='x64'", "'$(Platform)'=='ARM64'")
            l = l.replace("MachineX64", "MachineARM64")
            l = re.sub(r"/MACHINE:X64", "/MACHINE:ARM64", l, flags=re.I)
            l = re.sub(r"<TargetEnvironment>X64</TargetEnvironment>", "<TargetEnvironment>ARM64</TargetEnvironment>", l, flags=re.I)
            dup.append(l)
        inserts.append((b + 1, dup))
        i = b + 1
    for pos, dup in reversed(inserts):
        out[pos:pos] = dup
    return out


for f in sys.argv[1:]:
    raw = open(f, "rb").read()
    bom = raw.startswith(b"\xef\xbb\xbf")
    text = raw.decode("utf-8-sig")
    lines = text.split("\n")
    new = convert(lines)
    if new == lines:
        continue
    data = ("\ufeff" if bom else "") + "\n".join(new)
    open(f, "wb").write(data.encode("utf-8"))
    print("patched", f, len(new) - len(lines), "lines")
