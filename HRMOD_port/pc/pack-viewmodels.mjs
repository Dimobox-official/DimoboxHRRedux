// Pack the local OneShot converters' output. Only converted files are read.
// Usage: node pc/pack-viewmodels.mjs [input directory] [output directory]
import {existsSync, readFileSync, writeFileSync, renameSync, mkdirSync} from "node:fs"
import {fileURLToPath} from "node:url"
import {resolve,join} from "node:path"
const base=fileURLToPath(new URL("../../",import.meta.url))
const input=resolve(process.argv[2]||join(base,"HR_recovery","oneshot","dist","PC","mods","hl2"))
const dest=resolve(process.argv[3]||base)
const ids="pistol 357 smg1 ar2 shotgun crossbow rpg grenade crowbar physcannon bugbait stunstick slam".split(" ")
const entries=[]
let offset=0
for(const id of ids) {
  const mesh=join(input,id+".hvm")
  if(!existsSync(mesh))continue
  let vertices=0
  for(const suffix of [".hvm",".hva","_fire.wav","_reload.wav"]) {
    const file=join(input,id+suffix)
    if(!existsSync(file))continue
    const data=readFileSync(file)
    const magic=suffix===".hvm"?"HVM1":suffix===".hva"?"HVA1":"RIFF"
    if(!data.length||data.length>64*1024*1024||data.toString("ascii",0,4)!==magic)throw Error("Invalid "+file)
    const u=p=>data.readUInt32LE(p)
    if(magic==="HVM1"){
      let i=8
      if(u(4)>64||!u(4))throw Error(file)
      for(let part=0;part<u(4);++part){
        const n=u(i),w=u(i+4),h=u(i+8)
        if(!n||n%3||!w||!h||w>4096||h>4096||(vertices+=n)>160000)throw Error(file)
        i+=12+4*w*h+32*n
      }
      if(i!==data.length)throw Error(file)
    }else if(magic==="HVA1"){
      const bones=u(4),clips=u(12)
      if(!bones||bones>128||!clips||clips>32||vertices!==u(8))throw Error(file)
      let i=16+40*vertices
      const names=[]
      for(let n=0;n<clips;++n){
        names.push(data.toString("ascii",i,i+16).split("\0")[0])
        const frames=u(i+16),fps=data.readFloatLE(i+20)
        if(!frames||frames>2048||!(fps>0&&fps<=240))throw Error(file)
        i+=24+48*bones*frames
      }
      if(i!==data.length||!names.includes("idle"))throw Error(file)
      console.log(id,vertices,"vertices",bones,"bones",names.join(","))
    }
    const name=Buffer.from("data/local/hl2/"+id+suffix)
    const rec=Buffer.alloc(28+name.length)
    rec.writeUInt32LE(name.length); name.copy(rec,4)
    rec.writeUInt32LE(data.length,4+name.length)
    rec.writeBigUInt64LE(BigInt(offset),12+name.length)
    entries.push({rec,data})
    offset+=data.length
  }
}
if(!entries.length)throw Error("No converted HVM models in "+input)
mkdirSync(dest,{recursive:true})
const head=Buffer.alloc(4), baseOffset=Buffer.alloc(4)
head.writeUInt32LE(entries.length)
baseOffset.writeUInt32LE(8+entries.reduce((s,e)=>s+e.rec.length,0))
const output=join(dest,"pc_arch_hl2view.bin")
const tmp=output+"."+process.pid+".tmp"
writeFileSync(tmp,Buffer.concat([head,...entries.map(e=>e.rec),baseOffset,...entries.map(e=>e.data)]),{flag:"wx"})
renameSync(tmp,output)
console.log(entries.length,"entries",offset,"bytes",output)
