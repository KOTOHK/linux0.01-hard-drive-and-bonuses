target = 0x65fb
best = (0, '?')
for line in open('/home/builder/work/kernel/System.map'):
    p = line.split()
    if len(p) >= 2:
        try:
            a = int(p[0], 16)
        except ValueError:
            continue
        if a <= target and a >= best[0]:
            best = (a, p[1])
print(hex(best[0]), best[1], 'delta', target - best[0])
