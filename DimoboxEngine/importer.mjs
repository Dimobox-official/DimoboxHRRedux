import { Box3, Group, LoadingManager, Mesh, MeshStandardMaterial, Vector3 } from 'three';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
import { OBJLoader } from 'three/addons/loaders/OBJLoader.js';
import { MTLLoader } from 'three/addons/loaders/MTLLoader.js';
import { FBXLoader } from 'three/addons/loaders/FBXLoader.js';
import { STLLoader } from 'three/addons/loaders/STLLoader.js';
import { parseBsp } from './bsp.mjs';

const modelExt = /\.(glb|gltf|obj|fbx|stl|bsp)$/i;
const fallback = 'data:image/gif;base64,R0lGODlhAQABAIAAAP///wAAACwAAAAAAQABAAACAUwAOw==';
const normalize = path => path.replaceAll('\\', '/').replace(/^\.\//,'').toLowerCase();

// No relative browser requests. Resolve only files explicitly selected by the user.
function resources(files, missing, model) {
  const paths = new Map(), names = new Map(), urls = new Map(), labels = new Map();
  const binaryTextures = /\.(glb|gltf|fbx)$/i.test(model.name);
  for (const f of files) {
    const name = normalize(f.name).split('/').pop();
    paths.set(normalize(f.webkitRelativePath || f.name), f);
    names.set(name, names.has(name) ? null : f);
  }
  function lookup(uri) {
    let path = uri.split(/[?#]/)[0];
    try { path = decodeURIComponent(path); } catch { /* literal '%' in filename */ }
    path = normalize(path);
    if (/^(?:[a-z][a-z\d+.-]+:|\/\/)/.test(path)) return;
    return paths.get(path) || names.get(path.split('/').pop());
  }
  let done;
  const idle = new Promise(resolve => { done = resolve; });
  const manager = new LoadingManager(done, undefined, url => {
    missing.add(labels.get(url) || 'Встроенная текстура');
  });
  manager.setURLModifier(uri => {
    if (/^data:/i.test(uri)) return uri;
    // Embedded binary textures may be unpacked to temporary URLs by FBX/GLTFLoader.
    if (binaryTextures && uri.startsWith('blob:')) {
      labels.set(uri, 'Встроенная текстура');
      return uri;
    }
    const file = lookup(uri);
    if (!file) { missing.add(uri); return fallback; }
    if (!urls.has(file)) {
      const url = URL.createObjectURL(file);
      urls.set(file,url);
      labels.set(url,file.name);
    }
    return urls.get(file);
  });
  // Hold a ticket until all parsers have registered their asynchronous images.
  manager.itemStart('import');
  async function finish() {
    manager.itemEnd('import');
    await idle;
    for (const url of labels.keys()) URL.revokeObjectURL(url);
  }
  return {manager, lookup, finish};
}

async function parse(file, files, missing, {manager,lookup}) {
  const ext = file.name.match(modelExt)[1].toLowerCase();
  if (ext === 'obj') {
    const text = await file.text(), loader = new OBJLoader(manager);
    const refs = [...text.matchAll(/^\s*mtllib[ \t]+(.+?)\s*$/gmi)].map(m=>m[1].trim());
    const mtls = refs.length ? refs.map(ref=>{
      const f=lookup(ref);
      if (!f) missing.add(ref);
      return f;
    }).filter(Boolean) : files.filter(f=>/\.mtl$/i.test(f.name));
    if (mtls.length) {
      const sources = await Promise.all(mtls.map(m=>m.text()));
      loader.setMaterials(new MTLLoader(manager).parse(sources.join('\n'),''));
    }
    return loader.parse(text);
  }
  const data = await file.arrayBuffer();
  if (ext === 'bsp') return parseBsp(data,files,missing);
  if (ext === 'fbx') return new FBXLoader(manager).parse(data, '');
  if (ext === 'stl') {
    const geometry = new STLLoader(manager).parse(data);
    return new Mesh(geometry,new MeshStandardMaterial({vertexColors:!!geometry.hasColors}));
  }
  const loader = new GLTFLoader(manager);
  loader.register(parser => ({
    name:'LocalBuffers',
    async beforeRoot() {
      for (const image of parser.json.images || []) {
        if (image.uri?.startsWith('blob:')) {
          missing.add(image.uri);
          image.uri = fallback;
        }
      }
      for (const {uri} of parser.json.buffers || []) {
        if (uri && !/^data:/i.test(uri) && !lookup(uri))
          throw new Error('Добавьте локальный буфер модели вместе с glTF — ' + uri);
      }
    }
  }));
  const result = await loader.parseAsync(data, '');
  result.scene.animations = result.animations;
  return result.scene;
}

export async function importAsset(input) {
  const files = Array.from(input), file = files.find(f=>modelExt.test(f.name));
  if (!file) throw new Error('Выберите GLB, glTF, OBJ, FBX, STL или BSP');
  const missing = new Set(), local = resources(files,missing,file);
  let object;
  try { object = await parse(file,files,missing,local); }
  finally { await local.finish(); }

  const clips = object.animations, materials = new Set(), textures = new Set();
  let meshes = 0, triangles = 0;
  object.traverse(node => {
    if (!node.isMesh) return;
    meshes++;
    const g = node.geometry;
    triangles += Math.floor((g.index || g.attributes.position).count/3) * (node.isInstancedMesh ? node.count : 1);
    for (const m of [node.material].flat()) {
      materials.add(m);
      for (const v of Object.values(m)) if (v?.isTexture) textures.add(v);
    }
  });
  const info = {file:file.name, meshes, triangles, materials:materials.size, textures:textures.size,
    animations:clips.map((c,i)=>c.name || 'Клип '+(i+1)), missing:[...missing]};

  // Keep the artist's nodes intact for animation tracks. Only the outer group
  // receives the editor's position, rotation and non-uniform scale.
  object.updateMatrixWorld(true);
  const box = new Box3().setFromObject(object,true), extent = box.getSize(new Vector3());
  const longest = Math.max(extent.x,extent.y,extent.z);
  if (!triangles || !Number.isFinite(longest) || longest<=0)
    throw new Error('У модели нет треугольников с корректными размерами');
  const root = new Group(), normal = new Group(), k = 3/longest;
  normal.scale.setScalar(k);
  box.getCenter(normal.position).multiplyScalar(-k);
  root.add(normal.add(object));
  root.animations = clips;
  root.updateMatrixWorld(true);
  const [w,h,d] = extent.toArray().map(n=>Math.max(n*k,.001));
  return {root,clips,info,size:{w,h,d}};
}
