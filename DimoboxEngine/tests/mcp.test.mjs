import test from 'node:test';
import assert from 'node:assert/strict';
import {copyFile, mkdir, mkdtemp, readFile, readdir, rm, writeFile} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {spawnSync} from 'node:child_process';

const request = (id,method,params) => ({jsonrpc:'2.0',id,method,params});
const call = (id,name,args={}) => request(id,'tools/call',{name,arguments:args});
async function setup(t) {
  const cwd=await mkdtemp(join(tmpdir(),'dimobox-mcp-'));
  t.after(()=>rm(cwd,{recursive:true,force:true}));
  await copyFile(new URL('../mcp.mjs',import.meta.url),join(cwd,'mcp.mjs'));
  const bridge=join(cwd,'.bridge');
  await mkdir(bridge);
  const run = (...messages) => {
    const input=messages.map(m=>JSON.stringify(m)).join('\n')+'\n';
    const result=spawnSync(process.execPath,['mcp.mjs'],{cwd,input,encoding:'utf8',timeout:5000,windowsHide:true});
    assert.equal(result.status,0,result.stderr);
    return result.stdout.trim().split('\n').map(line=>JSON.parse(line));
  };
  return {run,bridge,path:name=>join(bridge,name)};
}

test('MCP stdio handshake, notification silence and bounded tools',async t=>{
  const {run}=await setup(t);
  const [hello,ping,list,absent,unknown]=run(
    request(0,'initialize',{protocolVersion:'2025-06-18'}),
    request(undefined,'notifications/initialized'), request(1,'ping'),request(2,'tools/list'),
    call(3,'scene_view'),call(4,'../../not-a-tool'));
  assert.equal(hello.result.protocolVersion,'2025-06-18');
  assert.equal(ping.id,1);
  assert.deepEqual(list.result.tools.map(tool=>tool.name),['scene_read','scene_view','scene_propose']);
  assert.equal(absent.result.isError,true);
  assert.equal(unknown.error.code,-32602);
});

test('scene context and JPEG reads, proposal revision and immutable context',async t=>{
  const {run,bridge,path}=await setup(t);
  const scene={name:'Зал',objects:[{id:'p',type:'spawn',x:0,y:0,z:0}]};
  const ctx={revision:'r2',scene,issues:['Нет выхода']};
  const proposal={revision:'r2',summary:'Добавить выход',scene:{...scene,
    objects:[...scene.objects,{id:'exit1',type:'exit',x:1,y:0,z:2}]}};
  const jpg=Buffer.from([255,216,255,217]);
  await writeFile(path('view.jpg'),jpg);
  await writeFile(path('context.json'),JSON.stringify(ctx));
  const [read,view,ok,stale,duplicate,extra]=run(
    call(1,'scene_read'),call(2,'scene_view'),call(3,'scene_propose',proposal),
    call(4,'scene_propose',{...proposal,revision:'r1'}),
    call(5,'scene_propose',{...proposal,scene:{...scene,objects:[...scene.objects,...scene.objects]}}),
    call(6,'scene_propose',{...proposal,path:'../other.json'}));
  assert.deepEqual(JSON.parse(read.result.content[0].text),ctx);
  assert.deepEqual(view.result.content[0],{type:'image',mimeType:'image/jpeg',data:jpg.toString('base64')});
  assert.equal(ok.result.isError,false);
  for (const result of [stale,duplicate,extra]) assert.equal(result.result.isError,true);
  assert.deepEqual(JSON.parse(await readFile(path('proposal.json'),'utf8')),proposal);
  assert.deepEqual(JSON.parse(await readFile(path('context.json'),'utf8')),ctx);
  assert.deepEqual((await readdir(bridge)).sort(),['context.json','proposal.json','view.jpg']);
});
