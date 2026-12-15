import {test} from 'node:test'
import assert from 'node:assert/strict'
import {SRGBColorSpace,NoColorSpace,ClampToEdgeWrapping,RepeatWrapping,NearestFilter,LinearMipmapLinearFilter} from 'three'
import {decodeVTF} from '../vtf.mjs'

// All byte streams in this test are handmade, including the BC blocks and resource table.
function vtf(payload,{minor=2,format=0,width=1,height=1,flags=0,frames=1,mips=1,preview=false,gap=0}={}) {
  const entries=minor>=3?(preview?2:1):0
  const header=minor<2?64:80+entries*8
  const offset=header+(preview?8:0)+gap
  const buf=new Uint8Array(offset+payload.length+17).subarray(11,-6)
  const view=new DataView(buf.buffer,buf.byteOffset,buf.byteLength)
  const u32=(p,v)=>view.setUint32(p,v,true),u16=(p,v)=>view.setUint16(p,v,true)
  buf.set([86,84,70,0])
  u32(4,7);u32(8,minor);u32(12,header)
  u16(16,width);u16(18,height);u32(20,flags);u16(24,frames)
  u32(52,format);buf[56]=mips
  u32(57,preview?13:0xffffffff)
  if(preview) { buf[61]=2;buf[62]=2;buf.fill(193,header,header+8) }
  if(minor>=2) u16(63,1)
  if(entries){
    u32(68,entries)
    if(preview){u32(80,1);u32(84,header)}
    u32(header-8,0x30);u32(header-4,offset)
  }
  buf.set(payload,offset)
  return buf
}
const pixel=(tex,index=0)=>[...tex.image.data.slice(index*4,index*4+4)]
const red=[255,0,0,255],blue=[0,0,255,255]
const redBC=[0,248,31,0,0,0,0,0]
const blueBC=[31,0,0,248,0,0,0,0]

test('7.0–7.5 skip thumbnails, read unaligned Uint8Array slices and honour resource offsets',()=>{
  for(let minor=0;minor<=5;minor++){
    const bytes=vtf([5,12,43,255],{minor,preview:true,gap:minor>=3?13:0})
    const tex=decodeVTF(bytes)
    assert.ok(tex.isDataTexture)
    assert.equal(tex.flipY,false)
    assert.equal(tex.userData.vtf.version,'7.'+minor)
    assert.equal(tex.userData.vtf.hasAlpha,false)
    assert.equal(tex.colorSpace,SRGBColorSpace)
    bytes.fill(0)
    assert.deepEqual(pixel(tex),[5,12,43,255])
  }
})

test('BGRA, ABGR, ARGB, RGB, BGRX, IA and normal-map sampling flags',()=>{
  for(const [format,data,expected] of [
    [12,[1,2,3,4],[3,2,1,4]], [1,[1,2,3,4],[4,3,2,1]], [11,[1,2,3,4],[2,3,4,1]],
    [2,[1,2,3],[1,2,3,255]], [16,[1,2,3,4],[3,2,1,255]], [6,[22,90],[22,22,22,90]]
  ]) {
    const tex=decodeVTF(vtf(data,{format,flags:0x85}))
    assert.deepEqual(pixel(tex),expected)
    assert.equal(tex.colorSpace,NoColorSpace)
    assert.equal(tex.wrapS,ClampToEdgeWrapping)
    assert.equal(tex.wrapT,RepeatWrapping)
    assert.equal(tex.magFilter,NearestFilter)
  }
})

test('smallest mip is stored first, each level includes every frame',()=>{
  const payload=[...blue,...red,...red,...red,...blue,...blue]
  const tex=decodeVTF(vtf(payload,{width:2,frames:2,mips:2,minor:5,gap:11}))
  assert.equal(tex.userData.vtf.frames,2)
  assert.equal(tex.minFilter,LinearMipmapLinearFilter)
  assert.deepEqual(pixel(tex),red)
  assert.deepEqual(pixel(tex,1),red)
  assert.equal(tex.mipmaps.length,2)
  assert.equal(tex.image.data,tex.mipmaps[0].data)
  assert.deepEqual([...tex.mipmaps[1].data],blue)
  assert.throws(()=>decodeVTF(vtf(payload.slice(0,-1),{width:2,frames:2,mips:2})),/неполные/)
})

test('DXT1 clips partial blocks and decodes BC1 palettes, including a one-bit alpha tile',()=>{
  const tiles=[...blueBC,0,248,31,0,228,228,228,228,...blueBC]
  const tex=decodeVTF(vtf(tiles,{format:13,width:5,height:2,mips:2}))
  assert.equal(tex.image.data.length,40)
  assert.deepEqual(pixel(tex),red)
  assert.deepEqual(pixel(tex,1),blue)
  assert.deepEqual(pixel(tex,2),[170,0,85,255])
  assert.deepEqual(pixel(tex,3),[85,0,170,255])
  assert.deepEqual(pixel(tex,4),blue)
  assert.deepEqual(pixel(tex,5),red)
  const alpha=decodeVTF(vtf([31,0,0,248,0b00001110,0,0,0],{width:2,format:20}))
  assert.deepEqual(pixel(alpha),[127,0,127,255])
  assert.deepEqual(pixel(alpha,1),[0,0,0,0])
  assert.equal(alpha.userData.vtf.hasAlpha,true)
})

test('DXT3 explicit alpha, four-color BC2 even when the first palette entry is smaller',()=>{
  const data=[0x70,0xf2,0,0,0,0,0,0,31,0,0,248,255,0,0,0]
  const tex=decodeVTF(vtf(data,{format:14,width:4}))
  for (const [i,a] of [0,119,34,255].entries()) assert.deepEqual(pixel(tex,i),[170,0,85,a])
})
test('DXT5 decodes both interpolation modes including the high 24 bits',()=>{
  for(const [a,b,values] of [[255,3,[255,3,219,183,147,111,75,39]], [0,100,[0,100,20,40,60,80,0,255]]]) {
    const codes=[0,1,2,3,4,5,6,7,5,6,7,4,1,0,2,3]
    let bits=0n
    for(let i=0;i<16;i++) bits|=BigInt(codes[i])<<BigInt(3*i)
    const indices=Array.from({length:6},(_,i)=>Number((bits>>BigInt(8*i))&255n))
    const tex=decodeVTF(vtf([a,b,...indices,...redBC],{format:15,width:4,height:4,minor:4}))
    codes.forEach((v,i)=>assert.deepEqual(pixel(tex,i),[255,0,0,values[v]]))
  }
})

test('rejects invalid headers, unsupported formats, oversized images, bad directories and truncation',()=>{
  const corrupt=(pos,value)=>{
    const data=vtf(red,{minor:5})
    data[pos]=value
    return data
  }
  for(const invalid of [
    null,new Uint8Array(63), corrupt(0,0),corrupt(4,6),corrupt(8,9),corrupt(12,64),
    corrupt(63,2),corrupt(68,33),corrupt(80,0),corrupt(83,2),corrupt(84,0),corrupt(84,254),
    vtf(red,{flags:0x4000}),vtf(red,{width:0}),vtf(red,{mips:0}),vtf(red,{mips:17}),
    vtf(red,{frames:0}),vtf(red,{format:78}),vtf(red,{format:15}),vtf([],{width:9000})
  ]) assert.throws(()=>decodeVTF(invalid),/VTF/)
  assert.throws(()=>decodeVTF(vtf([],{width:8192,height:8192,format:13})),/96 МиБ/)
})
