"""Read the studio animation streams of local v_ models. All transforms are row-major."""
import math
import struct
import numpy as np
from vpk import ensure


def field(data, off, fmt='i'):
    return struct.unpack_from('<'+fmt,data,off)[0]


def cstring(data, off):
    ensure(0<=off<len(data),'Invalid string offset')
    return data[off:data.index(0,off)].decode('latin1')


def matrix(q):
    x,y,z,w = q
    a = 2./(x*x+y*y+z*z+w*w)
    return [[1.-a*(y*y+z*z), a*(x*y-z*w), a*(x*z+y*w)],
            [a*(x*y+z*w), 1.-a*(x*x+z*z), a*(y*z-x*w)],
            [a*(x*z-y*w), a*(y*z+x*w), 1.-a*(x*x+y*y)]]


def rotation(angles):
    x,y,z = (angle*.5 for angle in angles)
    sx,sy,sz = map(math.sin,(x,y,z))
    cx,cy,cz = map(math.cos,(x,y,z))
    return matrix((sx*cy*cz-cx*sy*sz, cx*sy*cz+sx*cy*sz,
                   cx*cy*sz-sx*sy*cz, cx*cy*cz+sx*sy*sz))


def unpack_quat(data, at, wide):
    if wide:
        value = field(data,at,'Q')
        x,y,z = (((value>>n)&0x1fffff)/1048576.-1 for n in (0,21,42))
        sign = value>>63
    else:
        a,b,c = struct.unpack_from('<3H',data,at)
        x,y,z = (a/32768.-1,b/32768.-1,(c & 32767)/16384.-1)
        sign = c>>15
    w = math.sqrt(max(0.,1.-x*x-y*y-z*z))
    return matrix((x,y,z,-w if sign else w))


def run_values(data, at, axis, count):
    off = field(data,at+axis*2,'H')
    out = np.zeros(count)
    if off:
        pos = at+off
        cursor = 0
        while cursor<count:
            valid, total = struct.unpack_from('<BB',data,pos)
            ensure(0<valid<=total, 'Invalid animation run')
            vals = struct.unpack_from(f'<{valid}h',data,pos+2)
            limit = min(valid,count-cursor)
            out[cursor:cursor+limit] = vals[:limit]
            out[cursor+valid:cursor+total] = vals[-1]
            pos += 2+valid*2
            cursor += total
    return out


class Studio:
    def __init__(self, data):
        self.data = data
        self.bones, at = struct.unpack_from('<2i',data,156)
        ensure(0 < self.bones < 256,'Unexpected number of bones')
        self.rest = np.tile(np.eye(4),(self.bones,1,1))
        self.inv = self.rest.copy()
        self.parents = []
        self.xyz = []
        self.pos_scale = []
        self.rot_scale = []
        for bone in range(self.bones):
            pos = at+216*bone
            parent = field(data,pos+4)
            ensure(-1<=parent<bone,'Invalid parent index')
            self.parents.append(parent)
            self.rest[bone,:3,3] = struct.unpack_from('<3f',data,pos+32)
            self.rest[bone,:3,:3] = matrix(struct.unpack_from('<4f',data,pos+44))
            self.xyz.append(struct.unpack_from('<3f',data,pos+60))
            self.pos_scale.append(struct.unpack_from('<3f',data,pos+72))
            self.rot_scale.append(struct.unpack_from('<3f',data,pos+84))
            self.inv[bone,:3] = np.array(struct.unpack_from('<12f',data,pos+96)).reshape(3,4)
        self.bind_error = float(np.max(np.abs(self.skin(self.rest[None].copy())-np.eye(4))))
        ensure(self.bind_error<0.015, f'Invalid inverse bind matrices ({self.bind_error:g})')
        count,start = struct.unpack_from('<2i',data,180)
        ensure(0<count<=256, 'Unexpected animation count')
        self.anim = {}
        for i in range(count):
            desc = start+100*i
            label = cstring(data,desc+field(data,desc+4)).lower().lstrip('@')
            self.anim[label] = desc

    def skin(self, pose):
        for i,p in enumerate(self.parents):
            if p>=0:
                pose[:,i] = pose[:,p] @ pose[:,i]
        return pose @ self.inv

    def section(self, pos, count):
        data = self.data
        local = np.tile(self.rest,(count,1,1,1))
        seen = set()
        while True:
            bone,flags,skip = struct.unpack_from('<BBH',data,pos)
            if bone == 255:
                break
            ensure(bone<self.bones and bone not in seen and flags in (1,2,3,4,8,12,32,33),
                   f'Unsupported transform {bone} / {flags} at {pos}')
            seen.add(bone)
            cur = pos+4
            if flags & 34:
                local[:,bone,:3,:3] = unpack_quat(data,cur,flags&32)
                cur += 8 if flags&32 else 6
            if flags & 1:
                local[:,bone,:3,3] = struct.unpack_from('<3e',data,cur)
                cur += 6
            if flags & 8:
                angles = np.stack([run_values(data,cur,i,count) for i in range(3)],axis=1)
                angles = np.array(self.xyz[bone]) + angles*self.rot_scale[bone]
                local[:,bone,:3,:3] = np.array([rotation(v) for v in angles])
                cur += 6
            if flags & 4:
                for i in range(3):
                    local[:,bone,i,3] += run_values(data,cur,i,count)*self.pos_scale[bone][i]
            if not skip:
                break
            ensure(skip>=4 and pos+skip<len(data),'Invalid animation link')
            pos += skip
        return self.skin(local)[:,:,:3,:].astype('<f4')

    def clip(self, label):
        d = self.anim[label]
        fps,flags,frames = struct.unpack_from('<fii',self.data,d+8)
        block,offset = struct.unpack_from('<ii',self.data,d+52)
        table,span = struct.unpack_from('<ii',self.data,d+80)
        ensure(block==0 and 0<frames<2048 and 0<fps<240 and not flags&4,
               f'Unsupported animation {label}')
        if span:
            ensure(span>0 and table>0, 'Invalid section table')
            # The last frame has its own one-frame section in this MDL variant.
            chunks = []
            for first in range(0,frames-1,span):
                idx = first//span
                block,off = struct.unpack_from('<ii',self.data,d+table+idx*8)
                ensure(block==0,'Unexpected external animation')
                chunks.append(self.section(d+off,min(span,frames-1-first)))
            block,off = struct.unpack_from('<ii',self.data,d+table+(frames//span+1)*8)
            ensure(block==0,'Unexpected final section')
            chunks.append(self.section(d+off,1))
            clip = np.concatenate(chunks)
        else:
            clip = self.section(d+offset,frames)
        ensure(clip.shape==(frames,self.bones,3,4) and np.isfinite(clip).all(), 'Bad matrices')
        return fps,clip
