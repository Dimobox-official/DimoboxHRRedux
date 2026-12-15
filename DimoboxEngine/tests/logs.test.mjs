import {test} from 'node:test'
import assert from 'node:assert/strict'
import {spawnSync} from 'node:child_process'
import {mkdtempSync,writeFileSync,utimesSync,rmSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {fileURLToPath} from 'node:url'
import {report} from '../logs.mjs'

const data = (...rows) => [{record:'map',map:'Demo',entities:rows.length,scripts_ok:true,unknown_calls:0},
  ...rows.map((r,id)=>({record:'entity',id,...r}))].map(row=>JSON.stringify(row)).join('\r\n')
const gate = {name:'Gate_A',position:[1,-2,3],matrix:[0,2,0,0,-3,0,0,0,0,0,4,0,1,-2,3,1],
  parent:{id:1,name:'Main'},actions:[{event:'Open',target:{id:2,name:'Door'},func:'Start()',delay:.5}]}
test('ID zero, scaled column-major Z rotation, parent and action',()=>{
  const text=data(gate,{name:'Else'})
  for (const q of ['#0','id 0','0','GATE_a']) {
    const r=report(text,q)
    for (const part of ['#0 Gate_A','[1, -2, 3]','90°/0°/0°','#1 Main','Open → #2 Door Start() +0.5с']) assert.ok(r.includes(part),r)
    assert.ok(!r.includes('Else'))
  }
})
test('checks are conditional, unknowns preserved, warning for incomplete logs',()=>{
  const text=data(gate,{name:'test',support_hint:'possibly_airborne',has_collider:null},
    {name:'box',hidden:true,has_collider:true},{name:'ref',controls:[{path:'missing',target:null}]},
    {name:'door',expected_mesh:true,has_model:false})
  const out=report(text,'проблемы')
  assert.match(out,/из 4 /); assert.match(out,/коллизия \?/); assert.doesNotMatch(out,/Gate_A/)
  for (const [q,s] of [['воздух','test'],['модель','door'],['коллизия','box'],['связи','ref']])
    assert.ok(report(text,q).includes(s))
  assert.match(report(text+'\n{'),/Пропущено строк 1/)
  assert.match(report(text.split('\n')[0]),/Неполный/)
})
test('ID report includes reverse events and state',()=>{
  const r=report(data(gate,{}, {name:'Door',kind:'button',locked:true}),'#2')
  assert.match(r,/Входящих связей 1/)
  assert.match(r,/#0 Gate_A · Open → Start/)
  assert.match(r,/заблокирована да/)
})
test('bounded output preserves entire cards',()=>{
  const huge=Array.from({length:50},()=>({...gate,name:'x'.repeat(5000),actions:Array(50).fill(gate.actions[0])}))
  assert.ok(report(data(...huge),'',1000).length<5000)
  assert.match(report(data(gate,gate),'',1),/Показано 1 из 2/)
})
test('CLI reads newest snapshot and handles explicit files',t=>{
  const dir=mkdtempSync(join(tmpdir(),'scene-test-'))
  t.after(()=>rmSync(dir,{recursive:true,force:true}))
  const old=join(dir,'scene_old.jsonl')
  writeFileSync(old,data({name:'Old'})); utimesSync(old,1,1)
  writeFileSync(join(dir,'scene_new.jsonl'),data(gate))
  const cli=fileURLToPath(new URL('../logs.mjs',import.meta.url))
  for (const [file,expected] of [[dir,/Gate_A/],[old,/Old/]]) {
    const result=spawnSync(process.execPath,[cli,file,'#0'],{encoding:'utf8'})
    assert.equal(result.status,0,result.stderr)
    assert.match(result.stdout,expected)
  }
})
