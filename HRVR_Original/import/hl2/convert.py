"""Convert locally supplied Source viewmodels to HVM1 + HVA1 for the PC port."""
import re
import struct
import numpy as np
from vpk import ensure
from skeleton import Studio, cstring, field

MODELS = {
    # local model stem, idle, fire, reload, draw, holster, alternate
    'crowbar':('crowbar','idle01','misscenter1','','draw','holster','hitcenter1'),
    'pistol':('pistol','idle01','fire','reload','draw','holster','fire2'),
    '357':('357','idle01','fire','reload','draw','holster',''),
    'smg1':('smg1','idle01','fire01','reload','draw','','altfire'),
    'ar2':('irifle','ir_idle','ir_fire','ir_reload','ir_draw','ir_holster','ir_fire2'),
    'shotgun':('shotgun','idle01','fire01+pump','reload1+reload2+reload3','draw','holster','altfire+pump'),
    'crossbow':('crossbow','idle','fire','reload','draw','holster',''),
    'rpg':('rpg','idle1','fire','reload','draw','',''),
    'grenade':('grenade','idle01','drawbackhigh+throw','','draw','','drawbacklow+roll'),
    'physcannon':('physcannon','idle','fire','','draw','holster','altfire'),
    'bugbait':('bugbait','idle01','drawback+throw','','draw','holster','squeeze'),
    'slam':('slam','throw_idle','throw_throw1','','throw_draw','','throw_detonate'),
    'stunstick':('stunstick','idle01','misscenter1','','draw','holster','hitcenter1'),
}
CLIPS = ('idle','fire','reload','draw','holster','alt')
VVD_VERTEX = np.dtype([('weights','<f4',3),('ids','u1',3),('count','u1'),
                       ('p','<f4',3),('n','<f4',3),('uv','<f4',2)])
SKIN_VERTEX = np.dtype([('p','<f4',3),('n','<f4',3),('ids','u1',4),('weights','<f4',3)])
ensure(VVD_VERTEX.itemsize==48 and SKIN_VERTEX.itemsize==40,'Unexpected vertex layout')


