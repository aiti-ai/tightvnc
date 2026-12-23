#!/usr/bin/env python3
"""Minimal RFB client probe: connect to a TightVNC server (None auth),
complete the 3.8 handshake and print the ServerInit framebuffer dimensions.

Usage: python _rfb_probe.py <host> <port> [port2 ...]
"""
import socket
import struct
import sys


def probe(host, port, timeout=8.0):
    s = socket.create_connection((host, port), timeout=timeout)
    try:
        # 1. Server sends its protocol version.
        banner = s.recv(12)
        # 2. Client replies with the same version.
        s.sendall(b"RFB 003.008\n")
        # 3. Read number of security types (>=3.7: 1 byte).
        n = struct.unpack(">B", recv_exact(s, 1))[0]
        types = recv_exact(s, n)
        # 4. Pick NONE (1) if offered, else the first one.
        if 1 in types:
            chosen = 1
        else:
            chosen = types[0]
        s.sendall(struct.pack(">B", chosen))
        # 5. Security result (4 bytes; server sends 0 on success for >=3.8).
        sec_result = struct.unpack(">I", recv_exact(s, 4))[0]
        if sec_result != 0:
            raise RuntimeError("security result != 0 (%d)" % sec_result)
        # 6. ClientInit: shared flag (1 byte).
        s.sendall(b"\x01")
        # 7. ServerInit: width, height, pixel-format(16), name-len, name.
        width, height = struct.unpack(">HH", recv_exact(s, 4))
        pf = recv_exact(s, 16)
        (name_len,) = struct.unpack(">I", recv_exact(s, 4))
        name = recv_exact(s, name_len)
        return width, height, name.decode("latin1", "replace")
    finally:
        s.close()


def recv_exact(s, n):
    buf = b""
    while len(buf) < n:
        chunk = s.recv(n - len(buf))
        if not chunk:
            raise RuntimeError("connection closed while reading %d bytes" % n)
        buf += chunk
    return buf


def main():
    if len(sys.argv) < 3:
        print("usage: _rfb_probe.py <host> <port> [port2 ...]")
        return 2
    host = sys.argv[1]
    for port in sys.argv[2:]:
        try:
            w, h, name = probe(host, int(port))
            print("%s:%s -> %dx%d  name=%r" % (host, port, w, h, name))
        except Exception as e:
            print("%s:%s -> ERROR: %s" % (host, port, e))
    return 0


if __name__ == "__main__":
    sys.exit(main())
