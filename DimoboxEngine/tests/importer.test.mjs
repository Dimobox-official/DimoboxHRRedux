import test from 'node:test';
import assert from 'node:assert/strict';
import {resolveObjectURL} from 'node:buffer';
import {Box3, Vector3} from 'three';
import {importAsset} from '../importer.mjs';

const file = (name,src) => new File([src], name);
const obj = 'v 1 1 1\nv 5 1 1\nv 1 3 2\nf 1 2 3\n';
const binary = new Float32Array([1,1,1, 5,1,1, 1,3,2]);
const gltf = uri => file('test.gltf', JSON.stringify({
  asset:{version:'2.0'}, scene:0, scenes:[{nodes:[0]}], nodes:[{mesh:0}],
  meshes:[{primitives:[{attributes:{POSITION:0}}]}],
  buffers:[{uri,byteLength:36}], bufferViews:[{buffer:0,byteLength:36}],
  accessors:[{bufferView:0,componentType:5126,count:3,type:'VEC3',min:[1,1,1],max:[5,3,2]}]
}));

test('OBJ + MTL, bounding box and independent editor transform',async()=>{
  const {root,info,size}=await importAsset([
    file('part.obj','mtllib sample.mtl\nusemtl red\n'+obj),
    file('sample.mtl','newmtl red\nKd 1 0 0\n')
  ]);
  assert.equal(info.meshes,1);
  assert.equal(info.triangles,1);
  assert.deepEqual(info.missing,[]);
  assert.equal(root.getObjectByProperty('isMesh',true).material.color.getHex(),0xff0000);
  assert.deepEqual(size,{w:3,h:1.5,d:.75});
  root.scale.set(8/size.w,2/size.h,3/size.d);
  root.position.set(1,2,3);
  const box=new Box3().setFromObject(root,true);
  assert.deepEqual(box.getCenter(new Vector3()).toArray(),[1,2,3]);
  assert.deepEqual(box.getSize(new Vector3()).toArray(),[8,2,3]);
});

test('glTF resolves encoded local paths and embedded buffers, blocks remote buffers',async()=>{
  globalThis.ProgressEvent ??= class extends Event {};
  const local=await importAsset([gltf('folder/my%20mesh.bin'), file('my mesh.bin',binary)]);
  assert.equal(local.info.triangles,1);
  const embedded=await importAsset([gltf('data:application/octet-stream;base64,'+Buffer.from(binary.buffer).toString('base64'))]);
  assert.deepEqual(embedded.size,local.size);
  await assert.rejects(importAsset([gltf('https://example.invalid/part.bin')]),/локальный буфер/);
});

test('GLB preserves an embedded translation clip',async()=>{
  const data = JSON.parse(await gltf().text());
  const bin = Buffer.from(new Float32Array([...binary,0,1, 0,0,0, 0,1,0]).buffer);
  data.buffers[0].byteLength = bin.length;
  data.bufferViews.push({buffer:0,byteOffset:36,byteLength:8},{buffer:0,byteOffset:44,byteLength:24});
  data.accessors.push({bufferView:1,componentType:5126,count:2,type:'SCALAR',min:[0],max:[1]},
    {bufferView:2,componentType:5126,count:2,type:'VEC3'});
  data.animations=[{name:'Up',samplers:[{input:1,output:2}],channels:[{sampler:0,target:{node:0,path:'translation'}}]}];
  const text=JSON.stringify(data), json=Buffer.from(text.padEnd(Math.ceil(text.length/4)*4));
  const header=new Uint32Array([0x46546c67,2,28+json.length+bin.length,json.length,0x4e4f534a]);
  const model=new File([header,json,new Uint32Array([bin.length,0x004e4942]),bin],'anim.glb');
  const {info,clips}=await importAsset([model]);
  assert.deepEqual(info.animations,['Up']);
  assert.equal(clips[0].duration,1);
});

test('OBJ waits for local images, revokes URLs and replaces network references',async()=>{
  const seen=[];
  class Image extends EventTarget {
    set src(url) {
      seen.push(url);
      queueMicrotask(()=>this.dispatchEvent(new Event('load')));
    }
  }
  globalThis.document={createElementNS:()=>new Image()};
  try {
    const remote='https://example.invalid/map.png';
    const {info}=await importAsset([
      file('a.obj','mtllib a.mtl\nusemtl m\n'+obj),
      file('a.mtl','newmtl m\nmap_Kd folder/local.png\nmap_Ks '+remote+'\n'),
      file('local.png','test')
    ]);
    assert.deepEqual(info.missing,[remote]);
    assert.equal(info.textures,2);
    assert.match(seen[0],/^blob:/);
    assert.match(seen[1],/^data:/);
    assert.equal(resolveObjectURL(seen[0]),undefined);
  } finally { delete globalThis.document; }
});

test('STL with a planar face keeps finite scale factors',async()=>{
  const {size,info}=await importAsset([file('plane.stl',`solid s
facet normal 0 0 1
outer loop
vertex 0 0 0
vertex 1 0 0
vertex 0 1 0
endloop
endfacet
endsolid s`)]);
  assert.ok(size.d>0);
  assert.equal(info.triangles,1);
});
