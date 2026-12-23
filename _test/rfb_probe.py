"""Minimal RFB (VNC) client used to verify TightVNC server view ports.

Only the Raw encoding is requested, so the server sends plain pixel data.
Supports VNC authentication (DES with bit-reversed key bytes, as used by
the VNC protocol).
"""
import socket
import struct
import sys

try:
    from Crypto.Cipher import DES
except ImportError:  # pragma: no cover
    DES = None


def _reverse_bits(b):
    r = 0
    for i in range(8):
        r = (r << 1) | ((b >> i) & 1)
    return r


def vnc_response(challenge, password):
    key = password.ljust(8, b'\0')[:8]
    rkey = bytes(_reverse_bits(c) for c in key)
    des = DES.new(rkey, DES.MODE_ECB)
    return des.encrypt(challenge)


class RfbClient:
    def __init__(self, host, port, password=None, timeout=15):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(timeout)
        self.f = self.sock.makefile('rb')
        self.password = password
        self.width = 0
        self.height = 0
        self.name = ''
        self.pf = None
        self._handshake()

    def _read(self, n):
        data = self.f.read(n)
        if len(data) != n:
            raise EOFError('short read: %d/%d' % (len(data), n))
        return data

    def _handshake(self):
        version = self._read(12)
        if not version.startswith(b'RFB '):
            raise RuntimeError('bad version line: %r' % version)
        major = int(version[4:7])
        minor = int(version[8:11])
        if (major, minor) < (3, 8):
            minor = 3
        self.sock.sendall(b'RFB %03d.%03d\n' % (major, minor))
        if minor >= 7:
            n = self._read(1)[0]
            if n == 0:
                reason_len = struct.unpack('>I', self._read(4))[0]
                raise RuntimeError('server refused: %r' % self._read(reason_len))
            types = list(self._read(n))
            if self.password is not None and 2 in types:
                sec = 2
            elif 1 in types:
                sec = 1
            elif 2 in types:
                sec = 2
            else:
                raise RuntimeError('unsupported security types %r' % types)
            self.security_types = types
            self.sock.sendall(bytes([sec]))
        else:
            sec = struct.unpack('>I', self._read(4))[0]
            self.security_types = [sec]
        if sec == 2:
            challenge = self._read(16)
            if not self.password or DES is None:
                raise RuntimeError('password required for VNC authentication')
            self.sock.sendall(vnc_response(challenge, self.password))
        if minor >= 8 or sec == 2:
            result = struct.unpack('>I', self._read(4))[0]
            if result != 0:
                if minor >= 8:
                    reason_len = struct.unpack('>I', self._read(4))[0]
                    raise RuntimeError('auth failed: %r' % self._read(reason_len))
                raise RuntimeError('auth failed')
        # ClientInit: shared = 1
        self.sock.sendall(b'\x01')
        # ServerInit
        self.width, self.height = struct.unpack('>HH', self._read(4))
        self.pf = self._read(16)
        name_len = struct.unpack('>I', self._read(4))[0]
        self.name = self._read(name_len).decode('latin-1')

    def set_encodings(self, codes):
        msg = struct.pack('>BBH', 2, 0, len(codes))
        for c in codes:
            msg += struct.pack('>i', c)
        self.sock.sendall(msg)

    def set_pixel_format_32bpp(self):
        # Keep the server pixel format (request nothing) but be explicit:
        # 32 bpp, depth 24, little endian, true colour, 8/8/8, shifts 16/8/0
        pf = struct.pack('>BBBBHHHBBB3x', 32, 24, 0, 1, 255, 255, 255, 16, 8, 0)
        self.sock.sendall(struct.pack('>Bxxx', 0) + pf)
        self.pf = pf
        self.bpp = 4

    def request_update(self, x, y, w, h, incremental=0):
        self.sock.sendall(struct.pack('>BBHHHH', 3, incremental, x, y, w, h))

    def read_update(self, want_pixels=True):
        """Read one FramebufferUpdate message.

        Returns (rects, pixels) where rects is a list of (x, y, w, h, enc)
        and pixels maps (x, y, w, h) -> bytes for Raw rectangles.
        """
        while True:
            msg = self._read(1)[0]
            if msg == 0:
                break
            if msg == 1:  # SetColourMapEntries
                pad = self._read(1)
                first, num = struct.unpack('>HH', self._read(4))
                self._read(num * 6)
                continue
            if msg == 2:  # Bell
                continue
            if msg == 3:  # ServerCutText
                self._read(3)
                length = struct.unpack('>I', self._read(4))[0]
                self._read(length)
                continue
            raise RuntimeError('unexpected message type %d' % msg)
        pad, nrects = struct.unpack('>BH', self._read(3))
        rects = []
        pixels = {}
        for _ in range(nrects):
            x, y, w, h, enc = struct.unpack('>HHHHi', self._read(12))
            rects.append((x, y, w, h, enc))
            if enc == 0 and want_pixels:  # Raw
                bpp = getattr(self, 'bpp', 4)
                data = self._read(w * h * bpp)
                pixels[(x, y, w, h)] = data
            elif enc == -223:  # DesktopSize
                self.width, self.height = w, h
            elif enc == -232:  # PointerPos
                pass
            elif enc == -239:  # RichCursor
                bpp = getattr(self, 'bpp', 4)
                self._read(w * h * bpp)
                self._read((w + 7) // 8 * h)
            elif enc == -240:  # XCursor
                self._read(w * 6)
                self._read((w + 7) // 8 * h)
            elif enc == 1:  # CopyRect
                self._read(4)
            else:
                raise RuntimeError('unsupported encoding %d in reply' % enc)
        return rects, pixels

    def close(self):
        try:
            self.f.close()
        except Exception:
            pass
        try:
            self.sock.close()
        except Exception:
            pass


VNC_KEY = bytes([23, 82, 107, 6, 35, 78, 88, 7])


def stored_password():
    """Decrypt the VNC password stored in HKCU\\Software\\TightVNC\\Server."""
    import winreg
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r'Software\TightVNC\Server') as k:
        crypt, _ = winreg.QueryValueEx(k, 'Password')
    rkey = bytes(_reverse_bits(c) for c in VNC_KEY)
    return DES.new(rkey, DES.MODE_ECB).decrypt(bytes(crypt)).rstrip(b'\0')


if __name__ == '__main__':
    port = int(sys.argv[1])
    pw = sys.argv[2].encode() if len(sys.argv) > 2 else stored_password()
    c = RfbClient('127.0.0.1', port, pw)
    print('port=%d size=%dx%d name=%r sec=%r' % (port, c.width, c.height, c.name, c.security_types))
    c.close()
