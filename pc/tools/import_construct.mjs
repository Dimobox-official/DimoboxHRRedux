// Static BSP import from a user's local GMod installation. No map scripts, Lua,
// external paths or URLs from game data are executed. Requires Node 20 or newer.
import {readFileSync,writeFileSync,existsSync,statSync} from 'node:fs'
import {join,resolve} from 'node:path'
import {fileURLToPath} from 'node:url'
import {inflateRawSync} from 'node:zlib'
import {SandboxMesh,unit,sub,cross,dot,mix} from './sandbox_mesh.mjs'
import {openVpk,rgbaDds,vtfToDds} from './source_pack.mjs'
import {readModel} from './source_models.mjs'

const MB=1024**2,metre=.0254
const guard=(ok,msg)=>{if(!ok)throw Error('gm_construct: '+msg)}
function range(b,offset,n){
  guard(offset>=0&&n>=0&&offset+n<=b.length,'truncated data')
  return b.subarray(offset,offset+n)
}
function float(b,off) {
  const x=b.readFloatLE(off)
  guard(Number.isFinite(x)&&Math.abs(x)<1e8,'invalid coordinate')
  return x
}
const vec=(b,off)=>[0,4,8].map(i=>float(b,off+i))
function text(b,p){
  const next=b.indexOf(0,p)
  guard(p>=0&&next>=p&&next-p<=1024,'invalid string')
  return b.toString('utf8',p,next)
}
const key=str=>str.toLowerCase().replaceAll('\\','/').replace(/\/+/g,'/').replace(/^\.\//,'')
const matKey=str=>key(str).replace(/^materials\//,'').replace(/\.(?:vmt|vtf)$/,'')
const xyz=(s='0 0 0')=>{
  const v=s.trim().split(/\s+/).map(Number)
  guard(v.length===3&&v.every(Number.isFinite),'invalid entity vector')
  return v
}
const add=(a,b)=>a.map((n,i)=>n+b[i])
const mul=(a,k)=>a.map(n=>n*k)
function lumpReader(b){
  guard(b.length>=1036&&b.toString('ascii',0,4)==='VBSP'&&b.readInt32LE(4)===20,'expected PC VBSP v20')
  return (id,stride=1)=>{
    const at=8+id*16,length=b.readInt32LE(at+4),start=b.readInt32LE(at)
    if(!length)return Buffer.alloc(0)
    guard(!b.readUInt32LE(at+12)&&length%stride===0&&start>=1036,'unsupported or compressed lump '+id)
    return range(b,start,length)
  }
}
function pakFiles(pak) {
  const files=new Map()
  if(!pak.length)return files
  const e=pak.lastIndexOf(Buffer.from([80,75,5,6]))
  guard(e>=0&&pak.length-e>=22,'invalid pakfile directory')
  const count=pak.readUInt16LE(e+10)
  let p=pak.readUInt32LE(e+16),budget=192*MB
  for(let i=0;i<count;i++){
    guard(pak.readUInt32LE(p)===0x02014b50,'pakfile entry')
    const fmt=pak.readUInt16LE(p+10),sz=pak.readUInt32LE(p+20),n=pak.readUInt32LE(p+24)
    const len=pak.readUInt16LE(p+28),offset=pak.readUInt32LE(p+42)
    const name=key(range(pak,p+46,len).toString())
    p+=46+len+pak.readUInt16LE(p+30)+pak.readUInt16LE(p+32)
    if(!name.match(/\.(vtf|vmt|mdl|vtx|vvd)$/)||![0,8].includes(fmt)||n>48*MB||!n)continue
    guard(pak.readUInt32LE(offset)===0x04034b50,'pakfile header')
    const start=offset+30+pak.readUInt16LE(offset+26)+pak.readUInt16LE(offset+28)
    const data=range(pak,start,sz)
    let cached
    files.set(name,()=>{
      if(!cached){
        guard((budget-=n)>=0,'pakfile unpacking limit')
        cached=fmt===8?inflateRawSync(data,{maxOutputLength:n}):data
        guard(cached.length===n,'pakfile member size')
      }
      return cached
    })
  }
  return files
}

function materialFactory(mesh,read,report) {
  const cache=new Map(),layers=new Map()
  function shader(name,depth=0){
    if(depth>6)return {}
    const vm=read('materials/'+matKey(name)+'.vmt')
    if(!vm)return {}
    guard(vm.length<=512*1024,'material size')
    const src=vm.toString().replace(/\/\/[^\r\n]*/g,'')
    const opts={}
    for(const m of src.matchAll(/"?(\$[\w]+|include)"?\s+(?:"([^"]+)"|([^\s{}"]+))/gi))
      opts[m[1].toLowerCase()]=(m[2]||m[3]).trim()
    if(opts.include)return {...shader(opts.include,depth+1),...opts}
    opts.kind=src.trim().match(/^"?(\w+)/)?.[1]?.toLowerCase()
    return opts
  }
  function vtf(name,limit){
    if(!name)return null
    const data=read('materials/'+matKey(name)+'.vtf')
    if(!data)return null
    try{return vtfToDds(data,limit)}
    catch(e){report.warnings.add(name+': '+e.message);return null}
  }
  function texture(name,opts,index,outdoor,solid){
    const base=matKey(opts[index?'$basetexture2':'$basetexture']||name)
    const water=opts.kind==='water'||/water_13/.test(name)
    const k=JSON.stringify([base,opts.$bumpmap,opts.$alphatest,opts.$translucent,outdoor,solid,water,opts.kind])
    if(layers.has(k))return layers.get(k)
    const label=name.match(/glass|metal|wood|grass|brick|concrete/)?.[0]||'wall'
    const id='dmgm_'+label+(outdoor?'_pav_':'_')+layers.size
    const params={}
    if(!solid)params.PhysicsCollisionGroup=0
    if(opts.$alphatest==='1')params.CustomParams='USE_ALPHA_TEST'
    if(opts.$translucent==='1')params.Name='translucent'
    if(opts.kind==='unlitgeneric')params.Lighting=0
    let d=vtf(base,1024),normal=vtf(water?opts.$normalmap:opts.$bumpmap,512)
    if(water){
      params.Name='water'
      params.CustomParams='USE_FRESNEL USE_BASE_UV_SCROLL'
      params.fFresnelColor='(0.23,0.37,0.41,1)'
      params.fFresnelPower=2.2
      params.BaseUVScaleScroll='(1,1,0.021,-0.01)'
      d=rgbaDds(1,1,[46,112,129,255])
    }else if(opts.kind==='lightmappedreflective'){
      // The material references a live Source render target, not a bitmap.
      params.CustomParams='USE_FRESNEL'
      params.fFresnelColor='(0.26,0.3,0.32,1)'
      params.fFresnelPower=2
      normal=vtf(opts.$normalmap,512)
      d=rgbaDds(1,1,[112,142,158,255])
    }else if(!d){
      report.missing.add(base)
      d=rgbaDds(1,1,[164,167,168,255])
    }else report.diffuse++
    if(normal)report.normals++
    mesh.material(id,d,params,normal)
    layers.set(k,id)
    return id
  }
  return (name,background,solid)=>{
    const k=name+'|'+background+'|'+solid
    if(cache.has(k))return cache.get(k)
    const opts=shader(name)
    const wet=!background&&/concrete_ground|concrete_floor|concretefloor|asphalt/.test(name)
    const primary=texture(name,opts,0,wet,solid)
    const secondary=opts.kind==='worldvertextransition'&&opts.$basetexture2?texture(name,opts,1,wet,solid):null
    const transform=opts.$basetexturetransform?.match(/scale\s+([\d.-]+)\s+([\d.-]+)/i)
    const scale=transform?[+transform[1],+transform[2]]:[1,1]
    const result={primary,secondary,scale}
    cache.set(k,result)
    return result
  }
}

