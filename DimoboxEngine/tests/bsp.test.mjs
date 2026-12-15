import {test} from 'node:test'
import assert from 'node:assert/strict'
import {zipSync,strToU8} from 'three/addons/libs/fflate.module.js'
import {parseBsp} from '../bsp.mjs'

// An original 16 x 8 quad on Z=3. Reverse edge 1 to test signed surfedges.
function map(version=20,pak=new Uint8Array(),hdr=false) {
  const b=new ArrayBuffer(2048+pak.length),d=new DataView(b)
  let head=1036
  const i=(p,n)=>d.setInt32(p,n,true),s=(p,n)=>d.setUint16(p,n,true),f=(p,n)=>d.setFloat32(p,n,true)
  const section=(id,length)=>{
    i(8+16*id,head);i(12+16*id,length)
    head+=length
    return head-length
  }
  i(0,0x50534256);i(4,version)
  f(section(1,20)+8,1)
  const data=section(2,32);i(data+16,16);i(data+20,8)
  const xyz=section(3,48)
  ;[0,0,3,16,0,3,16,8,3,0,8,3].forEach((value,k)=>f(xyz+k*4,value))
  const info=section(6,72);f(info,1);f(info+20,1)
  const face=section(hdr?58:7,56);s(face+8,4);s(face+12,-1)
  const edges=section(12,16)
  ;[0,1,2,1,2,3,3,0].forEach((value,k)=>s(edges+k*2,value))
  const se=section(13,16);[0,-1,2,3].forEach((value,k)=>i(se+k*4,value))
  i(section(14,48)+44,1)
  new Uint8Array(b).set(pak,section(40,pak.length))
  new Uint8Array(b).set(strToU8('test/stone\0'),section(43,11))
  section(44,4)
  return b
}
function pixel() {
  const b=new Uint8Array(84)
  b.set([86,84,70,0,7,0,0,0,2,0,0,0,80,0,0,0,1,0,1])
  b[24]=1;b[56]=1;b.fill(255,57,61);b[63]=1
  b.set([230,130,80,255],80)
  return b
}
test('VBSP 19..21 — world units, Y up, signed edges and UV',async()=>{
  for(const version of [19,20,21]){
    const missing=new Set()
    const root=await parseBsp(map(version,undefined,version===21),[],missing)
    const [mesh]=root.children,g=mesh.geometry
    assert.equal(g.index.count,6)
    assert.equal(g.attributes.position.getY(2),3)
    assert.equal(g.attributes.position.getZ(2),-8)
    assert.equal(g.attributes.normal.getY(0),1)
    assert.deepEqual([...g.attributes.uv.array],[0,0,1,0,1,1,0,1])
    assert.ok(missing.has('test/stone.vtf'))
  }
})
test('embedded VMT and VTF or user texture by basename',async()=>{
  const mat=strToU8('LightmappedGeneric { "$basetexture" "test/red" }')
  for(const external of [false,true]){
    const entries={'materials/test/stone.vmt':mat}
    if(!external)entries['materials/test/red.vtf']=pixel()
    const missing=new Set()
    const files=external?[new File([pixel()],'RED.VTF')]:[]
    const root=await parseBsp(map(20,zipSync(entries)),files,missing)
    assert.deepEqual([...missing],[])
    assert.deepEqual([...root.children[0].material.map.image.data],[230,130,80,255])
  }
})
test('invalid lumps and compressed VBSP are rejected',async()=>{
  const bad=map(),compressed=map()
  new DataView(bad).setUint32(8+16*3,0xffffffff,true)
  new DataView(compressed).setUint32(20+16*7,512,true)
  await assert.rejects(parseBsp(bad),/границ/)
  await assert.rejects(parseBsp(compressed),/LZMA/)
  await assert.rejects(parseBsp(map(22)),/19/)
})
