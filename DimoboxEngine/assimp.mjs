// Importers present in the pinned assimpjs 0.0.10 WASM build, including aliases.
// Native loaders should take precedence when a format overlaps.
export const extensions = Object.freeze((
  '3d 3ds 3mf ac ac3d acc ase ask assbin b3d blend bsp bvh cob csm dae dxf enff fbx glb gltf hmp iqm ' +
  'lwo lws lxo md2 md3 md5anim md5camera md5mesh mdc mdl mesh mesh.xml mot ms3d ndo nff obj off ogex ' +
  'pk3 ply pmx prj q3o q3s scn sib smd stl uc vta x xml xgl zae zgl'
).split(' '));
const texture = /\.(?:png|jpe?g|webp|bmp|dds|tga|ktx2?|avif|gif|tiff?|hdr|exr)$/i;
const limit = 192 * 1024 * 1024;

// This function is serialized into an isolated worker. Only data goes through postMessage.
async function job(factory, {files, wasm, limit}, send) {
  try {
    const options = wasm ? {wasmBinary: Uint8Array.from(atob(wasm), c => c.charCodeAt(0))} : {};
    const api = await factory(options);
    const list = new api.FileList();
    for (const {name, bytes} of files) list.AddFile(name, new Uint8Array(bytes));
    const result = api.ConvertFileList(list, 'gltf2');
    if (!result.IsSuccess()) throw Error('Assimp — формат или версия файла не поддерживаются (' + result.GetErrorCode() + ')');
    let total = 0;
    const output = [];
    for (let i = 0; i < result.FileCount(); ++i) {
      const file = result.GetFile(i);
      const bytes = file.GetContent();
      if ((total += bytes.length) > limit) throw Error('Результат конвертации превышает 192 МиБ');
      output.push({name:file.GetPath(), bytes});
      file.delete();
    }
    send({output}, output.map(f => f.bytes.buffer));
  } catch (e) {
    send({error: e?.message || 'Ошибка чтения модели в Assimp'});
  }
}

// Emscripten's old embind emits new Function() for constructor calls. Use an
// equivalent argument reader instead so the page needs no JS unsafe-eval.
function glue(source) {
  const invoker = source.indexOf('function craftInvokerFunction(');
  const suffix = source.indexOf('function __embind_register_class_constructor(',invoker);
  if (invoker < 0 || suffix < 0) throw Error('Несовместимая версия embind');
  source = source.slice(0,invoker) + String.raw`
    function craftInvokerFunction(name, types, owner, invoke, target) {
      return function(...args) {
        if (args.length !== types.length - 2) throwBindingError(name);
        const dtors = [], wired = [];
        let value;
        try {
          if (owner && types[1]) wired.push(types[1].toWireType(dtors,this));
          for (let i=0;i<args.length;i++) wired.push(types[i+2].toWireType(dtors,args[i]));
          value = invoke(target,...wired);
        } finally { runDestructors(dtors); }
        if (types[0].name !== 'void') return types[0].fromWireType(value);
      };
    }
  ` + source.slice(suffix);
  const start = source.indexOf('function craftEmvalAllocator(');
  const end = source.indexOf('var emval_newers=', start);
  if (start < 0 || end < 0) throw Error('Несовместимая версия assimpjs');
  return source.slice(0,start) + String.raw`
    function craftEmvalAllocator(n) {
      return (ctor, types, args) => {
        const values = [];
        for (let i = 0; i < n; i++) {
          const type = requireRegisteredType(HEAPU32[(types >> 2) + i], 'parameter ' + i);
          values.push(type.readValueFromPointer(args));
          args += type.argPackAdvance;
        }
        return Emval.toHandle(Reflect.construct(ctor, values));
      };
    }
  ` + source.slice(end);
}

async function convert(files) {
  const data = {files,limit};
  let url, worker;
  try {
    if (typeof __ASSIMP_JS__ === 'string') {
      data.wasm = __ASSIMP_WASM__;
      const code = [
        'self.fetch = self.XMLHttpRequest = undefined;\n',glue(__ASSIMP_JS__),
        '\nself.onmessage = e => (',job.toString(),')(assimpjs,e.data,self.postMessage.bind(self));'
      ];
      url = URL.createObjectURL(new Blob(code,{type:'text/javascript'}));
      worker = new Worker(url);
    } else {
      // Unbundled Node test runner uses the same WASM package, never a native importer.
      const id = 'node:worker_threads';
      const {Worker: Thread} = await import(id);
      const src = 'import {parentPort} from "node:worker_threads";import factory from ' +
        JSON.stringify(import.meta.resolve('assimpjs')) +
        ';parentPort.once("message", data=>(' + job.toString() + ')(factory,data,parentPort.postMessage.bind(parentPort)));';
      worker = new Thread(new URL('data:text/javascript,' + encodeURIComponent(src)));
    }
    return await new Promise((resolve,reject) => {
      const timer = setTimeout(()=>reject(Error('Assimp не завершил импорт за 30 секунд')),30000);
      const finish = ({output,error}) => {
        clearTimeout(timer);
        if (error) reject(Error(error));
        else resolve(output);
      };
      const fail = e => finish({error:e.message || 'Ошибка рабочего потока Assimp'});
      if (url) {
        worker.onmessage = e => finish(e.data);
        worker.onerror = worker.onmessageerror = fail;
      } else {
        worker.once('message',finish);
        worker.once('error',fail);
      }
      try { worker.postMessage(data, files.map(f=>f.bytes)); }
      catch (e) { fail(e); }
    });
  } finally {
    worker?.terminate();
    if (url) URL.revokeObjectURL(url);
  }
}

export async function convertModel(files) {
  const all = Array.from(files);
  if (all.length > 512 || all.reduce((n,f)=>n+f.size,0) > limit)
    throw Error('Выберите до 512 файлов общим размером до 192 МиБ');
  const models = all.filter(f=>extensions.some(ext=>f.name.toLowerCase().endsWith('.'+ext)));
  const main = models.find(f=>!/\.(xml|md5anim|md5camera|mot|vta)$/i.test(f.name)) || models[0];
  if (!main?.size) throw Error('Выберите непустой файл модели для Assimp');
  const ordered = [main,...all.filter(f=>f!==main && !texture.test(f.name))];
  const output = await convert(await Promise.all(ordered.map(async f=>({name:f.name,bytes:await f.arrayBuffer()}))));
  const root = output.find(f=>f.name==='result.gltf');
  if (!root) throw Error('Assimp не создал glTF');
  const json = JSON.parse(new TextDecoder().decode(root.bytes));
  if (!json.meshes?.length) throw Error('Файл не содержит геометрии модели');
  const result = [];
  for (const buffer of json.buffers || []) {
    const bin = output.find(f=>f.name===buffer.uri && f.name==='result.bin');
    if (!bin || bin.bytes.length < buffer.byteLength) throw Error('Assimp не создал локальный буфер glTF');
    result.push(new File([bin.bytes],bin.name,{type:'application/octet-stream'}));
  }
  for (const image of json.images || []) {
    const path = image.uri?.replaceAll('\\','/');
    if (!path || /^data:image\/(?:png|jpeg|webp);base64,/i.test(path)) continue;
    // Keep references local, including when a source material used an absolute path.
    const leaf = path.split(/[?#]/)[0].split('/').pop();
    image.uri = texture.test(leaf) ? encodeURIComponent(leaf) : 'missing-texture.png';
  }
  const name = main.name.replace(/\.[^.]+$/,'.gltf');
  return [new File([JSON.stringify(json)],name,{type:'model/gltf+json'}),...result,...all.filter(f=>texture.test(f.name))];
}