// Rebuild the true displacement grid and alternating triangle diagonals. Grid
// rows follow corner 0 -> 1. Columns follow 0 -> 3 after anchoring startPosition.
function displaced(mesh,mat,points,project,normal,di,verts,toWorld) {
  const start=vec(di,0),first=di.readInt32LE(12),power=di.readUInt32LE(20)
  guard(points.length===4&&power>=2&&power<=4&&first>=0,'displacement grid')
  const i=points.map(p=>Math.hypot(...sub(start,p))).reduce((best,v,i,arr)=>v<arr[best]?i:best,0)
  const [a,b,c,d]=points.map((_,j)=>points[(i+j)&3]),n=1+(1<<power)
  const grid=[],uv=[],normals=[],weights=[],tr=[[],[]]
  for(let y=0;y<n;y++)for(let x=0;x<n;x++){
    const u=x/(n-1),v=y/(n-1)
    const point=mix(mix(a,d,u),mix(b,c,u),v)
    const o=(first+y*n+x)*20
    const moved=add(point,mul(vec(verts,o),float(verts,o+12)))
    grid.push(toWorld(moved));uv.push(project(point))
    weights.push(float(verts,o+16));normals.push([0,0,0])
  }
  const addTri=(i,j,k)=>{
    const face=cross(sub(grid[j],grid[i]),sub(grid[k],grid[i]))
    const n=dot(face,normal)<0?mul(face,-1):face
    for(const a of [i,j,k])normals[a]=add(normals[a],n)
    tr[mat.secondary&&(weights[i]+weights[j]+weights[k])>382.5?1:0].push(i,j,k)
  }
  for(let y=0;y<n-1;y++)for(let x=0;x<n-1;x++){
    const k=y*n+x
    if((x+y)&1){addTri(k,k+1,k+n);addTri(k+n,k+1,k+n+1)}
    else {addTri(k,k+1,k+n+1);addTri(k,k+n+1,k+n)}
  }
  for(let j=0;j<2;j++)if(tr[j].length)
    mesh.surface(j?mat.secondary:mat.primary,grid,uv,normal,tr[j],normals.map(unit))
}

