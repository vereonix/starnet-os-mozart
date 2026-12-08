# Talks to a QEMU over its QMP socket (the build machine's tool, 2 Dec 2026): one command a call.
#   python3 -I qmp.py <socket> screendump <file.ppm> | key <qcode> | hold <qcode> <ms> | qom-set <path> <property> <value> | hmp <command> | quit
import json, socket, sys, time

def talk(path, cmds):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    for _ in range(100):
        try:
            s.connect(path); break
        except OSError:
            time.sleep(0.1)
    f = s.makefile('rw')
    json.loads(f.readline())
    out = []
    for c in [{'execute': 'qmp_capabilities'}] + cmds:
        f.write(json.dumps(c) + '\n'); f.flush()
        while True:
            r = json.loads(f.readline())
            if 'return' in r or 'error' in r:
                out.append(r); break
    s.close()
    return out[1:]

if __name__ == '__main__':
    sock, what = sys.argv[1], sys.argv[2]
    if what == 'screendump':
        cmd = {'execute': 'screendump', 'arguments': {'filename': sys.argv[3]}}
    elif what == 'key':
        cmd = {'execute': 'send-key', 'arguments': {'keys': [{'type': 'qcode', 'data': sys.argv[3]}], 'hold-time': 200}}
    elif what == 'hold':
        # a key held for <ms> (8 Dec: the power key's 10 s switch off); QEMU lets go by itself, this returns at once
        cmd = {'execute': 'send-key', 'arguments': {'keys': [{'type': 'qcode', 'data': sys.argv[3]}], 'hold-time': int(sys.argv[4])}}
    elif what == 'qom-set':
        v = sys.argv[5]
        cmd = {'execute': 'qom-set', 'arguments': {'path': sys.argv[3], 'property': sys.argv[4], 'value': int(v) if v.isdigit() else v}}
    elif what == 'hmp':
        # a monitor command, its answer printed (5 Dec: xp, to read the registers the kernel wrote)
        cmd = {'execute': 'human-monitor-command', 'arguments': {'command-line': sys.argv[3]}}
    elif what == 'quit':
        cmd = {'execute': 'quit'}
    else:
        sys.exit('what?')
    r = talk(sock, [cmd])[0]
    if 'error' in r:
        sys.exit(json.dumps(r['error']))
    if what == 'hmp':
        print(r['return'], end='')
