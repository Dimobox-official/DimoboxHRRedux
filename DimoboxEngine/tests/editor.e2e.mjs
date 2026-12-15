// Run separately with node tests/editor.e2e.mjs. Uses a throwaway browser profile.
import {chromium} from 'playwright-core'
import {spawn} from 'node:child_process'
import {once} from 'node:events'
import {mkdir,readFile,writeFile} from 'node:fs/promises'
import {resolve} from 'node:path'
import {fileURLToPath,pathToFileURL} from 'node:url'
import assert from 'node:assert/strict'
process.chdir(fileURLToPath(new URL('../',import.meta.url)))
const base='http://127.0.0.1:48971'
const folder=resolve('test-output')
await mkdir(folder,{recursive:true})
const server=spawn(process.execPath,['studio.mjs'],{windowsHide:true})
server.stderr.pipe(process.stderr)
let browser
try{
 await Promise.race([once(server.stdout,'data'),once(server,'exit').then(()=>{throw Error('Закройте Studio перед проверкой')})])
 browser=await chromium.launch({channel:'msedge',headless:true,args:['--enable-unsafe-swiftshader']})
 const page=await browser.newPage({viewport:{width:1440,height:890}})
 page.setDefaultTimeout(13000)
 const errors=[]
 page.on('pageerror',e=>{errors.push(e.message);console.error(String(e))})
 page.on('console',m=>{if(m.type()==='error')console.error(m.text().slice(0,320))})
 await page.goto(base)
 const click=s=>page.locator(s).click(),input=(s,t)=>page.locator(s).fill(t)
 await page.locator('#list button').first().waitFor()
 await page.waitForTimeout(1000)
 await page.screenshot({path:folder+'/editor.png'})
 console.log('ready',await page.locator('#status').textContent())
 const n=await page.locator('#list button').count()
 await click('#palette button:first-child')
 assert.equal(await page.locator('#list button').count(),n+1)
 await click('#undo')
 assert.equal(await page.locator('#list button').count(),n)
 await click('[data-mode=ai]')
 assert.equal(await page.locator('#provider option').count(),10)
 await click('#ask');await click('#accept')
 assert.equal(await page.locator('#name').inputValue(),'Ледяная станция')
 await click('#mcpImage');await click('#mcp')
 await page.waitForTimeout(1100)
 const ctx=JSON.parse(await readFile('.bridge/context.json','utf8'))
 assert.ok(ctx.analysis.routes.every(r=>r.reachable))
 assert.ok((await readFile('.bridge/view.jpg')).length>400)
 await writeFile('.bridge/proposal.json',JSON.stringify({revision:ctx.revision,summary:'MCP demo',scene:{...ctx.scene,name:'MCP demo'}}))
 await page.locator('#accept').waitFor()
 await click('#accept');await click('#mcp')
 await click('[data-mode=editor]')
 assert.equal(await page.locator('#name').inputValue(),'MCP demo')
 for(const [id,file] of [['legacy','map.dimo8'],['export','play.html']]){
  const download=page.waitForEvent('download')
  await click('#'+id);await (await download).saveAs(folder+'/'+file)
 }
 await click('#play');await page.locator('#hud').waitFor()
 await page.keyboard.down('w');await page.waitForTimeout(450);await page.keyboard.up('w')
 await page.screenshot({path:folder+'/run.png'})
 await click('#back')
 await page.locator('#assetfile').setInputFiles({name:'mesh.obj',mimeType:'text/plain',buffer:Buffer.from('v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n')})
 await page.locator('#props select').waitFor()
 const dl=page.waitForEvent('download')
 await click('#save');await (await dl).saveAs(folder+'/map.dimo')
 await click('#new');await page.locator('#loadfile').setInputFiles(folder+'/map.dimo')
 await page.locator('#props input').first().waitFor()
 await page.getByText('mesh.obj',{exact:false}).first().waitFor()
 await page.locator('#list button').filter({hasText:'mesh.obj'}).first().click()
 const model=page.waitForEvent('download')
 await page.getByText('Сохранить .dimoboxmodel').click()
 await (await model).saveAs(folder+'/mesh.dimoboxmodel')
 await click('#new')
 await page.locator('#assetfile').setInputFiles(folder+'/mesh.dimoboxmodel')
 await page.locator('#list button').filter({hasText:'mesh.obj'}).first().waitFor()
 await page.locator('#assetfile').setInputFiles({name:'solid.off',mimeType:'text/plain',buffer:Buffer.from('OFF\n3 1 0\n0 0 0\n1 0 0\n0 1 0\n3 0 1 2\n')})
 await page.locator('#list button').filter({hasText:/\.gltf/i}).first().waitFor()
 console.log('models: OBJ, .dimoboxmodel and OFF passed')
 const {existsSync}=await import('node:fs')
 if(existsSync('Examples/Pico.dimoboxmodel')){
  await page.locator('#assetfile').setInputFiles(resolve('Examples/Pico.dimoboxmodel'))
  await page.locator('#list button').filter({hasText:/Пико/i}).first().waitFor()
  await page.waitForTimeout(650)
  await page.screenshot({path:folder+'/pico.png'})
 }
 if(existsSync('Benchmarks/index.html')){
  const tab=page.waitForEvent('popup')
  await click('#bench')
  const gallery=await tab
  await gallery.waitForLoadState()
  assert.equal(await gallery.locator('article').count(),5)
  assert.ok(await gallery.locator('article img').evaluateAll(imgs=>imgs.every(i=>i.naturalWidth>0)))
  await gallery.screenshot({path:folder+'/gallery.png',fullPage:true})
  await gallery.locator('article').nth(1).locator('a.pic').click()
  await gallery.locator('body[data-ready="1"]').waitFor({state:'attached'})
  await gallery.close()
 }
 await page.goto(pathToFileURL(folder+'/play.html').href)
 await page.locator('#hud').waitFor()
 console.log('export',await page.locator('#mission').textContent())
 assert.deepEqual(errors,[])
} finally{await browser?.close();server.kill()}
