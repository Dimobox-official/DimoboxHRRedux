import {test} from 'node:test'
import assert from 'node:assert/strict'
import {encodeModel,decodeModel} from '../model.mjs'
test('Dimobox Model 1 preserves textures, binary, names and measurements',async()=>{
 const files=[new File(['mesh'],'Станция.obj'),new File([new Uint8Array([0,24,27,255])],'map.png',{type:'image/png'})]
 const out=await encodeModel(files,{name:'Депо',w:1.75,clip:-1})
 const p=await decodeModel(out.buffer)
 assert.equal(p.files[0].name,files[0].name)
 assert.equal(p.settings.w,1.75)
 assert.deepEqual(await p.files[1].arrayBuffer(),await files[1].arrayBuffer())
 out[out.length-34]^=1
 await assert.rejects(decodeModel(out),/SHA-256/)
 await assert.rejects(decodeModel(out.subarray(0,-1)))
 out[8]=3
 await assert.rejects(decodeModel(out))
})
