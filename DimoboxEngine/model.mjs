// Dimobox Model 1, all integer fields are little-endian. Payloads are never executed.
const utf8=new TextEncoder(), text=new TextDecoder('utf-8',{fatal:true})
const magic='DIMOBX3D',prefix=20,max=128*1024*1024
const sha=async data=>new Uint8Array(await crypto.subtle.digest('SHA-256',data))
function check(b){if(!b)throw Error('Повреждён или не поддерживается файл Dimobox Model')}
export async function encodeModel(files,o){
 const entries=[]
 for(const file of files)entries.push({name:file.name,mime:file.type,bytes:file.size})
 const meta=utf8.encode(JSON.stringify({name:o.name,w:o.w,h:o.h,d:o.d,yaw:o.yaw,solid:o.solid,clip:o.clip,files:entries}))
 const n=files.reduce((sum,file)=>sum+file.size,0)
 check(files.length>0&&files.length<=1024&&n<=max&&meta.length<=1024*1024)
 const bytes=new Uint8Array(prefix+meta.length+n+32),v=new DataView(bytes.buffer)
 bytes.set(utf8.encode(magic));v.setUint32(8,1,true);v.setUint32(12,meta.length,true);v.setUint32(16,n,true);bytes.set(meta,prefix)
 let pos=prefix+meta.length
 for(const file of files){bytes.set(new Uint8Array(await file.arrayBuffer()),pos);pos+=file.size}
 bytes.set(await sha(bytes.subarray(0,pos)),pos)
 return bytes
}
export async function decodeModel(buffer){
 const bytes=new Uint8Array(buffer),v=new DataView(bytes.buffer,bytes.byteOffset,bytes.byteLength)
 check(bytes.length>=prefix+32&&text.decode(bytes.subarray(0,8))===magic&&v.getUint32(8,true)===1)
 const info=v.getUint32(12,true),size=v.getUint32(16,true)
 check(info<=1024*1024&&size<=max&&prefix+info+size+32===bytes.length)
 const sum=await sha(bytes.subarray(0,-32))
 if(sum.some((x,i)=>x!==bytes[bytes.length-32+i]))throw Error('Контрольная сумма SHA-256 не совпадает')
 const raw=JSON.parse(text.decode(bytes.subarray(prefix,prefix+info)))
 let pos=prefix+info
 check(Array.isArray(raw.files)&&raw.files.length>0&&raw.files.length<=1024)
 const files=raw.files.map(f=>{
  check(Number.isSafeInteger(f.bytes)&&f.bytes>=0&&pos+f.bytes<=bytes.length-32&&typeof f.name==='string'&&f.name.length<=1024&&!f.name.endsWith('.dimoboxmodel'))
  const file=new File([bytes.subarray(pos,pos+f.bytes)],f.name,{type:String(f.mime||'')});pos+=f.bytes;return file
 })
 check(pos===bytes.length-32)
 const {name,w,h,d,yaw,solid,clip}=raw
 return {files,settings:{name,w,h,d,yaw,solid,clip}}
}
