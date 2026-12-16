// Run from the project directory. Optional argument points to a locally
// converted archive, never a game executable, script or source asset.
import assert from 'node:assert/strict'
import {readFileSync,writeFileSync,mkdtempSync,rmSync,rmdirSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {inflateSync} from 'node:zlib'
import {openVpk,packArchive,vtfToDds} from '../tools/source_pack.mjs'
import {importConstruct} from '../tools/import_construct.mjs'

const u32=v=>{const b=Buffer.alloc(4);b.writeUInt32LE(v);return b}
function unpack(b) {
  let p=4
  const entries=[]
  for(let i=0;i<b.readUInt32LE();i++){
    const len=b.readUInt32LE(p)
    p+=4
    const name=b.toString('utf8',p,p+len);p+=len
    const size=b.readUInt32LE(p),packed=b.readUInt32LE(p+4),off=Number(b.readBigUInt64LE(p+8))
    entries.push({name,size,packed,off});p+=24
  }
  assert.equal(p+4,b.readUInt32LE(p))
  const files=new Map()
  for(const {name,size,packed,off} of entries) {
    const start=p+4+off
    const raw=b.subarray(start,start+(packed||size))
    const data=packed?inflateSync(raw,{maxOutputLength:size}):raw
    assert.equal(data.length,size)
    assert(!files.has(name))
    files.set(name,data)
  }
  return files
}

const bytes=Buffer.alloc(5000,44)
assert.deepEqual(unpack(packArchive(new Map([['data/test.vec',bytes]]))).get('data/test.vec'),bytes)
assert.throws(()=>packArchive(new Map([['../stolen.bin',bytes]])),/Invalid archive key/)
assert.throws(()=>importConstruct(Buffer.alloc(10)),/VBSP/)
const malformed=Buffer.alloc(1036)
malformed.write('VBSP');malformed.writeUInt32LE(20,4);malformed.writeUInt32LE(0x7fffffff,12)
assert.throws(()=>importConstruct(malformed),/lump/)

// VPK v2 with two preload bytes and an inline archive tail.
const root=mkdtempSync(join(tmpdir(),'dimobox-vpk-'))
try {
  const name=join(root,'local_dir.vpk'),row=Buffer.alloc(18)
  row.writeUInt16LE(2,4);row.writeUInt16LE(32767,6)
  row.writeUInt32LE(3,12);row.writeUInt16LE(65535,16)
  const tree=Buffer.concat([Buffer.from('vtf\0materials/test\0Sample\0'),row,Buffer.from('ab\0\0\0')])
  const file=Buffer.concat([u32(0x55aa1234),u32(2),u32(tree.length),u32(3),Buffer.alloc(12),tree,Buffer.from('cde')])
  writeFileSync(name,file)
  const vpk=openVpk(name),read=vpk.get('materials/test/sample.vtf')
  assert.equal(read().toString(),'abcde')
  writeFileSync(name,file.subarray(0,-1))
  assert.throws(read,/Truncated/)
}finally{
  rmSync(join(root,'local_dir.vpk'),{force:true})
  rmdirSync(root)
}

// VTF stores lower mips first and interleaves animation frames at every level.
const vtf=Buffer.alloc(80+8*2+32*2)
vtf.write('VTF');vtf.writeUInt32LE(7,4);vtf.writeUInt32LE(2,8);vtf.writeUInt32LE(80,12)
vtf.writeUInt16LE(8,16);vtf.writeUInt16LE(8,18);vtf.writeUInt16LE(2,24)
vtf.writeUInt32LE(13,52);vtf[56]=2;vtf.writeUInt16LE(1,63)
vtf.fill(51,80,88);vtf.fill(99,96,128)
assert.equal(vtfToDds(vtf).toString('ascii',84,88),'DXT1')
assert.deepEqual(vtfToDds(vtf).subarray(128),Buffer.alloc(32,99))
assert.deepEqual(vtfToDds(vtf,4).subarray(128),Buffer.alloc(8,51))
assert.throws(()=>vtfToDds(vtf.subarray(0,-1)),/Truncated/)

function checkLevel(archive,id){
  const files=unpack(archive),dir='data/levels/'+id+'/'
  const rhm=files.get(dir+id+'.rhm'),meta=files.get(dir+id+'.metabin')
  assert.equal(rhm.toString('ascii',0,4),'RHM ')
  const vc=meta.readUInt32LE(32),ic=meta.readUInt32LE(28),groups=meta.readUInt32LE(36)
  const indexStart=16+32*vc
  assert.equal(rhm.length,indexStart+ic*2)
  const config=files.get('data/scripts/gameplay/levels/'+id+'/level.nut').toString()
  const [x,y,z]=config.match(/Position = ::Vector\( (.+?) \)/)[1].split(',').map(Number)
  const [w,,,qz]=config.match(/Orientation = ::Quaternion\( (.+?) \)/)[1].split(',').map(Number)
  const yaw=Math.PI/2-2*Math.atan2(qz,w)
  assert(Math.abs(yaw-(id==='gm_construct'?Math.PI:Math.PI*.5))<.001)
  let floor=-Infinity,p=40,vertices=0,indices=0,wet=0
  for(let i=0;i<groups;i++){
    const n=meta.readUInt32LE(p);p+=4
    const name=meta.toString('utf8',p,p+n);p+=n
    const mat=files.get(dir+'materials/'+name+'.mat').toString()
    const texture=mat.match(/Diffuse = "([^"]+)"/)[1]
    const dds=files.get(dir+'textures/'+texture+'.dds')
    assert.equal(dds.toString('ascii',0,4),'DDS ')
    const start=meta.readUInt32LE(p+24),first=meta.readUInt32LE(p+28)
    const count=meta.readUInt32LE(p+32),size=meta.readUInt32LE(p+36)
    assert.equal(start,vertices);assert.equal(first,indices)
    p+=44;vertices+=size;indices+=count*3
    if(mat.includes('Name = "water"'))wet++
    function pos(j) {
      const idx=rhm.readUInt16LE(indexStart+2*(first+j))
      assert(idx<size)
      const off=16+32*(start+idx)
      return [0,4,8].map(k=>rhm.readFloatLE(off+k))
    }
    for(let j=0;j<count*3;j+=3){
      const a=pos(j),b=pos(j+1),c=pos(j+2)
      if(mat.match(/Name = "(water|translucent)"|PhysicsCollisionGroup = "0"/))continue
      const bx=b[0]-a[0],by=b[1]-a[1],cx=c[0]-a[0],cy=c[1]-a[1]
      const area=bx*cy-cx*by
      if(area<=1e-6)continue
      const u=((x-a[0])*cy-(y-a[1])*cx)/area,v=((y-a[1])*bx-(x-a[0])*by)/area
      if(Math.min(u,v,1-u-v)<-.0001)continue
      const height=(1-u-v)*a[2]+u*b[2]+v*c[2]
      if(height<=z+1.6)floor=Math.max(floor,height)
    }
  }
  assert.equal(vertices,vc)
  assert.equal(indices,ic)
  assert.equal(meta.length,p)
  assert(wet>0)
  assert(z-floor>=-.01&&z-floor<.5,'missing floor at spawn, gap '+(z-floor))
  console.log(id,vertices,'vertices,',ic/3,'triangles, spawn gap',(z-floor).toFixed(3),'m')
}
checkLevel(readFileSync(new URL('../../app/src/main/assets/sandbox/pc_arch_dimobox_sandbox.bin',import.meta.url)),'dm_sandbox')
if(process.argv[2])checkLevel(readFileSync(process.argv[2]),'gm_construct')