def texture(data,alpha_test):
    ensure(data[:4]==b'VTF\0' and field(data,4)==7,'Expected VTF 7')
    minor,header,w,h,flags,frames = struct.unpack_from('<IIHHIH',data,8)
    fmt,mips,lofmt,tw,th = struct.unpack_from('<IBIBB',data,52)
    ensure(0<=minor<=5 and fmt in (13,15) and frames>0 and not flags&0x4000
           and 0<w<=4096 and 0<h<=4096 and 1<=mips<=14 and w%4==0 and h%4==0,
           'Unsupported texture format')
    def length(width,height,fmt):
        return ((width+3)//4)*((height+3)//4)*(8 if fmt==13 else 16)
    pos = header+length(tw,th,lofmt)
    resources = field(data,68) if minor>=3 else 0
    ensure(0<=resources<=32,'Invalid VTF resources')
    if resources:
        pos = next(field(data,84+8*i) for i in range(resources)
                   if field(data,80+8*i,'I')&0xffffff==0x30)
    for lod in range(mips-1,0,-1):
        pos += frames*length(max(1,w>>lod),max(1,h>>lod),fmt)
    # Opaque VMTs can use alpha as a reflection mask. Retain the actual
    # BC3 alpha channel only on materials which request cutout transparency.
    blocks = np.frombuffer(data,dtype='<u8',offset=pos,count=length(w,h,fmt)//8)
    if alpha_test:
        ensure(fmt==15,'Expected BC3 alpha')
        alpha = blocks[::2]
        ramp = np.empty((len(alpha),8),dtype=np.uint16)
        ramp[:,0] = alpha&255
        ramp[:,1] = (alpha>>8)&255
        short = ramp[:,0]<=ramp[:,1]
        for i in range(1,7):
            ramp[:,1+i] = ((7-i)*ramp[:,0]+i*ramp[:,1])//7
        for i in range(1,5):
            ramp[short,1+i] = ((5-i)*ramp[short,0]+i*ramp[short,1])//5
        ramp[short,6] = 0
        ramp[short,7] = 255
    if fmt==15:
        blocks = blocks[1::2]
    pal = np.empty((len(blocks),4,4),dtype=np.uint16)
    pal[:,:,3] = 255
    for i in (0,1):
        code = (blocks>>(16*i)) & 65535
        r,g,b = code>>11, (code>>5)&63, code&31
        pal[:,i,0] = (r<<3) | (r>>2)
        pal[:,i,1] = (g<<2) | (g>>4)
        pal[:,i,2] = (b<<3) | (b>>2)
    pal[:,2,:3] = (2*pal[:,0,:3]+pal[:,1,:3])//3
    pal[:,3,:3] = (pal[:,0,:3]+2*pal[:,1,:3])//3
    if fmt==13:
        short = (blocks&65535)<=((blocks>>16)&65535)
        pal[short,2,:3] = (pal[short,0,:3]+pal[short,1,:3])//2
        pal[short,3,:3] = 0
    ix = (blocks[:,None]>>np.arange(32,64,2,dtype=np.uint64))&3
    rgba = pal[np.arange(len(blocks))[:,None],ix]
    if alpha_test:
        ai = (alpha[:,None]>>np.arange(16,64,3,dtype=np.uint64))&7
        rgba[:,:,3] = ramp[np.arange(len(alpha))[:,None],ai]
    rgba = rgba.reshape(h//4,w//4,4,4,4).transpose(0,2,1,3,4)
    return w,h,rgba.astype('u1').tobytes()


def clean(p):
    return p.replace('\\','/').strip().lower()


def material(mdl, index, models, textures):
    total,start,count,paths = struct.unpack_from('<4i',mdl,204)
    ensure(0<=index<total and 0<count<128,'Bad material slot')
    entry = start+index*64
    stem = cstring(mdl,entry+field(mdl,entry))
    for j in range(count):
        folder = cstring(mdl,field(mdl,paths+4*j))
        path = clean('materials/'+folder+stem+'.vmt')
        if path in models.files:
            break
    else:
        raise ValueError(f'No VMT for {stem}')
    vmt = models.read(path).decode('latin1')
    ensure(not re.search(r'(?i)\$translucent"?\s+"?1',vmt),'Unsupported translucent material')
    alpha_test = bool(re.search(r'(?i)\$alphatest"?\s+"?1',vmt))
    match = re.search(r'(?i)\$basetexture"?\s+"?([^"\r\n]+)',vmt)
    ensure(match,'No base texture in '+path)
    vtf = 'materials/'+clean(match[1])+'.vtf'
    w,h,rgba = texture(textures.read(vtf),alpha_test)
    return path,vtf,w,h,rgba


def geometry(mdl,vvd,vtx):
    ensure(mdl[:4]==b'IDST' and field(mdl,4) in (44,46,48) and field(mdl,76)==len(mdl),
           'Invalid MDL')
    ensure(vvd[:4]==b'IDSV' and field(vvd,4)==4 and field(vtx,0)==7,'Unsupported VVD/VTX')
    ensure(field(mdl,8)==field(vvd,8)==field(vtx,16),'Mismatched MDL/VVD/VTX')
    ensure(field(vvd,12)==1 and field(vvd,48)==0 and field(mdl,232)==field(vtx,28)==1,
           'Expected a single body part and LOD without fixups')
    body = field(mdl,236)
    model = body+field(mdl,body+12)
    total,mesh_offset,verts,vert_offset = struct.unpack_from('<4i',mdl,model+72)
    ensure(field(mdl,body+4)==1 and field(vvd,16)==verts and vert_offset==0 and 1<=total<=64,
           'Unsupported body layout')
    v = np.frombuffer(vvd,VVD_VERTEX,count=verts,offset=field(vvd,56))
    skin_count,skin_families,skin_start = struct.unpack_from('<3i',mdl,220)
    ensure(skin_families>=1,'No skin')
    skin = np.frombuffer(mdl,'<u2',count=skin_count,offset=skin_start)
    x = field(vtx,32)
    for _ in range(2):
        ensure(field(vtx,x)==1,'Expected single VTX model/LOD')
        x += field(vtx,x+4)
    ensure(field(vtx,x)==total,'Mesh count differs')
    mesh_start = x+field(vtx,x+4)
    for i in range(total):
        material_ref,_,length,first = struct.unpack_from('<4i',mdl,model+mesh_offset+i*116)
        ensure(0<=material_ref<skin_count and 0<=first<first+length<=verts,'Bad submesh')
        mesh = mesh_start+9*i
        ensure(field(vtx,mesh)==1,'Expected one strip group')
        group = mesh+field(vtx,mesh+4)
        n,vo,count,io,strips,so = struct.unpack_from('<6i',vtx,group)
        ensure(n>0 and strips==1 and count>0 and count%3==0,'Unsupported strip layout')
        ns,start,_,_,_,flags = struct.unpack_from('<4ihB',vtx,group+so)
        ensure(flags==1 and ns==count and start==0,'Expected triangle list')
        local = np.ndarray((n,),dtype='<u2',buffer=vtx,offset=group+vo+4,strides=(9,))
        indices = np.frombuffer(vtx,'<u2',count=count,offset=group+io)
        ensure(local.max()<length and indices.max()<n,'Index out of range')
        yield int(skin[material_ref]),v[first+local[indices].astype(np.int32)]


def bind_vertices(v, studio):
    out = np.zeros(len(v),SKIN_VERTEX)
    out['p'],out['n'] = v['p'],v['n']
    valid = np.arange(3)[None,:]<v['count'][:,None]
    ensure(np.all((v['count']>=1)&(v['count']<=3)),'Unexpected bone count')
    out['ids'][:,:3] = np.where(valid,v['ids'],0)
    out['weights'] = np.where(valid,v['weights'],0)
    sums = out['weights'].sum(axis=1)
    ensure(np.all(out['ids']<studio.bones) and np.all(out['weights']>=0)
           and np.allclose(sums,1,atol=.001),'Bad skin weights')
    out['weights'] /= sums[:,None]
    return out


def deform(skin,transforms):
    m = np.einsum('nk,nkij->nij',skin['weights'],transforms[skin['ids'][:,:3]])
    p = np.einsum('nij,nj->ni',m[:,:,:3],skin['p'])+m[:,:,3]
    n = np.einsum('nij,nj->ni',m[:,:,:3],skin['n'])
    lengths = np.linalg.norm(n,axis=1)
    ensure(np.isfinite(p).all() and np.all(lengths>0.1),'Invalid skinned geometry')
    n /= lengths[:,None]
    return p,n


def clips(studio, labels):
    for name,group in zip(CLIPS,labels):
        if not group:
            continue
        tracks = [studio.clip(label) for label in group.split('+')]
        fps = tracks[0][0]
        ensure(all(f==fps for f,_ in tracks),'Different animation rates')
        yield name, fps, np.concatenate([matrices for _,matrices in tracks])


def convert(key, models, textures):
    stem,*labels = MODELS[key]
    base = f'models/weapons/v_{stem}.'
    mdl,vvd,vtx = [models.read(base+ext) for ext in ('mdl','vvd','dx90.vtx')]
    studio = Studio(mdl)
    tracks = list(clips(studio,labels))
    parts = list(geometry(mdl,vvd,vtx))
    details = {'source':base+'mdl','bones':studio.bones,'inverse_error':studio.bind_error,'meshes':[],'clips':{}}
    hvm = bytearray(struct.pack('<4sI',b'HVM1',len(parts)))
    bind = []
    for index,v in parts:
        vmt,vtf,w,h,rgba = material(mdl,index,models,textures)
        skin = bind_vertices(v,studio)
        pos,norm = deform(skin,tracks[0][2][0])
        verts = np.column_stack((pos,norm,v['uv'])).astype('<f4')
        ensure(np.isfinite(verts).all() and len(rgba)==w*h*4,'Invalid mesh data')
        hvm.extend(struct.pack('<3I',len(v),w,h))
        hvm.extend(rgba)
        hvm.extend(verts.tobytes())
        bind.append(skin)
        details['meshes'].append(dict(vmt=vmt,vtf=vtf,width=w,height=h,triangles=len(v)//3))
    bind = np.concatenate(bind)
    hva = bytearray(struct.pack('<4sIII',b'HVA1',studio.bones,len(bind),len(tracks)))
    hva.extend(bind.tobytes())
    for name,fps,frames in tracks:
        details['clips'][name] = dict(source=labels[CLIPS.index(name)],frames=len(frames),fps=fps)
        hva.extend(struct.pack('<16sIf',name.encode('ascii'),len(frames),fps))
        hva.extend(frames.astype('<f4').tobytes())
    return bytes(hvm),bytes(hva),details


def validate(hvm,hva):
    magic,count = struct.unpack_from('<4sI',hvm)
    ensure(magic==b'HVM1' and 0<count<64,'Bad HVM header')
    parts,at = [],8
    for _ in range(count):
        n,w,h = struct.unpack_from('<III',hvm,at)
        ensure(n>0 and n%3==0 and w and h,'Bad mesh')
        at += 12+w*h*4
        parts.append(np.frombuffer(hvm,'<f4',count=n*8,offset=at).reshape(n,8))
        at += n*32
    ensure(at==len(hvm),'Trailing bytes in HVM')
    all_vertices = np.concatenate(parts)
    magic,bones,n,count = struct.unpack_from('<4sIII',hva)
    ensure(magic==b'HVA1' and len(all_vertices)==n and 0<bones<256 and 0<count<=len(CLIPS),'Bad HVA header')
    records = np.frombuffer(hva,SKIN_VERTEX,count=n,offset=16)
    at = 16+n*40
    for i in range(count):
        name,total,fps = struct.unpack_from('<16sIf',hva,at)
        at += 24
        frames = np.frombuffer(hva,'<f4',count=total*bones*12,offset=at).reshape(total,bones,3,4)
        ensure(0<fps<240 and np.isfinite(frames).all(),'Corrupt clip')
        ensure(np.allclose(np.linalg.det(frames[:,:,:,:3]),1.,atol=.002),'Nonrigid animation')
        if i==0:
            ensure(name.rstrip(b'\0')==b'idle','Missing idle')
            p,norm = deform(records,frames[0])
            ensure(np.allclose(all_vertices[:,:6],np.column_stack((p,norm)),atol=.00001),
                   'Bind data and HVM disagree')
        at += frames.nbytes
    ensure(at==len(hva),'Trailing bytes in HVA')
    return len(all_vertices)//3
