# -*- coding: utf-8 -*-
import io, os, re, glob

root = r'E:\Users\lyh35\Desktop\huffman-studio-main\src'
total_lines = 0
funcs = 0
per = {}
for path in sorted(glob.glob(os.path.join(root, '*.c'))):
    lines = io.open(path, encoding='utf-8', newline='').read().split('\n')
    n = len(lines)
    per[os.path.basename(path)] = n
    total_lines += n
    # count function definitions: a line starting a declaration followed later by '{'
    count = 0
    for i, ln in enumerate(lines):
        if re.match(r'^(static\s+)?[A-Za-z_][A-Za-z0-9_ \*]*\s+\**([A-Za-z_][A-Za-z0-9_]*)\s*\(', ln):
            j = i
            body = ''
            while j < len(lines) and j < i + 8:
                body += lines[j]
                if '{' in lines[j]:
                    count += 1
                    break
                if ';' in lines[j]:
                    break
                j += 1
    per[os.path.basename(path) + '_funcs'] = count
    funcs += count

for p in sorted(glob.glob(os.path.join(root, '*.h'))):
    lines = io.open(p, encoding='utf-8', newline='').read().split('\n')
    per[os.path.basename(p)] = len(lines)

print(per)
print('total c lines', total_lines, 'funcs', funcs)
print('all lines', sum(v for k, v in per.items() if not k.endswith('_funcs')))