function staticProps(b,game,mesh,read,sky,report){
  if(!game.length)return
  const count=game.readUInt32LE()
  guard(count<=128,'game lump count')
  for(let gi=0;gi<count;gi++){
    const o=4+16*gi
    if(game.toString('ascii',o,o+4)!=='prps')continue
    if(game.readUInt16LE(o+6)!==6){report.warnings.add('Unsupported static prop version');continue}
    const props=range(b,game.readUInt32LE(o+8),game.readUInt32LE(o+12))
    const dict=props.readUInt32LE()
    guard(dict<=4096,'too many static models')
    const names=Array.from({length:dict},(_,i)=>key(text(props,4+i*128)).replace(/\.mdl$/,''))
    const leafs=4+dict*128,npos=leafs+4+props.readUInt32LE(leafs)*2
    const n=props.readUInt32LE(npos)
    guard(n<=16384&&npos+4+64*n<=props.length,'invalid static props')
    const cache=new Map()
    for(let i=0;i<n;i++){
      const p=npos+4+i*64,name=names[props.readUInt16LE(p+24)]
      const origin=vec(props,p),skin=Math.max(0,props.readInt32LE(p+32))
      const [rx,ry,rz]=vec(props,p+12).map(v=>v*Math.PI/180)
      const rotate=([x,y,z])=>{
        const a=y*Math.cos(rz)-z*Math.sin(rz),b=y*Math.sin(rz)+z*Math.cos(rz)
        const c=x*Math.cos(rx)+b*Math.sin(rx),d=b*Math.cos(rx)-x*Math.sin(rx)
        return [c*Math.cos(ry)-a*Math.sin(ry),c*Math.sin(ry)+a*Math.cos(ry),d]
      }
      const bg=sky.test(origin)
      const k=name+'|'+skin+'|'+(props[p+30]&&!bg)
      if(!cache.has(k)){
        const groups=[]
        try {
          const data=readModel(read,name,skin,(...m)=>report.warnings.add(m.join(' ')))
          let t=8
          for(let j=0;j<data.readUInt32LE(4);j++){
            const size=data.readUInt32LE(t),len=data.readUInt32LE(t+4)
            const vertices=range(data,t+8,size*32),diffuse=range(data,t+8+size*32,len)
            t+=8+size*32+len
            const id='dmgmp_'+cache.size+'_'+j,params={}
            if(bg||!props[p+30])params.PhysicsCollisionGroup=0
            if(name.includes('foliage'))params.CustomParams='USE_ALPHA_TEST'
            mesh.material(id,len?diffuse:rgbaDds(1,1,[175,180,185,255]),params)
            groups.push({id,vertices,size})
          }
        } catch(e){report.warnings.add(name+' '+e.message)}
        cache.set(k,groups)
      }
      const groups=cache.get(k)
      if(groups.length)report.props++
      for(const {id,vertices:raw,size} of groups){
        const verts=[],uv=[],normals=[],indices=[]
        guard(size<65536,'oversized static mesh')
        for(let j=0;j<size;j++){
          const local=rotate(vec(raw,j*32)),point=add(local,origin)
          verts.push(bg?sky.convert(point):mul(point,metre))
          normals.push(rotate(vec(raw,j*32+12)))
          uv.push([float(raw,j*32+24),float(raw,j*32+28)])
          indices.push(j)
        }
        // Per-triangle averaged normal keeps both sides of imported props.
        if(verts.length>=3)mesh.surface(id,verts,uv,normals[0],indices,normals)
      }
    }
  }
}

