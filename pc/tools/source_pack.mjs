// Local asset conversion for the HR mobile/desktop renderer. No archive member is
// ever expanded to a path on disk. Keep user-owned archives outside the repo.
import {openSync, fstatSync, readSync, closeSync} from 'node:fs'
import {deflateSync} from 'node:zlib'

const MB=1024**2
function check(value,msg){if(!value)throw Error(msg)}
export function packArchive(files) {
  check(files.size>0&&files.size<=262144,'Invalid archive member count')
  const rows=[],parts=[],seen=new Set()
  let offset=0
  for(const [name,bytes] of files) {
    check(name.length>0&&name.length<=512&&/^[a-z0-9_./-]+$/i.test(name)
      && !name.startsWith('/')&&!name.includes('..')&&!seen.has(name.toLowerCase()),'Invalid archive key '+name)
    seen.add(name.toLowerCase())
    const b=Buffer.from(bytes)
    check(b.length<=192*MB,'Archive member too large')
    const z=b.length>512?deflateSync(b,{level:4}):b
    const compressed=z.length<b.length
    const row=Buffer.alloc(28+name.length)
    row.writeUInt32LE(name.length)
    row.write(name,4,'ascii')
    row.writeUInt32LE(b.length,4+name.length)
    row.writeUInt32LE(compressed?z.length:0,8+name.length)
    row.writeBigUInt64LE(BigInt(offset),12+name.length)
    parts.push(compressed?z:b); rows.push(row)
    offset+=parts.at(-1).length
    check(offset<=768*MB,'Archive exceeds import limit')
  }
  const header=Buffer.alloc(4),base=Buffer.alloc(4)
  header.writeUInt32LE(rows.length)
  const length=8+rows.reduce((n,r)=>n+r.length,0)
  check(length<=32*MB,'Directory too large')
  base.writeUInt32LE(length)
  return Buffer.concat([header,...rows,base,...parts])
}

function slice(file,offset,size) {
  check(size>=0&&size<=192*MB,'VPK member too large')
  const fd=openSync(file,'r')
  try {
    check(offset>=0&&offset+size<=fstatSync(fd).size,'Truncated VPK '+file)
    const b=Buffer.alloc(size)
    for(let i=0;i<size;) {
      const n=readSync(fd,b,i,size-i,offset+i)
      check(n>0,'VPK read failed')
      i+=n
    }
    return b
  } finally { closeSync(fd) }
}

// Each map value is a lazy Buffer reader, so even multi-GB packs fit in memory.
export function openVpk(file) {
  check(/_dir\.vpk$/i.test(file),'Specify the directory VPK')
  const h=slice(file,0,12),version=h.readUInt32LE(4),size=h.readUInt32LE(8)
  check(h.readUInt32LE()===0x55aa1234&&[1,2].includes(version)&&size<=48*MB,'Unsupported VPK')
  const start=version===1?12:28,tree=slice(file,start,size),entries=new Map()
  let p=0
  function word() {
    const end=tree.indexOf(0,p)
    check(end>=p&&end-p<=1024,'Invalid VPK tree string')
    const value=tree.toString('utf8',p,end)
    p=end+1
    return value
  }
  for(let ext=word();ext;ext=word())for(let dir=word();dir;dir=word())for(let base=word();base;base=word()) {
    const preload=tree.readUInt16LE(p+4),part=tree.readUInt16LE(p+6)
    const offset=tree.readUInt32LE(p+8),length=tree.readUInt32LE(p+12)
    check(tree.readUInt16LE(p+16)===65535&&p+18+preload<=size,'Invalid VPK record')
    p+=18
    const prefix=tree.subarray(p,p+preload)
    p+=preload
    const key=((dir===' '?'':dir+'/')+base+(ext===' '?'':'.'+ext)).replaceAll('\\','/').toLowerCase()
    const inline=part===0x7fff
    const path=inline?file:file.replace(/_dir\.vpk$/i,'_'+String(part).padStart(3,'0')+'.vpk')
    entries.set(key,()=>length?Buffer.concat([prefix,slice(path,offset+(inline?start+size:0),length)]):Buffer.from(prefix))
    check(entries.size<500000,'VPK tree too large')
  }
  return entries
}

