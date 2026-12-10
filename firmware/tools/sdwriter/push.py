#!/usr/bin/env python3
"""Copies files onto the watch's microSD over USB while the sdwriter app runs (README.md).

  python push.py PORT --ls /              lists a folder of the card
  python push.py PORT LOCAL:REMOTE ...    copies a file, or a folder recursively
                                          (e.g. ../../sdcard/lang:/lang)

Existing files with the same name are replaced; nothing else on the card is touched."""
import sys, time, zlib
from pathlib import Path

import serial


class Watch:
    def __init__(self, port):
        self.s = serial.Serial()
        self.s.port, self.s.baudrate, self.s.timeout = port, 115200, 0.5
        self.s.dtr = self.s.rts = False   # no reset on open
        self.s.open()
        self.buf = b''

    def line(self, timeout=10):
        end = time.time() + timeout
        while time.time() < end:
            if b'\n' in self.buf:
                l, self.buf = self.buf.split(b'\n', 1)
                l = l.decode('utf-8', 'replace').strip()
                if l.startswith('@@ '):
                    return l[3:]
                continue   # boot or log output
            self.buf += self.s.read(4096)
        raise TimeoutError('no answer from the watch')

    def cmd(self, text, timeout=10):
        self.s.write(text.encode() + b'\n')
        return self.line(timeout)

    def ping(self):
        for _ in range(40):
            self.s.write(b'PING\n')
            try:
                return self.line(1)
            except TimeoutError:
                pass
        raise TimeoutError('sdwriter is not running on the watch')

    def ls(self, d):
        self.s.write(f'LS {d}\n'.encode())
        out = []
        while (l := self.line()) != 'END':
            out.append(l)
        return out

    def put(self, data, remote):
        crc = zlib.crc32(data) & 0xFFFFFFFF
        r = self.cmd(f'PUT {remote} {len(data)} {crc:08x}')
        if r != 'GO':
            raise RuntimeError(f'{remote}: {r}')
        for i in range(0, len(data), 4096):
            self.s.write(data[i:i + 4096])
        r = self.line(60)
        if not r.startswith('OK'):
            raise RuntimeError(f'{remote}: {r}')

    def mkdirs(self, remote_dir):
        parts = [p for p in remote_dir.split('/') if p]
        for i in range(1, len(parts) + 1):
            r = self.cmd('MKDIR /' + '/'.join(parts[:i]))
            if r != 'OK':
                raise RuntimeError(f'mkdir {remote_dir}: {r}')


def main():
    port, args = sys.argv[1], sys.argv[2:]
    w = Watch(port)
    print('watch:', w.ping())
    print('card (KB total, free):', w.cmd('INFO'))
    if args[:1] == ['--ls']:
        for l in w.ls(args[1]):
            print(' ', l)
        return
    t0, total = time.time(), 0
    for a in args:
        local, remote = a.rsplit(':', 1)
        local = Path(local)
        files = [(local, remote)] if local.is_file() else \
            [(f, remote.rstrip('/') + '/' + f.relative_to(local).as_posix()) for f in sorted(local.rglob('*')) if f.is_file()]
        for f, r in files:
            w.mkdirs(r.rsplit('/', 1)[0])
            data = f.read_bytes()
            w.put(data, r)
            total += len(data)
            print(f'  {r}  {len(data)} B')
    print(f'{total} B in {time.time() - t0:.1f} s')


main()
