import {test} from 'node:test'
import assert from 'node:assert/strict'
import {normalize,template,context,changes,legacy} from '../core.mjs'
test('generated maps have clear routes, unique ids, free spawns and no overlapping walls',()=>{
 for(const theme of ['Марс','Ледяной лабиринт','Станция'])for(const count of [1,3,7,12]){
  const scene=template(theme+' '+count)
  const {analysis}=context(scene,'test')
  assert.equal(analysis.counts.goal,count)
  assert.deepEqual(analysis.issues,[],theme+count)
  assert.ok(analysis.routes.every(r=>r.reachable))
  assert.equal(legacy(scene).trim().split('\r\n').length,1+scene.objects.length)
 }
})
test('untrusted content cannot inject extra fields or ambiguous transforms',()=>{
 const scene=template(), sample=scene.objects[0]
 assert.throws(()=>normalize({objects:[sample,sample]}))
 assert.throws(()=>normalize({objects:[{...sample,x:NaN}]}))
 assert.throws(()=>normalize({objects:[{...sample,type:'script'}]}))
 const a=normalize({objects:[{...sample,code:'evil'}]})
 assert.ok(!('code' in a.objects[0]))
 assert.equal(changes(scene,a).removed.length,scene.objects.length-1)
})