const layout=new Map([[0,'RGBA'],[1,'ABGR'],[2,'RGB'],[3,'BGR'],[5,'I'],[6,'IA'],[8,'A'],[11,'ARGB'],[12,'BGRA'],[16,'BGRX']])
const block=new Map([[13,'DXT1'],[14,'DXT3'],[15,'DXT5'],[20,'DXT1']])
function bytes(w,h,fmt) {
  if(!w&&!h)return 0
  if(block.has(fmt))return Math.ceil(w/4)*Math.ceil(h/4)*(block.get(fmt)==='DXT1'?8:16)
  check(layout.has(fmt),'Unsupported VTF image format '+fmt)
  return w*h*layout.get(fmt).length
}
function dds(w,h,data,dxt) {
  const b=Buffer.alloc(128)
  b.write('DDS ')
  b.writeUInt32LE(124,4);b.writeUInt32LE(dxt?0x81007:0x100f,8)
  b.writeUInt32LE(h,12);b.writeUInt32LE(w,16)
  b.writeUInt32LE(dxt?data.length:w*4,20);b.writeUInt32LE(1,28)
  b.writeUInt32LE(32,76);b.writeUInt32LE(dxt?4:65,80)
  if(dxt)b.write(dxt,84)
  else {
    b.writeUInt32LE(32,88)
    ;[0xff0000,0xff00,0xff,0xff000000].forEach((m,i)=>b.writeUInt32LE(m,92+i*4))
  }
  b.writeUInt32LE(0x1000,108)
  return Buffer.concat([b,data])
}
export function rgbaDds(w,h,pixels) {
  check(pixels.length===w*h*4,'RGBA dimensions')
  const b=Buffer.from(pixels)
  for(let i=0;i<b.length;i+=4){const r=b[i]; b[i]=b[i+2]; b[i+2]=r}
  return dds(w,h,b)
}

// PC VTF 7.x, first animation frame. Keep DXT blocks intact, using a stored
// mip rather than resampling on the CPU. Engine generates its own mip chain.
export function vtfToDds(b,maxSide=1024) {
  const u=i=>b.readUInt32LE(i),s=i=>b.readUInt16LE(i)
  check(b.length>=64&&u(0)===0x00465456&&u(4)===7&&u(8)<=5,'Unsupported VTF')
  const w=s(16),h=s(18),frames=s(24),fmt=u(52),mips=b[56],header=u(12)
  check(w&&h&&w<=8192&&h<=8192&&frames&&mips&&mips<=14&&!(u(20)&0x4000)&&
    (u(8)<2||s(63)<=1)&&header>=64&&header<=b.length,'Unsupported VTF dimensions')
  let pos=header+bytes(b[61],b[62],u(57))
  if(u(8)>=3&&u(68)) {
    check(u(68)<=64&&80+8*u(68)<=header,'VTF directory out of bounds')
    pos=0
    for(let i=0;i<u(68);i++)if(u(80+i*8)===0x30)pos=u(84+i*8)
    check(pos>=header,'Missing VTF image data')
  }
  let level
  for(let i=mips-1;i>=0;i--){
    const x=Math.max(1,w>>i),y=Math.max(1,h>>i),n=bytes(x,y,fmt)
    check(pos+n*frames<=b.length,'Truncated VTF')
    if(!level||Math.max(x,y)<=maxSide)level={x,y,d:b.subarray(pos,pos+n)}
    pos+=n*frames
  }
  const {x,y,d}=level
  check(x*y<=16*1024*1024,'VTF has no suitable mip')
  if(block.has(fmt))return dds(x,y,d,block.get(fmt))
  const channels=layout.get(fmt)
  const indices=[...'BGRA'].map(c=>channels.includes(c)?channels.indexOf(c):c==='A'?-1:channels.indexOf('I'))
  const pixels=Buffer.alloc(x*y*4)
  for(let j=0,k=0;j<pixels.length;j+=4,k+=channels.length)for(let i=0;i<4;i++)
    pixels[j+i]=indices[i]<0?255:d[k+indices[i]]
  return dds(x,y,pixels)
}
