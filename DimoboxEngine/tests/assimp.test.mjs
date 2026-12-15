import test from 'node:test';
import assert from 'node:assert/strict';
import {convertModel,extensions} from '../assimp.mjs';

test('Assimp OFF imports one triangle with a local glTF buffer',async()=>{
  const off = new File(['OFF\n3 1 0\n0 0 0\n1 0 0\n0 1 0\n3 0 1 2\n'],'triangle.OFF');
  const texture = new File([new Uint8Array([0])],'albedo.png');
  assert.ok(extensions.includes('off'));
  const [file,bin,sidecar] = await convertModel([texture,off]);
  const gltf = JSON.parse(await file.text());
  assert.equal(file.name,'triangle.gltf');
  assert.equal(gltf.asset.version,'2.0');
  assert.equal(gltf.buffers[0].uri,bin.name);
  assert.equal(gltf.buffers[0].byteLength,bin.size);
  assert.equal(sidecar,texture);
  const primitive = gltf.meshes[0].primitives[0];
  const positions = gltf.accessors[primitive.attributes.POSITION];
  assert.equal(positions.count,3);
  assert.deepEqual(positions.max,[1,1,0]);
  assert.equal(gltf.accessors[primitive.indices].count,3);
});

test('Assimp rejects empty, invalid and excessive selections',async()=>{
  await assert.rejects(convertModel([]),/Assimp/);
  await assert.rejects(convertModel([new File(['invalid'],'bad.off')]),/Assimp/);
  await assert.rejects(convertModel(Array(513).fill(new File([],'a.off'))),/512/);
});

test('A remote texture reference becomes a local image name',async()=>{
  const obj = new File(['mtllib m.mtl\nv 0 0 0\nv 0 1 0\nv 1 0 0\nusemtl m\nf 1 2 3\n'],'test.obj');
  const mtl = new File(['newmtl m\nmap_Kd https://example.invalid/a.png\n'],'m.mtl');
  const [file] = await convertModel([obj,mtl]);
  assert.deepEqual(JSON.parse(await file.text()).images,[{uri:'a.png'}]);
});
