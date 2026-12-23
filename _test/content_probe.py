"""Checks that an extra RFB port really shows the pixels of its mapped monitor.

A notepad window is opened as a known, bright, well defined probe: for every
monitor the script maps one extra port, reads a full Raw frame and compares
the average colour of the notepad rectangle (and of the whole monitor) with a
screen capture of the same area.

Run it while no other TightVNC instance uses the desktop duplication API or
the ports 5991..5998 (see README).
"""
import ctypes
import os
import subprocess
import sys
import time
from ctypes import wintypes

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import verify  # noqa: E402
from rfb_probe import RfbClient, stored_password  # noqa: E402
from monitors import get_layout  # noqa: E402

gdi32 = ctypes.windll.gdi32
user32 = ctypes.windll.user32


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [('biSize', wintypes.DWORD), ('biWidth', wintypes.LONG),
                ('biHeight', wintypes.LONG), ('biPlanes', wintypes.WORD),
                ('biBitCount', wintypes.WORD), ('biCompression', wintypes.DWORD),
                ('biSizeImage', wintypes.DWORD),
                ('biXPelsPerMeter', wintypes.LONG),
                ('biYPelsPerMeter', wintypes.LONG),
                ('biClrUsed', wintypes.DWORD),
                ('biClrImportant', wintypes.DWORD)]


class BITMAPINFO(ctypes.Structure):
    _fields_ = [('bmiHeader', BITMAPINFOHEADER), ('bmiColors', wintypes.DWORD * 3)]


def capture(rect):
    """Screen pixels of a rectangle as a list of rows of (B, G, R)."""
    user32.SetThreadDpiAwarenessContext(ctypes.c_void_p(-4))
    left, top, right, bottom = rect
    w, h = right - left, bottom - top
    hdc_screen = user32.GetDC(None)
    hdc_mem = gdi32.CreateCompatibleDC(hdc_screen)
    bmi = BITMAPINFO()
    bmi.bmiHeader.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    bmi.bmiHeader.biWidth = w
    bmi.bmiHeader.biHeight = -h  # top-down
    bmi.bmiHeader.biPlanes = 1
    bmi.bmiHeader.biBitCount = 32
    bits = ctypes.c_void_p()
    hbmp = gdi32.CreateDIBSection(hdc_mem, ctypes.byref(bmi), 0,
                                 ctypes.byref(bits), None, 0)
    gdi32.SelectObject(hdc_mem, hbmp)
    if not gdi32.BitBlt(hdc_mem, 0, 0, w, h, hdc_screen, left, top, 0x00CC0020):
        raise RuntimeError('BitBlt failed')
    buf = ctypes.string_at(bits, w * h * 4)
    gdi32.DeleteObject(hbmp)
    gdi32.DeleteDC(hdc_mem)
    user32.ReleaseDC(None, hdc_screen)
    return buf


def mean(buf, rect, origin):
    """Average (B, G, R) of rect (screen coordinates) inside a captured frame."""
    x0 = rect[0] - origin[0]
    y0 = rect[1] - origin[1]
    w = rect[2] - rect[0]
    frame_w = origin[2]
    s = [0, 0, 0]
    n = 0
    for y in range(y0, y0 + rect[3] - rect[1]):
        row = (y * frame_w + x0) * 4
        for x in range(0, w * 4, 4):
            i = row + x
            s[0] += buf[i]
            s[1] += buf[i + 1]
            s[2] += buf[i + 2]
            n += 1
    return tuple(v / n for v in s)


def connect(port, tries=8):
    last = None
    for _ in range(tries):
        try:
            return RfbClient('127.0.0.1', port, stored_password() or None)
        except (EOFError, ConnectionError, OSError) as e:
            last = e
            time.sleep(1.0)
    raise last


def read_frame(client, rect):
    x, y, w, h = rect
    client.set_pixel_format_32bpp()
    client.set_encodings([0])
    client.request_update(x, y, w, h, incremental=0)
    client.read_update()
    time.sleep(0.5)
    client.request_update(x, y, w, h, incremental=0)
    rects, pixels = client.read_update()
    return pixels[(x, y, w, h)]


def notepad_rect(pid):
    result = []

    def cb(hwnd, lparam):
        pid_win = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid_win))
        if pid_win.value == pid and user32.IsWindowVisible(hwnd):
            r = wintypes.RECT()
            user32.GetWindowRect(hwnd, ctypes.byref(r))
            if r.right - r.left > 50 and r.bottom - r.top > 50:
                result.append((r.left, r.top, r.right, r.bottom))
        return True

    user32.EnumWindows(ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND,
                                         wintypes.LPARAM)(cb), 0)
    return result[0] if result else None


def dist(a, b):
    return max(abs(a[i] - b[i]) for i in range(3))


ES_CONTINUOUS = 0x80000000
ES_SYSTEM_REQUIRED = 0x00000001
ES_DISPLAY_REQUIRED = 0x00000002


def main():
    # Keep the display awake, a powered down display makes every capture black.
    ctypes.windll.kernel32.SetThreadExecutionState(
        ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED)
    layout = get_layout()
    monitors = layout['monitors']
    origin = (layout['virtual'][0], layout['virtual'][1], layout['virtual'][2])
    entries = ','.join('%d:%s' % (verify.BASE_EXTRA_PORT + i, verify.rect_str(m))
                       for i, m in enumerate(monitors))

    verify.save_registry()
    proc = None
    popup = None
    try:
        verify.write_config(entries)
        proc = verify.start_server()
        time.sleep(2.0)
        clients = [connect(verify.BASE_EXTRA_PORT + i) for i in range(len(monitors))]
        for i in range(len(monitors)):
            read_frame(clients[i], (0, 0, monitors[i][2] - monitors[i][0],
                                    monitors[i][3] - monitors[i][1]))

        popup = subprocess.Popen(['notepad.exe'])
        time.sleep(2.5)
        probe_rect = notepad_rect(popup.pid)
        if probe_rect is None:
            raise SystemExit('notepad window not found')
        print('notepad window: %s' % (probe_rect,))

        ok_all = True
        print('\nmonitor  port   area       vnc (B,G,R)           screen (B,G,R)        delta')
        for i, m in enumerate(monitors):
            frame = read_frame(clients[i],
                               (0, 0, m[2] - m[0], m[3] - m[1]))
            shot = capture(m)
            for name, rect in [('monitor', m), ('notepad', probe_rect)]:
                if rect[2] <= m[0] or rect[0] >= m[2] or rect[3] <= m[1] or rect[3] <= m[1]:
                    continue
                if rect[0] < m[0] or rect[1] < m[1] or rect[2] > m[2] or rect[3] > m[3]:
                    continue
                v = mean(frame, rect, (m[0], m[1], m[2] - m[0]))
                s = mean(shot, rect, (m[0], m[1], m[2] - m[0]))
                d = dist(v, s)
                ok = d <= 12
                ok_all = ok_all and ok
                print('%-8d %-5d %-10s %-21s %-21s %-6.1f %s' %
                      (i + 1, verify.BASE_EXTRA_PORT + i, name,
                       tuple(round(x, 1) for x in v),
                       tuple(round(x, 1) for x in s), d,
                       'PASS' if ok else 'FAIL'))
        for c in clients:
            c.close()
        return 0 if ok_all else 1
    finally:
        if popup is not None:
            popup.kill()
        if proc is not None:
            verify.stop_server(proc)
        verify.restore_registry()
        ctypes.windll.kernel32.SetThreadExecutionState(ES_CONTINUOUS)


if __name__ == '__main__':
    sys.exit(main())
