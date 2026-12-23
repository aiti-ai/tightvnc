"""End-to-end check of the TightVNC ExtraPorts view port geometry.

What it does
------------
1. Reads the live monitor layout (physical pixels).
2. Maps one extra port to each monitor and one to the whole desktop, writes
   the ExtraPorts registry value, starts a private tvnserver.exe instance and
   probes every port with a small RFB client (rfb_probe.py) to read the frame
   buffer size each port announces.
3. Switches the server to "share primary display" and "share display N" and
   checks that the main port follows the selection while the extra ports keep
   their own regions.
4. Restores the registry.

Notes
-----
* The ExtraPorts geometry is expressed in Windows screen coordinates and is
  normalized by the virtual screen origin.  On hosts with mixed DPI the
  server (system DPI aware) sees a different coordinate space than a
  per-monitor aware process, so the origin used by the server is calibrated
  from its own log file instead of being assumed.
* A running TightVNC server instance blocks a second one (single instance
  mutex), so while one is running the test must use a build with renamed
  instance mutex / control pipe names (see README.txt).  Point the
  TVNSERVER_EXE environment variable to that build; nothing else differs.
"""
import json
import os
import re
import subprocess
import sys
import time
import winreg

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from rfb_probe import RfbClient, stored_password  # noqa: E402
from monitors import get_layout  # noqa: E402

REG_PATH = r'Software\TightVNC\Server'
MAIN_PORT = 5991
BASE_EXTRA_PORT = 5992
EXE = os.environ.get('TVNSERVER_EXE') or os.path.join(
    os.path.dirname(HERE), 'x64', 'Release', 'tvnserver.exe')
SAVED = os.path.join(HERE, 'registry_saved.json')
LOG_FILE = os.path.join(os.environ.get('APPDATA', ''), 'TightVNC',
                        'tvnserver.log')

TOUCHED = ['RfbPort', 'ExtraPorts', 'LoopbackOnly', 'AllowLoopback',
           'AcceptRfbConnections', 'LogLevel']

results = []


def check(name, got, expected):
    ok = got == expected
    results.append((name, ok, got, expected))
    print('  [%s] %-46s got=%-14s expected=%s' %
          ('PASS' if ok else 'FAIL', name, got, expected))
    return ok


def rect_str(rect):
    left, top, right, bottom = rect
    return '%dx%d%+d%+d' % (right - left, bottom - top, left, top)


def clip(rect, origin, fb):
    x0 = max(rect[0] - origin[0], 0)
    y0 = max(rect[1] - origin[1], 0)
    x1 = min(rect[2] - origin[0], fb[0])
    y1 = min(rect[3] - origin[1], fb[1])
    if x1 <= x0 or y1 <= y0:
        return (0, 0)
    return (x1 - x0, y1 - y0)


# ---------------------------------------------------------------- registry
def registry_values(names):
    out = {}
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, REG_PATH) as k:
        for n in names:
            try:
                out[n] = winreg.QueryValueEx(k, n)[0]
            except FileNotFoundError:
                out[n] = None
    return out


def save_registry():
    state = registry_values(TOUCHED)
    with open(SAVED, 'w', encoding='utf-8') as f:
        json.dump({k: (list(v) if isinstance(v, bytes) else v)
                   for k, v in state.items()}, f)
    print('saved registry values: %s' % state)


def restore_registry():
    if not os.path.exists(SAVED):
        return
    with open(SAVED, encoding='utf-8') as f:
        state = json.load(f)
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, REG_PATH, 0,
                        winreg.KEY_SET_VALUE) as k:
        for name, value in state.items():
            if value is None:
                try:
                    winreg.DeleteValue(k, name)
                except FileNotFoundError:
                    pass
            else:
                winreg.SetValueEx(
                    k, name, 0,
                    winreg.REG_SZ if isinstance(value, str) else winreg.REG_DWORD,
                    value)
    print('registry restored')


def write_config(extra_ports, log_level=None):
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, REG_PATH, 0,
                        winreg.KEY_SET_VALUE) as k:
        winreg.SetValueEx(k, 'RfbPort', 0, winreg.REG_DWORD, MAIN_PORT)
        winreg.SetValueEx(k, 'LoopbackOnly', 0, winreg.REG_DWORD, 1)
        winreg.SetValueEx(k, 'AllowLoopback', 0, winreg.REG_DWORD, 1)
        winreg.SetValueEx(k, 'AcceptRfbConnections', 0, winreg.REG_DWORD, 1)
        winreg.SetValueEx(k, 'ExtraPorts', 0, winreg.REG_SZ, extra_ports)
        if log_level is not None:
            winreg.SetValueEx(k, 'LogLevel', 0, winreg.REG_DWORD, log_level)


# ------------------------------------------------------------------ server
def port_is_listening(port):
    out = subprocess.run(['netstat', '-ano'], capture_output=True, text=True,
                         errors='replace').stdout
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 4 and parts[1].endswith(':%d' % port) and \
                parts[3] == 'LISTENING':
            return True
    return False


def start_server():
    for port in [MAIN_PORT] + list(range(BASE_EXTRA_PORT, BASE_EXTRA_PORT + 8)):
        if port_is_listening(port):
            raise SystemExit('port %d is already in use, aborting' % port)
    proc = subprocess.Popen([EXE], cwd=os.path.dirname(EXE),
                            creationflags=subprocess.DETACHED_PROCESS |
                            subprocess.CREATE_NEW_PROCESS_GROUP)
    deadline = time.time() + 20
    while time.time() < deadline:
        if port_is_listening(MAIN_PORT):
            time.sleep(1.0)  # let the extra servers come up
            return proc
        time.sleep(0.5)
    proc.kill()
    raise SystemExit('server did not start listening')


