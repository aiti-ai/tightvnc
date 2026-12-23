"""Queries the Windows monitor layout.

The layout is returned in physical pixels, in the coordinate space a
per monitor DPI aware process sees (the TightVNC server declares
PerMonitorV2 in its manifest, and its frame buffer uses the same space).
The non DPI aware view is returned as well, for diagnostics.
"""
import ctypes
import json
import sys
from ctypes import wintypes


class RECT(ctypes.Structure):
    _fields_ = [('left', wintypes.LONG), ('top', wintypes.LONG),
                ('right', wintypes.LONG), ('bottom', wintypes.LONG)]


MONITORENUMPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HMONITOR,
                                    wintypes.HDC, ctypes.POINTER(RECT),
                                    wintypes.LPARAM)


def _query():
    user32 = ctypes.windll.user32
    monitors = []

    def cb(hmon, hdc, lprc, data):
        r = lprc.contents
        monitors.append([r.left, r.top, r.right, r.bottom])
        return True

    user32.EnumDisplayMonitors(None, None, MONITORENUMPROC(cb), 0)
    # SM_XVIRTUALSCREEN=76, SM_YVIRTUALSCREEN=77,
    # SM_CXVIRTUALSCREEN=78, SM_CYVIRTUALSCREEN=79
    virtual = [user32.GetSystemMetrics(i) for i in range(76, 80)]
    return monitors, virtual


# Non DPI aware view, captured before the thread context is changed.
RAW_MONITORS, RAW_VIRTUAL = _query()


def get_layout():
    # DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 = -4
    ctypes.windll.user32.SetThreadDpiAwarenessContext(ctypes.c_void_p(-4))
    monitors, virtual = _query()
    return {
        'monitors': monitors,
        'virtual': virtual,
        'raw_monitors': RAW_MONITORS,
        'raw_virtual': RAW_VIRTUAL,
    }


if __name__ == '__main__':
    json.dump(get_layout(), sys.stdout)
    sys.stdout.write('\n')
