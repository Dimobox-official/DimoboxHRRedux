"""Small read-only VPK 1/2 directory reader. No path extraction."""
from pathlib import Path
import struct
import zlib


def ensure(ok, text):
    if not ok:
        raise ValueError(text)


class VPK:
    def __init__(self, path):
        self.path = Path(path)
        ensure(self.path.name.lower().endswith('_dir.vpk'), 'Expected a VPK directory')
        self.files = {}
        ensure(self.path.stat().st_size <= 256 * 1024 * 1024, 'Directory VPK too large')
        data = self.path.read_bytes()
        magic, version, tree = struct.unpack_from('<III', data)
        ensure(magic==0x55AA1234 and version in (1,2), 'Unknown VPK format')
        pos = 12 if version == 1 else 28
        self.inline = pos+tree
        ensure(self.inline <= len(data), 'Directory extends beyond file')

        def word():
            nonlocal pos
            end = data.index(b'\x00', pos, self.inline)
            text = data[pos:end].decode('utf-8','surrogateescape')
            pos = end+1
            return text

        while ext := word():
            while directory := word():
                while name := word():
                    crc, pre, volume, off, size, marker = struct.unpack_from('<IHHIIH',data,pos)
                    pos += 18
                    ensure(marker==0xffff and pos+pre<=self.inline, 'Malformed VPK record')
                    prefix = '' if directory==' ' else directory+'/'
                    suffix = '' if ext==' ' else '.'+ext
                    key = (prefix+name+suffix).lower().replace('\\','/')
                    self.files[key] = (crc,data[pos:pos+pre],volume,off,size)
                    pos += pre
        ensure(pos==self.inline, 'Invalid VPK tree length')

    def read(self, path):
        key = str(path).lower().replace('\\','/')
        crc, data, volume, off, size = self.files[key]
        ensure(size <= 64 * 1024 * 1024, 'Weapon resource too large')
        if size:
            if volume == 0x7fff:
                source = self.path
                off += self.inline
            else:
                source = self.path.with_name(self.path.name[:-8] + f'_{volume:03d}.vpk')
            with source.open('rb') as fp:
                fp.seek(off)
                chunk = fp.read(size)
                ensure(len(chunk)==size, 'Incomplete entry: '+key)
                data += chunk
        ensure(zlib.crc32(data)==crc, 'CRC mismatch: '+key)
        return data
