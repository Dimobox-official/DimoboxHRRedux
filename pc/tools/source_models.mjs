// Read local Source 1 reference meshes. No Valve/Facepunch data is embedded in the player.
import {join,resolve} from 'node:path'
import {fileURLToPath} from 'node:url'
import {existsSync,writeFileSync} from 'node:fs'
import {openVpk,packArchive,vtfToDds} from './source_pack.mjs'
function zero(b,o){let i=b.indexOf(0,o);if(o<0||i<o||i-o>512)throw Error('model string');return b.toString('utf8',o,i)}
function u(n){const b=Buffer.alloc(4);b.writeUInt32LE(n);return b}
function range(n){if(n<0||n>250000)throw Error('invalid count');return Array.from({length:n},(_,i)=>i)}
// DMS1 reference pose. Each group stores its vertex count, diffuse DDS byte
// count, triangle list (position, normal, UV in Source units) and diffuse data.
// The caller resolves the names, so BSP and standalone imports share one decoder.
export function readModel(read,path,skin=0,warn=console.warn){
 const m=read(path+'.mdl'),v=read(path+'.vvd'),x=read(path+'.dx90.vtx')
 if(!m||!v||!x||m.toString('ascii',0,4)!=='IDST'||v.toString('ascii',0,4)!=='IDSV')throw Error('missing mesh')
 const M=o=>m.readInt32LE(o),V=o=>v.readInt32LE(o),X=o=>x.readInt32LE(o)
 if(M(8)!==V(8)||M(8)!==X(16)||X(0)!==7||M(4)<44||M(4)>48)throw Error('mismatched model buffers')
 const dirs=range(M(212)).map(i=>zero(m,M(M(216)+i*4)))
 const mt=range(M(204)).map(i=>{let o=M(208)+i*64;return zero(m,o+M(o))})
 function texture(id){
   const mat=mt[m.readUInt16LE(M(228)+2*(id+Math.min(skin,M(224)-1)*M(220)))]
   for(const dir of dirs){
    const base='materials/'+dir+mat
    let ref=read(base+'.vmt')?.toString()?.match(/\$basetexture"?\s+"?([^"\r\n\t ]+)/i)?.[1]
    if(mat==='screen')ref='models/weapons/v_toolgun/screen_bg'
    let data=(ref&&read('materials/'+ref+'.vtf'))||read(base+'.vtf')
    if(data){try{return vtfToDds(data,512)}catch(e){warn('invalid diffuse',path,mat,e.message)}}
   }
   warn('no static diffuse',path,mat)
   return Buffer.alloc(0)
 }
 // Resolve LOD0 fixups before applying model-relative vertex numbers.
 const remap=[]
 for(const i of range(V(48))){
   const o=V(52)+12*i
   if(remap.length+V(o+8)>V(16)||V(16)>2000000)throw Error('fixup range')
   for(let j of range(V(o+8)))remap.push(V(o+4)+j)
 }
 const parts=new Map()
 let base=0
 for(const bi of range(M(232))){
  const bp=M(236)+16*bi, xb=X(32)+8*bi
  for(const mi of range(M(bp+4))){
   const md=bp+M(bp+12)+148*mi, modelStart=base
   base+=M(md+80)
   if(mi>0||M(md+80)===0)continue
   const xm=xb+X(xb+4)+8*mi, lod=xm+X(xm+4)
   if(M(md+72)!==X(lod))throw Error('mesh count')
   for(const i of range(X(lod))){
    const mh=md+M(md+76)+116*i, mesh=lod+X(lod+4)+9*i, material=M(mh)
    const verts=parts.get(material)||[];parts.set(material,verts)
    for(const j of range(X(mesh))){
     const sg=mesh+X(mesh+4)+j*25
     function vertex(idx){
      let t=x.readUInt16LE(sg+X(sg+12)+2*idx)
      let n=modelStart+M(mh+12)+x.readUInt16LE(sg+X(sg+4)+9*t+4)
      let a=V(56)+48*(remap.length?remap[n]:n)+16
      if(!Number.isFinite(a)||a<V(56)||a+32>v.length||verts.length>=600000)throw Error('vertex range')
      verts.push(v.subarray(a,a+32))
     }
     for(const k of range(X(sg+16))){
      const strip=sg+X(sg+20)+27*k, n=X(strip),start=X(strip+4)
      if(start<0||n<0||start+n>X(sg+8))throw Error('index range')
      // Triangle strips alternate winding. DMS always contains independent triangles.
      if(x[strip+18]&1){if(n%3)throw Error('incomplete triangle');for(let q=0;q<n;q++)vertex(start+q)}
      else for(let q=2;q<n;q++){vertex(start+q-2+(q&1));vertex(start+q-1-(q&1));vertex(start+q)}
     }
    }
   }
  }
 }
 const groups=[...parts].filter(([i,a])=>a.length)
 if(!groups.length)throw Error('empty model')
 const data=[Buffer.from('DMS1'),u(groups.length)]
 for(const [i,a] of groups){const t=texture(i);data.push(u(a.length),u(t.length));data.push(Buffer.concat(a),t)}
 return Buffer.concat(data)
}
if(process.argv[1]&&resolve(process.argv[1])===fileURLToPath(import.meta.url)){
const [hl,gm,out]=process.argv.slice(2)
if(!hl||!gm||!out)throw Error('node source_models.mjs <hl2> <garrysmod> <output.bin>')
const libraries=[join(gm,'garrysmod_dir.vpk'),join(hl,'hl2_misc_dir.vpk'),join(hl,'hl2_textures_dir.vpk')].filter(existsSync).map(openVpk)
function read(p){p=p.replaceAll('\\','/').replace(/\/+/g,'/').toLowerCase()
 for(const a of libraries){let e=a.get(p);if(e)return e()}return null}
const files=new Map()
const items={phys:['weapons/w_physics',1],tool:['weapons/w_toolgun'],pistol:['weapons/w_pistol'],smg:['weapons/w_smg1'],shotgun:['weapons/w_shotgun'],pulse:['weapons/w_irifle'],crossbow:['weapons/w_crossbow'],rocket:['weapons/w_rocket_launcher'],crowbar:['weapons/w_crowbar'],revolver:['weapons/w_357'],crate:['props_junk/wood_crate001a'],drum:['props_c17/oildrum001'],chair:['props_c17/furniturechair001a'],cone:['props_junk/trafficcone001a'],block:['props_c17/concrete_barrier001a'],car:['buggy'],boat:['airboat']}
for(const [id,[name,skin]] of Object.entries(items)){
 try{const b=readModel(read,'models/'+name,skin);files.set('data/dimobox/'+id+'.dms',b);console.log(id,b.length)}
 catch(e){console.warn('Skipped',name,e.message)}
}
if(!files.size)throw Error('No compatible models')
writeFileSync(out,packArchive(files))
console.log('Local models:',files.size,'of',Object.keys(items).length,'=>',out)
}
