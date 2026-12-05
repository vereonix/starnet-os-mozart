# Which of the start's marks show in a run of screen pictures (4 Dec 2026, vm/dark-in.sh).
#   python3 -I marks.py <folder> <keep.ppm>
# A mark is a white strip right across the screen, 12 rows high, the marks 16 rows apart from the top: 0 and 1 are
# painted by Starnet's loader (shim.S), 2 and 3 by the kernel (qsd8250-bootfb.c). Reads <folder>/m-*.ppm in order,
# prints for each mark the first picture it shows in ("mark 2 first in picture 17 of 150") and the most marks seen at
# once, and copies the picture with the most marks to <keep.ppm>. The last line is "MARKS <those seen, e.g. 0 1 2>".
import glob, os, shutil, sys

folder, keep = sys.argv[1], sys.argv[2]
files = sorted(glob.glob(os.path.join(folder, 'm-*.ppm')))

def marks_in(path):
    with open(path, 'rb') as f:
        d = f.read()
    parts = d.split(None, 4)                 # P6, width, height, 255, pixels
    if len(parts) < 5 or parts[0] != b'P6':
        return []
    w, h, px = int(parts[1]), int(parts[2]), parts[4]
    seen = []
    for m in range(4):
        white = total = 0
        for y in range(m * 16 + 2, m * 16 + 10):
            row = px[y * w * 3:(y + 1) * w * 3]
            total += w
            white += sum(1 for x in range(0, len(row), 3) if row[x] >= 240 and row[x + 1] >= 240 and row[x + 2] >= 240)
        if total and white >= total * 95 // 100:
            seen.append(m)
    return seen

first, best, best_file = {}, [], None
for i, p in enumerate(files):
    s = marks_in(p)
    for m in s:
        first.setdefault(m, i)
    if len(s) > len(best):
        best, best_file = s, p
for m in sorted(first):
    print('mark %d first in picture %d of %d' % (m, first[m], len(files)))
if best_file:
    shutil.copy(best_file, keep)
    print('most at once: %s' % ' '.join(str(m) for m in best))
print('MARKS ' + ' '.join(str(m) for m in sorted(first)))