// The Source sky camera is stored in a second, miniature world above the
// playable one. Project this geometry back around the origin at its authored
// scale. It must not be used by movement or collision queries.
export function importConstruct(b,packs=[]) {
  const mesh=new SandboxMesh('gm_construct')
  const report={faces:0,props:0,displacements:0,diffuse:0,normals:0,missing:new Set(),warnings:new Set()}
  const lump=lumpReader(b),pak=pakFiles(lump(40))
  function read(name) {
    const id=key(name)
    for(const entries of [pak,...packs])if(entries.has(id))return entries.get(id)()
    return null
  }
  const material=materialFactory(mesh,read,report)
  const entities=lump(0).toString('utf8').split('}').map(s=>{
    const params=Object.create(null)
    for(const [_,k,v] of s.matchAll(/"([^"\n]{1,120})"\s*"([^"\n]{0,512})"/g))params[k.toLowerCase()]=v
    return params
  })
  const start=entities.find(e=>e.classname==='info_player_start')
  guard(start?.origin,'no player start')
  const camera=entities.find(e=>e.classname==='sky_camera')
  const skyPos=xyz(camera?.origin),scale=Number(camera?.scale||16)
  guard(scale>=1&&scale<=64,'invalid sky scale')
  const top=xyz(entities.find(e=>e.classname==='worldspawn')?.world_maxs)[2]
  const sky={
    test:p=>!!camera&&p[2]>(skyPos[2]+top)/2,
    convert:p=>mul(sub(p,skyPos),scale*metre)
  }
  const planes=lump(1,20),tex=lump(2,32),vertices=lump(3,12),info=lump(6,72)
  const faces=lump(7,56).length?lump(7,56):lump(58,56)
  const edges=lump(12,4),surface=lump(13,4),models=lump(14,48)
  const disp=lump(26,176),dv=lump(33,20),names=lump(43),table=lump(44,4)
  guard(models.length>0&&models.length<=4096*48,'model list')
  const byModel=new Map(entities.map(e=>[e.model,e]))
  for(let i=0;i<models.length/48;i++){
    const entity=byModel.get('*'+i)
    if(i&&(!entity||entity.startdisabled==='1'||!['func_brush','func_reflective_glass','func_illusionary'].includes(entity.classname)))continue
    const origin=xyz(entity?.origin)
    const first=models.readInt32LE(i*48+40),count=models.readInt32LE(i*48+44)
    guard(first>=0&&count>=0&&(first+count)*56<=faces.length,'face span')
    for(let j=first;j<first+count;j++){
      const f=56*j,n=faces.readInt16LE(f+8),t=72*faces.readInt16LE(f+10)
      if(n<3||t<0)continue
      const flags=info.readUInt32LE(t+64)
      if(flags&0x286)continue
      const d=32*info.readInt32LE(t+68),mat=tex.readInt32LE(d+12)
      const name=matKey(text(names,table.readInt32LE(mat*4)))
      if(!name||name.startsWith('tools/')||name.endsWith('_beneath'))continue
      const begin=faces.readInt32LE(f+4)
      guard(n<=4096&&begin>=0&&4*(begin+n)<=surface.length,'surface range')
      const points=[]
      for(let k=0;k<n;k++){
        const edge=surface.readInt32LE((begin+k)*4)
        const v=edges.readUInt16LE(Math.abs(edge)*4+(edge<0?2:0))
        points.push(vec(vertices,v*12))
      }
      const bg=sky.test(points[0])
      const solid=!bg&&entity?.classname!=='func_illusionary'&&entity?.solidity!=='1'
      const layer=material(name,bg,solid)
      const w=Math.max(1,tex.readInt32LE(d+16)),h=Math.max(1,tex.readInt32LE(d+20))
      const uv0=vec(info,t),uv1=vec(info,t+16),u0=float(info,t+12),v0=float(info,t+28)
      const project=p=>[
        ((dot(uv0,p)+u0)/w-.5)*layer.scale[0]+.5,((dot(uv1,p)+v0)/h-.5)*layer.scale[1]+.5]
      const normal=mul(vec(planes,20*faces.readUInt16LE(f)),faces[f+2]?-1:1)
      const transform=p=>bg?sky.convert(p):mul(add(p,origin),metre)
      const grid=faces.readInt16LE(f+12)
      if(grid>=0){
        displaced(mesh,layer,points,project,normal,range(disp,grid*176,176),dv,transform)
        report.displacements++
      }else mesh.surface(layer.primary,points.map(transform),points.map(project),normal)
      report.faces++
    }
  }
  staticProps(b,lump(35),mesh,read,sky,report)
  const position=mul(xyz(start.origin),metre),heading=xyz(start.angles)[1]
  const archive=mesh.finish(position,heading)
  return {archive,report:{...report,position,heading,vertices:mesh.vertices,triangles:mesh.triangles,
    missing:[...report.missing],warnings:[...report.warnings]}}
}

if(process.argv[1]&&resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  const [base,destination]=process.argv.slice(2)
  guard(base&&destination,'node pc/tools/import_construct.mjs <GarrysMod> <folder with pc_arch_*.bin>')
  const root=resolve(base),file=join(root,'garrysmod','maps','gm_construct.bsp')
  guard(statSync(file).size<=256*MB,'map too large')
  const packs=['garrysmod/garrysmod','sourceengine/content_hl2','sourceengine/hl2_misc',
               'sourceengine/hl2_textures','sourceengine/content_cstrike','garrysmod/fallbacks']
    .map(p=>join(root,p+'_dir.vpk')).filter(existsSync).map(openVpk)
  const {archive,report}=importConstruct(readFileSync(file),packs)
  const out=join(destination,'pc_arch_dimobox_gm_construct.bin')
  writeFileSync(out,archive,{flag:'wx'})
  console.log(JSON.stringify(report,null,2))
  console.log('Local map:',out,archive.length,'bytes')
}
