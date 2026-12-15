// Static Source world geometry. Binary layout: Valve Source SDK 2013, public/bspfile.h.
// Map data stays inside this module; never run entity scripts or fetch external files.
import * as T from 'three'
import {unzipSync} from 'three/addons/libs/fflate.module.js'
import {decodeVTF} from './vtf.mjs'

const MB=1024*1024, text=new TextDecoder()
function nameOf(path) {
  path=path.trim().replaceAll('\\','/').toLowerCase()
  if(path.length>512 || /[:\0]|^\/|(?:^|\/)\.\.(?:\/|$)/.test(path))return ''
  return path.replace(/^(?:.*\/)?materials\//,'')
}
function resources(pak,files,missing) {
  const sources=new Map(),baseNames=new Map(),memo=new Map()
  if(pak.length) {
    let count=0,left=96*MB
    try {
      const entries=unzipSync(pak,{filter:({name,size,originalSize,compression})=>{
        if(++count>8192)throw Error('ZIP limit')
        const id=nameOf(name)
        if(!id || !/\.(vmt|vtf)$/.test(id))return false
        const n=Math.max(size,originalSize)
        if(!Number.isSafeInteger(n)||n<0||n>left||n>(id.endsWith('.vmt')?256*1024:24*MB)||
           ![0,8].includes(compression)) { missing.add(id);return false }
        left-=n
        return true
      }})
      for(const [path,data] of Object.entries(entries))sources.set(nameOf(path),data)
    } catch {missing.add('pakfile — повреждение, сжатие или превышение лимита ZIP')}
  }
  for(const file of files) {
    const id=nameOf(file.webkitRelativePath||file.name)
    if(!/\.(vtf|vmt|png|jpe?g|webp)$/.test(id)||file.size>24*MB)continue
    sources.set(id,file)
    const base=id.split('/').pop()
    baseNames.set(base,baseNames.has(base)?null:file)
  }
  const lookup=p=>sources.get(p)||baseNames.get(p.split('/').pop())
  const bytes=async f=>f instanceof Uint8Array?f:new Uint8Array(await f.arrayBuffer())
  let remaining=24*1024*1024
  async function getTexture(id) {
    if(memo.has(id))return memo.get(id)
    memo.set(id,null)
    if(remaining<=0 || memo.size>512){missing.add(id+' — лимит текстур');return null}
    for(const ext of ['.vtf','.png','.jpg','.jpeg','.webp']) {
      const f=lookup(id+ext)
      if(!f)continue
      try {
        let map
        if(ext==='.vtf') {
          const data=await bytes(f)
          const header=new DataView(data.buffer,data.byteOffset,data.byteLength)
          const pixels=header.getUint16(16,true)*header.getUint16(18,true)
          if(!pixels||pixels>remaining)throw Error()
          remaining-=pixels
          map=decodeVTF(data)
        } else {
          const bitmap=await createImageBitmap(f)
          if(bitmap.width*bitmap.height>remaining){bitmap.close();throw Error()}
          remaining-=bitmap.width*bitmap.height
          map=new T.Texture(bitmap)
          map.colorSpace=T.SRGBColorSpace
          map.wrapS=map.wrapT=T.RepeatWrapping
        }
        map.name=id+ext;map.needsUpdate=true
        memo.set(id,map)
        return map
      } catch { missing.add(id+ext) }
    }
    missing.add(id+'.vtf')
    return null
  }
  let vmtBudget=8*MB
  return async name=>{
    let target=name,path=name+'.vmt',cutout=false,translucent=false
    for(let depth=0;depth<4;depth++) {
      const src=lookup(path)
      if(!src)break
      const n=src.size??src.length
      if(n>256*1024 || n>vmtBudget){missing.add(path);break}
      vmtBudget-=n
      const data=text.decode(await bytes(src)).replace(/\/\/[^\r\n]*/g,'')
      const field=k=>{
        const match=data.match(new RegExp('"?' + k + '"?\\s+(?:"([^"]+)"|([^\\s{}"]+))','i'))
        return match?.[1]||match?.[2]||''
      }
      cutout ||= field('\\$alphatest')==='1'
      translucent ||= field('\\$translucent')==='1'
      const base=nameOf(field('\\$basetexture'))
      if(base){target=base.replace(/\.vtf$/,'');break}
      path=nameOf(field('include'))
      if(!path)break
    }
    const map=await getTexture(target)
    return new T.MeshStandardMaterial({name,map,color:map?0xffffff:0x91a0b0,roughness:.82,
      side:T.DoubleSide,alphaTest:cutout ? .5 : 0,transparent:translucent,depthWrite:!translucent})
  }
}

export async function parseBsp(buffer,files=[],missing=new Set()) {
  const fail=reason=>{throw Error('VBSP — '+reason)}
  if(buffer.byteLength>=4 && text.decode(new Uint8Array(buffer,0,4))==='LZMA')
    fail('сжатые карты BSP (LZMA) не поддерживаются')
  if(buffer.byteLength<1036||buffer.byteLength>512*MB)fail('размер карты вне допустимого диапазона')
  const view=new DataView(buffer)
  const u32=i=>view.getUint32(i,true),i32=i=>view.getInt32(i,true)
  const u16=i=>view.getUint16(i,true),i16=i=>view.getInt16(i,true)
  const f32=i=>{
    const f=view.getFloat32(i,true)
    if(!Number.isFinite(f)||Math.abs(f)>1e8)fail('некорректное число')
    return f
  }
  if(u32(0)!==0x50534256 || u32(4)<19 || u32(4)>21)fail('ожидается карта Source VBSP версии 19–21')
  function lump(id,stride=1) {
    const header=8+16*id,at=u32(header),length=u32(header+4)
    if(length && (at<1036||at+length>buffer.byteLength))fail('раздел за границами карты: '+id)
    if(length && (u32(header+12)||(length>=4&&u32(at)===0x414d5a4c)))
      fail('сжатые разделы BSP (LZMA) не поддерживаются')
    if(length%stride)fail('неподдерживаемая структура раздела '+id)
    const count=length/stride
    return {at,length,count,offset(i){
      if(i<0||i>=count)fail('неверный индекс в разделе '+id)
      return at+i*stride
    }}
  }
  const planes=lump(1,20),tex=lump(2,32),vertices=lump(3,12),info=lump(6,72)
  const faces=lump(7,56).length?lump(7,56):lump(58,56)
  const edges=lump(12,4),surface=lump(13,4),models=lump(14,48)
  const pak=lump(40),names=lump(43),table=lump(44,4)
  const first=models.count?i32(models.at+40):0,total=models.count?i32(models.at+44):faces.count
  if(first<0||total<1||total>250000||first+total>faces.count)fail('неверный диапазон поверхностей мира')
  const groups=new Map(),byId=new Map()
  let corners=0,flatTerrain=0
  for(let n=first;n<first+total;n++) {
    const face=faces.offset(n),size=i16(face+8),ti=i16(face+10)
    if(size<3||ti<0)continue
    const t=info.offset(ti)
    if(u32(t+64)&0x286)continue // SKY2D, SKY, NODRAW, SKIP
    const td=i32(t+68)
    let group=byId.get(td)
    if(!group){
      const data=tex.offset(td),start=names.offset(i32(table.offset(i32(data+12))))
      const raw=new Uint8Array(buffer,start,Math.min(513,names.at+names.length-start))
      const end=raw.indexOf(0)
      if(end<0)fail('неверная строка материала')
      const id=nameOf(text.decode(raw.subarray(0,end))).replace(/\.vmt$/,'')
      if(!id||id.startsWith('tools/'))continue
      if(!groups.has(id))groups.set(id,{name:id,faces:[],size:0})
      if(groups.size>4096)fail('слишком много материалов')
      group=groups.get(id)
      byId.set(td,group)
    }
    const start=i32(face+4)
    if(start<0||size>4096||start+size>surface.count||(corners+=size)>1500000)
      fail('ошибка или превышение лимита рёбер')
    if(i16(face+12)>=0)flatTerrain++
    const data=tex.offset(td)
    group.faces.push({face,t,size,start,w:Math.max(1,i32(data+16)),h:Math.max(1,i32(data+20))})
    group.size+=size
  }
  if(!groups.size)fail('нет видимых поверхностей')
  const material=resources(new Uint8Array(buffer,pak.at,pak.length),files,missing)
  const root=new T.Group()
  root.name='VBSP '+u32(4)
  root.userData.bsp={version:u32(4),worldFaces:total,flatTerrain}
  for(const g of groups.values()) {
    const pos=new Float32Array(g.size*3),normal=new Float32Array(g.size*3),uv=new Float32Array(g.size*2)
    const indices=new Uint32Array((g.size-2*g.faces.length)*3)
    let v=0,k=0
    for(const {face,t,size,start,w,h} of g.faces) {
      const plane=planes.offset(u16(face)),sign=view.getUint8(face+2)?-1:1
      const nx=f32(plane)*sign,ny=f32(plane+8)*sign,nz=-f32(plane+4)*sign
      const base=v
      for(let j=0;j<size;j++,v++) {
        const signed=i32(surface.offset(start+j))
        const p=vertices.offset(u16(edges.offset(Math.abs(signed))+(signed<0?2:0)))
        const x=f32(p),y=f32(p+4),z=f32(p+8)
        pos[v*3]=x;pos[v*3+1]=z;pos[v*3+2]=-y
        normal[v*3]=nx;normal[v*3+1]=ny;normal[v*3+2]=nz
        uv[v*2]=(x*f32(t)+y*f32(t+4)+z*f32(t+8)+f32(t+12))/w
        uv[v*2+1]=(x*f32(t+16)+y*f32(t+20)+z*f32(t+24)+f32(t+28))/h
        if(j>=2) {
          const a=3*base,b=3*v-3,c=3*v
          const bx=pos[b]-pos[a],by=pos[b+1]-pos[a+1],bz=pos[b+2]-pos[a+2]
          const cx=pos[c]-pos[a],cy=pos[c+1]-pos[a+1],cz=pos[c+2]-pos[a+2]
          const facing=(by*cz-bz*cy)*nx+(bz*cx-bx*cz)*ny+(bx*cy-by*cx)*nz
          indices[k++]=base;indices[k++]=facing<0?v:v-1;indices[k++]=facing<0?v-1:v
        }
      }
    }
    const geometry=new T.BufferGeometry()
    geometry.setAttribute('position',new T.BufferAttribute(pos,3))
    geometry.setAttribute('normal',new T.BufferAttribute(normal,3))
    geometry.setAttribute('uv',new T.BufferAttribute(uv,2))
    geometry.setIndex(new T.BufferAttribute(indices,1))
    const mesh=new T.Mesh(geometry,await material(g.name))
    mesh.name=g.name
    root.add(mesh)
  }
  return root
}
