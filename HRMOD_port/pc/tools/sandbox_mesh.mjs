// Static map builder for HR's existing .rhm/.metabin renderer. Model vertices
// are in metres with +Z up. Mesh and collision share precisely the same faces.
import {packArchive} from './source_pack.mjs'

const f32=new Float32Array(1),bits=new Uint32Array(f32.buffer)
function half(x) {
  if(!Number.isFinite(x)||Math.abs(x)>65504)throw Error('UV out of range')
  f32[0]=x
  const b=bits[0],sign=(b>>16)&32768,e=((b>>>23)&255)-112,m=b&0x7fffff
  if(e<=0)return sign|Math.round(Math.abs(x)*16777216)
  return sign|((e<<10)+((m+4096)>>13))
}
const packed=(v,w=1)=>{
  const c=n=>Math.min(1023,Math.max(0,Math.round((n+1)*511.5)))
  return (c(v[0])|(c(v[1])<<10)|(c(v[2])<<20)|(w<0?0:0xc0000000))>>>0
}
export const sub=(a,b)=>a.map((x,i)=>x-b[i])
export const dot=(a,b)=>a[0]*b[0]+a[1]*b[1]+a[2]*b[2]
export const cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]]
export const unit=a=>{const d=Math.hypot(...a)||1;return a.map(x=>x/d)}
export const mix=(a,b,t)=>a.map((x,i)=>x+(b[i]-x)*t)
function lengthString(s) {
  const b=Buffer.alloc(4+s.length)
  b.writeUInt32LE(s.length)
  b.write(s,4,'ascii')
  return b
}

