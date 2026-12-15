// Run with Node 22+ from any working directory. All geometry and pixels are procedural.
import * as T from 'three'
import {RoundedBoxGeometry} from 'three/addons/geometries/RoundedBoxGeometry.js'
import {GLTFExporter} from 'three/addons/exporters/GLTFExporter.js'
import {mergeVertices} from 'three/addons/utils/BufferGeometryUtils.js'
import {mkdir, readFile, writeFile} from 'node:fs/promises'
import {crc32,deflateSync} from 'node:zlib'
import assert from 'node:assert/strict'
import {encodeModel,decodeModel} from './model.mjs'

const u32=(n,be=false)=>{const a=Buffer.alloc(4);be?a.writeUInt32BE(n):a.writeUInt32LE(n);return a}
const chunk=(tag,bytes)=>{
 const data=Buffer.concat([Buffer.from(tag),bytes])
 return Buffer.concat([u32(bytes.length,true),data,u32(crc32(data),true)])
}
function face(){
 const w=128,h=48,rows=Buffer.alloc(h*(1+w*3))
 for(let y=0;y<h;y++)for(let x=0;x<w;x++){
  const d=Math.min(Math.abs(x-37),Math.abs(x-90))
  const eye=Math.hypot(d,Math.max(0,Math.abs(y-21)-6))
  const smile=Math.abs(x-64)<9&&Math.abs(y-34+(x-64)**2/14)<1.6
  const blush=Math.abs(d-13)<5&&y>=31&&y<34&&(x<32||x>96)
  const glow=Math.floor(95*Math.exp(-(eye**2)/88))
  const rgb=eye<5||smile?[153,255,247]:blush?[255,116,69]:[8,19+glow+(y%3===0?6:0),34+glow]
  // The GLB plane preserves Three's lower-left UV origin.
  rows.set(rgb,(h-1-y)*(1+w*3)+1+x*3)
 }
 return Buffer.concat([Buffer.from('89504e470d0a1a0a','hex'),
  chunk('IHDR',Buffer.concat([u32(w,true),u32(h,true),Buffer.from([8,2,0,0,0])])),
  chunk('IDAT',deflateSync(rows)),chunk('IEND',Buffer.alloc(0))])
}