def stop_server(proc):
    subprocess.run(['taskkill', '/T', '/F', '/PID', str(proc.pid)],
                   capture_output=True)
    time.sleep(1.5)


def probe(port):
    password = stored_password()
    try:
        c = RfbClient('127.0.0.1', port, password or None)
    except (EOFError, ConnectionError, OSError):
        # The server drops connections whose view port is empty.
        return (0, 0)
    dim = (c.width, c.height)
    c.close()
    return dim


def control(*args):
    subprocess.run([EXE, '-controlapp'] + list(args), cwd=os.path.dirname(EXE),
                   timeout=30)
    time.sleep(1.0)


# --------------------------------------------------------------------- log
def log_rects(pid):
    """View port rectangles logged by one server instance (x, y, w, h)."""
    if not os.path.exists(LOG_FILE):
        return []
    with open(LOG_FILE, 'rb') as f:
        text = f.read().decode('utf-16', errors='replace')
    marker = '[%d/' % pid
    pat = re.compile(r'View port coordinates: \((-?\d+), (-?\d+) (\d+)x(\d+)\)')
    out = []
    for line in text.splitlines():
        if line.startswith(marker):
            m = pat.search(line)
            if m:
                out.append(tuple(int(g) for g in m.groups()))
    return out


def calibrate_origin(pid, configured):
    """Derives the virtual screen origin the server used, from its log."""
    want = (configured[2] - configured[0], configured[3] - configured[1])
    for (x, y, w, h) in log_rects(pid):
        if (w, h) == want:
            return (configured[0] - x, configured[1] - y)
    return None


# -------------------------------------------------------------------- main
def main():
    layout = get_layout()
    monitors = layout['monitors']
    vx, vy, vw, vh = layout['virtual']
    origin = (vx, vy)
    server_monitors = monitors
    print('monitors (physical px): %s' % monitors)
    print('virtual desktop: origin (%d,%d) size %dx%d' % (vx, vy, vw, vh))
    print('non DPI aware view: %s' % (layout['raw_virtual'],))

    entries = []
    for i, mon in enumerate(monitors):
        entries.append('%d:%s' % (BASE_EXTRA_PORT + i, rect_str(mon)))
    full_rect = [vx, vy, vx + vw, vy + vh]
    full_port = BASE_EXTRA_PORT + len(monitors)
    entries.append('%d:%s' % (full_port, rect_str(full_rect)))
    print('extra ports: %s' % ','.join(entries))

    save_registry()
    proc = None
    try:
        write_config(','.join(entries), log_level=10)
        proc = start_server()
        print('test server pid=%d' % proc.pid)

        # The first connection initializes the desktop, it may still see an
        # empty frame buffer.
        probe(MAIN_PORT)
        time.sleep(1.0)
        fb = probe(MAIN_PORT)
        print('frame buffer reported by the main port: %dx%d' % fb)

        baseline = {port: probe(port)
                    for port in [BASE_EXTRA_PORT + i for i in range(len(monitors))]
                    + [full_port]}

        calibrated = calibrate_origin(proc.pid, full_rect)
        print('server side virtual screen origin (from log): %s' % (calibrated,))
        check('server origin matches the monitor layout', calibrated, origin)

        print('\n1) baseline: every extra port shows its mapped region')
        check('%d main port = whole desktop' % MAIN_PORT, fb, (vw, vh))
        for i, mon in enumerate(monitors):
            port = BASE_EXTRA_PORT + i
            check('%d monitor %d %s' % (port, i + 1, rect_str(mon)),
                  baseline[port], clip(mon, origin, fb))
        check('%d full desktop' % full_port, baseline[full_port],
              clip(full_rect, origin, fb))

        print('\n2) -shareprimary: main port follows, extra ports keep regions')
        control('-shareprimary')
        primary = (server_monitors[0][2] - server_monitors[0][0],
                   server_monitors[0][3] - server_monitors[0][1])
        check('%d main port = primary display' % MAIN_PORT, probe(MAIN_PORT),
              primary)
        for i, mon in enumerate(monitors):
            port = BASE_EXTRA_PORT + i
            check('%d monitor %d unchanged' % (port, i + 1), probe(port),
                  baseline[port])
        check('%d full desktop unchanged' % full_port, probe(full_port),
              baseline[full_port])

        if len(monitors) > 1:
            print('\n3) -sharedisplay 2: main port follows, extra ports keep regions')
            control('-sharedisplay', '2')
            mon = server_monitors[1]
            check('%d main port = display 2' % MAIN_PORT, probe(MAIN_PORT),
                  (mon[2] - mon[0], mon[3] - mon[1]))
            for i, mon in enumerate(monitors):
                port = BASE_EXTRA_PORT + i
                check('%d monitor %d unchanged' % (port, i + 1), probe(port),
                      baseline[port])
            check('%d full desktop unchanged' % full_port, probe(full_port),
                  baseline[full_port])

        print('\n4) -sharefull restores the whole desktop on the main port')
        control('-sharefull')
        check('%d main port = whole desktop' % MAIN_PORT, probe(MAIN_PORT),
              fb)
    finally:
        if proc is not None:
            stop_server(proc)
        restore_registry()

    failed = [r for r in results if not r[1]]
    print('\n%d checks, %d failed' % (len(results), len(failed)))
    for name, ok, got, expected in failed:
        print('  FAILED: %s got=%s expected=%s' % (name, got, expected))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
