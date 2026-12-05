"""Regenerate SHA256SUMS.txt for the package (sorted, LF, UTF-8 without BOM).
Usage: python -I tools/make_sums.py   (run from the package root)"""
import hashlib, os

rows = []
for folder, dirs, files in os.walk('.'):
    dirs[:] = [d for d in dirs if d != '.git']
    for name in files:
        path = os.path.relpath(os.path.join(folder, name), '.').replace(os.sep, '/')
        if path != 'SHA256SUMS.txt':
            with open(path, 'rb') as f:
                rows.append((path, hashlib.sha256(f.read()).hexdigest()))
rows.sort()
with open('SHA256SUMS.txt', 'w', encoding='utf-8', newline='\n') as out:
    out.write(''.join(f'{digest}  {path}\n' for path, digest in rows))
print(len(rows), 'files')