const scene=new T.Scene(), drone=new T.Group()
drone.name='Pico'
scene.add(drone)
const paint=(name,color,light=0)=>new T.MeshStandardMaterial({name,color,emissive:light,metalness:.18,roughness:.43})
const amber=paint('Tangerine',0xff8a15), milk=paint('Porcelain',0xfff0d7), dark=paint('Ink',0x163248)
const mint=paint('Signal',0x32ffe1,0x1aa695), coral=paint('Beacon',0xff5338,0xdc260d), visor=paint('Display',0xffffff)
function part(parent,geometry,material,x,y,z){
 const m=new T.Mesh(geometry,material)
 m.position.set(x,y,z);parent.add(m);return m
}
const box=(w,h,d,r)=>mergeVertices(new RoundedBoxGeometry(w,h,d,2,r))
const ball=new T.SphereGeometry(1,16,10)
const pod=(mat,x,y,z,r)=>part(drone,ball,mat,x,y,z).scale.setScalar(r)
part(drone,box(1.35,.96,.96,.26),amber,0,.2,0)
part(drone,box(1.23,.39,.87,.17),dark,0,-.17,0)
part(drone,box(1.12,.34,.82,.16),milk,0,-.29,0)
part(drone,box(1.22,.58,.21,.1),dark,0,.23,.44)
part(drone,new T.PlaneGeometry(1,.375),visor,0,.23,.546)
part(drone,box(.44,.07,.07,.025),mint,0,-.24,.419)
part(drone,new T.CylinderGeometry(.025,.037,.27,12),dark,0,.79,-.08)
pod(coral,0,.96,-.08,.089)
const tracks=[], tau=Math.PI*2
const times=Array.from({length:49},(_,i)=>i/24)
tracks.push(new T.VectorKeyframeTrack('Pico.position',times,times.flatMap(t=>[0,.13*(1-Math.cos(t*Math.PI)),0])))
const rim=new T.TorusGeometry(.36,.065,8,32), stripe=new T.TorusGeometry(.36,.028,8,32)
const arm=box(.44,.14,.25,.05), foot=box(.27,.18,.59,.08), blade=box(.57,.05,.083,.024)
const vent=box(.04,.16,.057,.015)
for(const side of [-1,1]){
 const x=1.1*side
 part(drone,foot,dark,.31*side,-.51,0)
 part(drone,arm,dark,.74*side,.15,0).rotation.z=side*.22
 part(drone,rim,milk,x,.21,0).rotation.x=Math.PI/2
 part(drone,stripe,amber,x,.27,0).rotation.x=Math.PI/2
 const motor=new T.Group()
 motor.name=side<0?'Port':'Starboard'
 drone.add(motor);motor.position.set(x,.22,0)
 for(let i=0;i<2;i++)part(motor,blade,dark,0,0,0).rotation.y=i*Math.PI/2
 pod(mint,x,.24,0,.078)
 tracks.push(new T.QuaternionKeyframeTrack(motor.name+'.quaternion',times,
  times.flatMap(t=>[0,Math.sin(side*t*tau),0,Math.cos(side*t*tau)])))
 for(let i=0;i<3;i++)part(drone,vent,dark,side*.67,.13,.14-i*.13).rotation.x=-.3
}
const clip=new T.AnimationClip('Hover',2,tracks)
const size=new T.Box3().setFromObject(scene).getSize(new T.Vector3())
const options={name:'Пико · курьер',w:size.x,h:size.y,d:size.z,yaw:25,solid:false,clip:0}

// Node has Blob but GLTFExporter also expects the browser FileReader interface.
globalThis.FileReader ??= class {
 async readAsArrayBuffer(blob){this.result=await blob.arrayBuffer();this.onloadend()}
}
const raw=Buffer.from(await new GLTFExporter().parseAsync(scene,{binary:true,animations:[clip]}))
const end=20+raw.readUInt32LE(12)
const json=JSON.parse(raw.subarray(20,end)),mesh=raw.subarray(end+8)
const image=face()
const pad=(b,n=0)=>Buffer.concat([b,Buffer.alloc((4-b.length%4)%4,n)])
const binary=pad(Buffer.concat([mesh,image]))
json.buffers[0].byteLength=binary.length
json.images=[{mimeType:'image/png',bufferView:json.bufferViews.length}]
json.bufferViews.push({buffer:0,byteOffset:mesh.length,byteLength:image.length})
json.textures=[{source:0}]
const display=json.materials.find(m=>m.name==='Display')
display.pbrMetallicRoughness.baseColorTexture={index:0}
display.emissiveTexture={index:0}
display.emissiveFactor=[.75,.75,.75]
const bytes=pad(Buffer.from(JSON.stringify(json)),32)
const glb=Buffer.concat([Buffer.from('glTF'),u32(2),u32(28+bytes.length+binary.length),
 u32(bytes.length),Buffer.from('JSON'),bytes,u32(binary.length),Buffer.from('BIN\0'),binary])
const path=new URL('Examples/Pico.dimoboxmodel',import.meta.url)
await mkdir(new URL('.',path),{recursive:true})
await writeFile(path,await encodeModel([new File([glb],'Pico.glb',{type:'model/gltf-binary'})],options))
const decoded=await decodeModel(await readFile(path))
assert.deepEqual(decoded.settings,options)
assert.deepEqual(Buffer.from(await decoded.files[0].arrayBuffer()),glb)
assert.equal(json.animations[0].channels.length,3)
console.log('Pico.dimoboxmodel',glb.length,'bytes GLB, embedded PNG, Hover animation')
