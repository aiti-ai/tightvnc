"""Checks the mouse position mapping of an extra RFB server.

It connects to an extra port mapped to a monitor, sends a pointer event at a
known client position and compares the resulting system cursor position with
the expected screen position.  The cursor is restored afterwards.
"""
import ctypes
import json
import os
import struct
import sys
import time
import winreg

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import verify  # noqa: E402  (reuses the server/registry helpers)
from rfb_probe import RfbClient, stored_password  # noqa: E402
from monitors import get_layout  # noqa: E402


class POINT(ctypes.Structure):
    _fields_ = [('x', ctypes.c_long), ('y', ctypes.c_long)]


def get_cursor():
    p = POINT()
    ctypes.windll.user32.GetCursorPos(ctypes.byref(p))
    return (p.x, p.y)


def set_cursor(pos):
    ctypes.windll.user32.SetCursorPos(pos[0], pos[1])


def send_pointer(client, x, y, mask=0):
    client.sock.sendall(struct.pack('>BBHH', 5, mask, x, y))


def to_physical(point, raw_monitors, aware_monitors):
    """Converts a point from the (non DPI aware) server space to physical px."""
    for raw, aware in zip(raw_monitors, aware_monitors):
        if raw[0] <= point[0] < raw[2] and raw[1] <= point[1] < raw[3]:
            sx = (aware[2] - aware[0]) / float(raw[2] - raw[0])
            sy = (aware[3] - aware[1]) / float(raw[3] - raw[1])
            return (int(round(aware[0] + (point[0] - raw[0]) * sx)),
                    int(round(aware[1] + (point[1] - raw[1]) * sy)))
    return point


def main():
    layout = get_layout()
    raw = layout['raw_monitors']
    aware = layout['monitors']

    # Use the second monitor (index 1) as the target, if there is one.
    idx = 1 if len(raw) > 1 else 0
    target = raw[idx]
    port = verify.BASE_EXTRA_PORT
    entries = '%d:%s' % (port, verify.rect_str(target))

    verify.save_registry()
    proc = None
    old = get_cursor()
    try:
        verify.write_config(entries)
        proc = verify.start_server()
        verify.probe(verify.MAIN_PORT)
        time.sleep(1.0)

        client = RfbClient('127.0.0.1', port, stored_password() or None)
        # Ask for an update so that the server starts its normal phase.
        client.set_pixel_format_32bpp()
        client.set_encodings([0])
        client.request_update(0, 0, 16, 16, incremental=0)
        time.sleep(0.5)

        print('cursor before: %s' % (get_cursor(),))
        cx, cy = 100, 100
        send_pointer(client, cx, cy)
        time.sleep(0.8)
        got = get_cursor()
        print('cursor after : %s' % (got,))
        client.close()

        expected_server_space = (target[0] + cx, target[1] + cy)
        expected = to_physical(expected_server_space, raw, aware)
        print('monitor      : %s' % (target,))
        print('port rect    : %s' % entries)
        print('client point : (%d,%d)' % (cx, cy))
        print('expected     : %s (physical)' % (expected,))
        print('got          : %s' % (got,))
        dx = abs(got[0] - expected[0])
        dy = abs(got[1] - expected[1])
        ok = dx <= 4 and dy <= 4
        print('delta        : (%d,%d) -> %s' % (dx, dy, 'PASS' if ok else 'FAIL'))
        return 0 if ok else 1
    finally:
        set_cursor(old)
        if proc is not None:
            verify.stop_server(proc)
        verify.restore_registry()


if __name__ == '__main__':
    sys.exit(main())