export class SandboxMesh {
  files=new Map()
  groups=new Map()
  mats=new Set()
  vertices=0
  triangles=0
  constructor(name) {
    if(!/^[a-z0-9_]{1,48}$/.test(name))throw Error('Bad map id')
    this.id=name
    this.dir='data/levels/'+name+'/'
  }
  material(id,dds,params={},normal=null) {
    if(!/^[a-z0-9_]{1,128}$/.test(id))throw Error('Bad material id')
    if(this.mats.has(id))return
    this.mats.add(id)
    const data={Name:'opaque',Diffuse:id+'_d',fSpecularMultiplier:.09,...params}
    this.files.set(this.dir+'textures/'+id+'_d.dds',dds)
    if(normal)this.files.set(this.dir+'textures/'+id+'_n.dds',normal)
    const props=Object.entries(data).map(([k,v])=>k+' = "'+v+'"').join('\n')+'\n'
    this.files.set(this.dir+'materials/'+id+'.mat',Buffer.from(props))
  }
  // Polygon order is corrected to match the supplied plane normal. Optional
  // index list is used for tessellated displacement grids and imported props.
  surface(id,vertices,uv,normal,indices=null,normals=null,textureAxes=null) {
    if(!this.mats.has(id)||vertices.length<3||vertices.length>65535)throw Error('Invalid surface '+id)
    const a=vertices[0],b=vertices[1],c=vertices[2]
    const n=normal||unit(cross(sub(b,a),sub(c,a)))
    let tangent=unit(sub(b,a)),sign=1
    // Texinfo uses parallel projection along the brush plane. Recover the
    // texture's tangent frame, including mirrored UVs on opposite walls.
    if(textureAxes){
      const [u,v]=textureAxes
      const t=cross(v,n)
      if(dot(t,t)>1e-14){
        const q=dot(t,u)<0?-1:1
        tangent=unit(t.map(c=>c*q))
        sign=dot(cross(n,tangent),v)
      }
    }
    const key=[id,...a.map(x=>Math.floor(x/32))].join(':')
    let chain=this.groups.get(key)
    if(!chain)this.groups.set(key,chain=[])
    let g=chain.at(-1)
    if(!g||g.v+vertices.length>65535) {
      g={id,v:0,vertices:[],indices:[],min:[1e9,1e9,1e9],max:[-1e9,-1e9,-1e9]}
      chain.push(g)
    }
    const start=g.v,raw=Buffer.alloc(vertices.length*32)
    for(let i=0;i<vertices.length;i++) {
      const o=i*32,p=vertices[i]
      for(let j=0;j<3;j++){
        if(!Number.isFinite(p[j])||Math.abs(p[j])>8192)throw Error('Point outside import bounds')
        raw.writeFloatLE(p[j],o+j*4)
        g.min[j]=Math.min(p[j],g.min[j]); g.max[j]=Math.max(p[j],g.max[j])
      }
      raw.writeUInt32LE(packed(tangent,sign),o+12)
      raw.writeUInt32LE(0xffffffff,o+16)
      raw.writeUInt32LE(packed(normals?.[i]||n),o+20)
      raw.writeUInt16LE(half(uv[i][0]),o+24)
      raw.writeUInt16LE(half(uv[i][1]),o+26)
    }
    g.vertices.push(raw);g.v+=vertices.length;this.vertices+=vertices.length
    const tri=(i,j,k)=>{
      const v=cross(sub(vertices[j],vertices[i]),sub(vertices[k],vertices[i]))
      if(dot(v,v)<1e-14)return
      const direction=normals?dot(v,normals[i])+dot(v,normals[j])+dot(v,normals[k]):dot(v,n)
      if(direction<0)g.indices.push(start+i,start+k,start+j)
      else g.indices.push(start+i,start+j,start+k)
      this.triangles++
    }
    if(indices)for(let i=0;i<indices.length;i+=3)tri(indices[i],indices[i+1],indices[i+2])
    else for(let j=2;j<vertices.length;j++)tri(0,j-1,j)
    if(this.vertices>1400000||this.triangles>1600000||this.groups.size>32000)throw Error('Map too complex')
  }
  finish(position,heading) {
    if(!this.triangles)throw Error('Map has no geometry')
    const vb=[],ib=[],meta=[],prefix=this.dir+this.id
    let vc=0,ic=0,n=0
    for(const chain of this.groups.values())for(const g of chain) {
      if(!g.indices.length)continue
      const tag=Buffer.alloc(44)
      ;[...g.min,...g.max].forEach((value,k)=>tag.writeFloatLE(value,k*4))
      tag.writeUInt32LE(vc,24);tag.writeUInt32LE(ic,28);tag.writeUInt32LE(g.indices.length/3,32)
      tag.writeUInt32LE(g.v,36);tag.writeInt32LE(-1,40)
      meta.push(lengthString(g.id),tag)
      vb.push(Buffer.concat(g.vertices))
      const data=Buffer.alloc(g.indices.length*2)
      g.indices.forEach((v,i)=>data.writeUInt16LE(v,i*2))
      ib.push(data)
      ic+=g.indices.length;vc+=g.v;n++
    }
    const rh=Buffer.alloc(16),mh=Buffer.alloc(40)
    rh.write('RHM ');mh.writeUInt32LE(ic,28);mh.writeUInt32LE(vc,32);mh.writeUInt32LE(n,36)
    this.files.set(prefix+'.rhm',Buffer.concat([rh,...vb,...ib]))
    this.files.set(prefix+'.metabin',Buffer.concat([mh,...meta]))
    // The port maps the start marker's local +Y to the view direction.
    if(![...position,heading].every(Number.isFinite)||position.length!==3)throw Error('Invalid start')
    const halfYaw=(Math.PI*.5-heading*Math.PI/180)*.5
    const start='return ( {\nName = @"level", Extend = @"area", Mesh = @"'+prefix+'",\nObjects = [ {\n'+
      'Extend = @"startingpoint", ObjectName = @"_sp",\n'+
      'Orientation = ::Quaternion( '+[Math.cos(halfYaw),0,0,Math.sin(halfYaw)].join(', ')+' ),\n'+
      'Position = ::Vector( '+position.join(', ')+' ),\n} ],\n} )\n'
    this.files.set('data/scripts/gameplay/levels/'+this.id+'/level.nut',Buffer.from(start))
    return packArchive(this.files)
  }
}
