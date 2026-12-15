import test from 'node:test';
import assert from 'node:assert/strict';
import {ask,providers} from '../provider.mjs';

const scene = {name:'Город',objects:[{id:'door',type:'model',asset:'door.glb',clip:0}]};
const input = {provider:'openai',key:'mock-secret',prompt:'Добавь выход',context:{revision:'a',scene,analysis:{blocked:true}}};
const output = {summary:'Выход добавлен',scene};
const image = 'data:image/jpeg;base64,/9j/2Q==';
const reply = content => Response.json({choices:[{message:{content}}]});

test('all chat presets send scene data only to the selected endpoint',async () => {
  for (const provider of ['openai','gemini','deepseek','grok','qwen','kimi','ollama']) {
    const key = provider === 'ollama' ? '' : input.key;
    const result = await ask({...input,provider,key},async (url,options)=>{
      assert.equal(url,providers[provider].url);
      assert.equal(options.method,'POST');
      assert.equal(options.redirect,'error');
      assert.ok(options.signal instanceof AbortSignal);
      assert.equal(options.headers.Authorization,key ? 'Bearer '+key : undefined);
      assert.ok(!options.body.includes(input.key));
      const {model,messages} = JSON.parse(options.body);
      assert.equal(model,providers[provider].model);
      assert.equal(messages[0].role,'system');
      assert.deepEqual(JSON.parse(messages[1].content),{prompt:input.prompt,context:input.context});
      return reply(JSON.stringify(output));
    });
    assert.deepEqual(result,output);
  }
});

test('Claude vision sends JPEG bytes and parses text blocks',async () => {
  const result = await ask({...input,provider:'anthropic',image},async (_,options)=>{
    assert.equal(options.headers['x-api-key'],input.key);
    assert.ok(!options.headers.Authorization);
    const body = JSON.parse(options.body);
    assert.ok(body.system && body.max_tokens);
    assert.equal(body.messages[0].content[0].source.data,image.split(',')[1]);
    return Response.json({content:[{type:'text',text:'```json\n'+JSON.stringify(output)+'\n```'}]});
  });
  assert.deepEqual(result,output);
});

test('custom URL, custom model and OpenAI vision format',async () => {
  const url = 'http://[::1]:9050/v1/chat/completions';
  const result = await ask({...input,provider:'custom',url,model:'example',image},async (target,options)=>{
    assert.equal(target,url);
    const {model,messages} = JSON.parse(options.body);
    assert.equal(model,'example');
    assert.equal(messages[1].content[0].image_url.url,image);
    return reply(JSON.stringify(output));
  });
  assert.deepEqual(result,output);
});

test('unsafe destinations and remote image URLs never reach fetch',async () => {
  let calls = 0;
  for (const patch of [{url:'http://localhost.example.net'},{url:'file:///c:/data'},{url:'https://me:password@example.org'},
    {provider:'__proto__'},{image:'https://example.org/a.jpg'},{provider:'custom',url:''}])
    await assert.rejects(ask({...input,...patch},async ()=>{calls++;}));
  assert.equal(calls,0);
});

test('HTTP, transport and parse errors cannot echo keys or arbitrary provider messages',async () => {
  for (const mock of [async ()=>{throw Error(input.key)}, async ()=>new Response(input.key,{status:401}),
    async ()=>Response.redirect('https://example.org'), async ()=>reply(input.key), async ()=>reply('{"scene":{}}')])
    await assert.rejects(ask(input,mock),e=>!e.message.includes(input.key));
});
