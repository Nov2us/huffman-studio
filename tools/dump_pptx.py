# -*- coding: utf-8 -*-
"""Dump colours / fonts / sizes used by a template deck."""
import re
import sys
import zipfile
from collections import Counter

path = sys.argv[1]
out = sys.argv[2]
z = zipfile.ZipFile(path)
slides = sorted([n for n in z.namelist() if re.match(r'ppt/slides/slide\d+\.xml$', n)],
                key=lambda n: int(re.findall(r'\d+', n)[0]))
lines = []
colors = Counter()
fonts = Counter()
sizes = Counter()
for name in slides:
    xml = z.read(name).decode('utf-8')
    colors.update(re.findall(r'srgbClr val="([0-9A-Fa-f]{6})"', xml))
    for face in re.findall(r'typeface="([^"]+)"', xml):
        fonts[face] += 1
    for sz in re.findall(r'sz="(\d+)"', xml):
        sizes[int(sz)] += 1
    lines.append('=' * 70)
    lines.append(name)
    # per-shape summary: name, geometry, fill, first run font/size/colour
    for sp in re.findall(r'<p:sp>.*?</p:sp>', xml, re.S):
        nm = re.search(r'name="([^"]*)"', sp)
        off = re.search(r'<a:off x="(-?\d+)" y="(-?\d+)"/>', sp)
        ext = re.search(r'<a:ext cx="(\d+)" cy="(\d+)"/>', sp)
        fill = re.search(r'<p:spPr>.*?<a:solidFill><a:srgbClr val="([0-9A-Fa-f]{6})"', sp, re.S)
        alpha = re.search(r'<a:srgbClr val="([0-9A-Fa-f]{6})"><a:alpha val="(\d+)"', sp, re.S)
        text = ''.join(re.findall(r'<a:t>([^<]*)</a:t>', sp))
        face = re.search(r'typeface="([^"]+)"', sp)
        sz = re.search(r'sz="(\d+)"', sp)
        col = re.search(r'<a:rPr[^>]*>.*?<a:solidFill><a:srgbClr val="([0-9A-Fa-f]{6})"', sp, re.S)
        def inch(v):
            return round(int(v) / 914400, 2) if v else '?'
        lines.append(
            'sp %-14s pos=%-5s,%-5s size=%-5s,%-5s fill=%s alpha=%s font=%s sz=%s color=%s text=%s'
            % (nm.group(1) if nm else '?',
               inch(off.group(1)) if off else '?', inch(off.group(2)) if off else '?',
               inch(ext.group(1)) if ext else '?', inch(ext.group(2)) if ext else '?',
               fill.group(1) if fill else '-', alpha.group(2) if alpha else '-',
               face.group(1) if face else '-', sz.group(1) if sz else '-',
               col.group(1) if col else '-', text[:40]))
lines.append('=' * 70)
lines.append('COLORS: ' + repr(colors.most_common(20)))
lines.append('FONTS: ' + repr(fonts.most_common(10)))
lines.append('SIZES: ' + repr(sorted(sizes.items())))
with open(out, 'w', encoding='utf-8') as fh:
    fh.write('\n'.join(lines))
print('written', out)
