import {fork,spawn,execFileSync} from 'node:child_process'
import {once} from 'node:events'
import {createServer as https} from 'node:https'
import {createServer as http} from 'node:http'
import {mkdirSync,readFileSync,copyFileSync,existsSync,mkdtempSync} from 'node:fs'
import {resolve} from 'node:path'
import assert from 'node:assert/strict'
import {setTimeout as delay} from 'node:timers/promises'
process.chdir('build')
const tmp=mkdtempSync('file-test-')
mkdirSync(tmp+'/skills/summary',{recursive:true})
copyFileSync('../skills/summary/SKILL.md',tmp+'/skills/summary/SKILL.md')
execFileSync(resolve('test.exe'),['--files'],{cwd:tmp,stdio:'inherit',env:{...process.env,DSH_TEST_MCP:resolve('../tests/mcp-mock.mjs')}})
if(!existsSync('pair/bridge.der')) execFileSync(process.execPath,['../bridge/pair.mjs','localhost'])
copyFileSync('pair/bridge.der','bridge.der')
async function client(mode) {
  const p=spawn(resolve('test.exe'),['--'+mode],{windowsHide:true,timeout:50000})
  let out=''
  p.stdout.setEncoding('utf8')
  p.stdout.on('data',d=>{out+=d;process.stdout.write(d)})
  const [code]=await once(p,'exit')
  assert.equal(code,0)
  if(mode==='agent'){
    assert.match(out,/https:\/\/example\.com\//)
    assert.doesNotMatch(out,/onetwo|initial|opaque/)
  }
  if(mode==='errors'){
    assert.match(out,/PASS error responses/)
    assert.doesNotMatch(out,/SECRET123|offline-test|pass@/)
    return
  }
  if(mode==='webfetch'){
    assert.match(out,/Fetched body/)
    return
  }
  if(mode!=='badca') assert.match(out,/测试成功/)
}
let step=0
function errorCase(model,req,res){
  req.on('error',()=>{});res.on('error',()=>{})
  if(model==='case-400-json'){
    res.writeHead(400,{'content-type':'application/json'})
    const b=JSON.stringify({error:{message:'bad field: tools',type:'invalid_request_error',param:'tools',code:'invalid_request',request_id:'req_abc123'}})
    res.write(b.slice(0,50));res.write(b.slice(50));res.end();return
  }
  if(model==='case-401-json'){
    const b=Buffer.from(JSON.stringify({error:{message:'invalid key',type:'authentication_error',code:'invalid_api_key'}}))
    res.writeHead(401,{'content-type':'application/json','x-request-id':'hdr-401-xyz','content-length':String(b.length)})
    res.end(b);return
  }
  if(model==='case-429-json'){
    const b=Buffer.from(JSON.stringify({error:{message:'rate limited',type:'rate_limit_error',code:'rate_limit',request_id:'req_429'}}))
    res.writeHead(429,{'content-type':'application/json','content-length':String(b.length)})
    res.end(b);return
  }
  if(model==='case-400-badjson'){
    const b=Buffer.from('{"error": broken')
    res.writeHead(400,{'content-type':'application/json','content-length':String(b.length)})
    res.end(b);return
  }
  if(model==='case-400-html'){
    const b=Buffer.from('<!DOCTYPE html><html><body><h1>400 Bad Request</h1></body></html>')
    res.writeHead(400,{'content-type':'text/html','content-length':String(b.length)})
    res.end(b);return
  }
  if(model==='case-400-huge'){
    const b=Buffer.from('begin '+'x'.repeat(200000))
    res.writeHead(400,{'content-type':'text/plain','content-length':String(b.length)})
    res.end(b);return
  }
  if(model==='case-400-redact'){
    const b=Buffer.from(JSON.stringify({error:{type:'auth_error',code:'echo',message:'Authorization: Bearer sk-live-SECRET1234567890 proxy=https://user:pass@example.com key=offline-test'}}))
    res.writeHead(400,{'content-type':'application/json','content-length':String(b.length)})
    res.end(b);return
  }
  if(model==='case-400-disconnect'){
    res.socket.end('HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\nContent-Length: 100\r\n\r\n')
    return
  }
  res.writeHead(500,{'content-type':'text/plain'});res.end('unknown error case')
}
const tls=https({cert:readFileSync('pair/server.pem'),key:readFileSync('pair/server.key')},async(req,res)=>{
  let data=''
  req.setEncoding('utf8')
  for await(const d of req) data+=d
  const body=JSON.parse(data)
  assert.equal(req.headers.authorization,'Bearer offline-test')
  if(req.url==='/v1/tools/fetch'){
    assert.equal(body.url,'https://example.com/page')
    res.writeHead(200,{'content-type':'application/json'})
    res.end(JSON.stringify({title:'Example Domain',content:'Fetched body'}))
    return
  }
  if(typeof body.model==='string'&&body.model.startsWith('case-')){errorCase(body.model,req,res);return}
  assert.equal(body.model,'deepseek-flash')
  assert.deepEqual(body.thinking,{type:'enabled'})
  assert.equal(body.reasoning_effort,'max')
  assert.ok(body.tools.some(t=>t.type==='deepseek_web_search'))
  assert.ok(body.tools.some(t=>t.type==='deepseek_read_url'))
  assert.ok(body.tools.some(t=>t.function?.name==='search_files'))
  assert.ok(!body.tools.some(t=>['search','open_page','find_in_page'].includes(t.function?.name)))
  assert.ok(body.tools.some(t=>t.function?.name==="edit_file"));assert.equal(body.messages.shift().role,"system")
  assert.equal(body.messages[0].content,'你好 XP')
  res.writeHead(200,{'content-type':'text/event-stream'})
  const send=delta=>res.write('data: '+JSON.stringify({choices:[{delta}]})+'\r\n\r\n')
  if(++step===1){
    send({reasoning_content:'initial'})
    res.write('data: '+JSON.stringify({choices:[{delta:{},server_tool_event:{type:'step_reasoning_done',step:0}}]})+'\n\n')
    send({reasoning_content:'one'})
    send({reasoning_content:'two'})
    send({server_tool_calls:[{index:0,reasoning_content:'initial',calls:[{type:'deepseek_read_url',signature:'opaque',status:'completed'}]}]})
    send({tool_calls:[{index:0,id:'id1',function:{name:'read_file',arguments:'{"na'}}]})
    send({tool_calls:[{index:0,function:{arguments:'me":"test.txt"}'}}]})
  } else {
    assert.equal(body.messages[1].server_tool_calls[0].calls[0].signature,'opaque')
    assert.equal(body.messages[1].reasoning_content,'onetwo')
    assert.equal(body.messages[1].tool_calls[0].function.arguments,'{"name":"test.txt"}')
    assert.equal(body.messages[2].content,'Denied by user.')
    if(step===3) assert.equal(body.messages[4].content,'第二轮')
    send({content:'测试'})
    send({content:'成功',annotations:[{type:'url_citation',url_citation:{url:'https://example.com/',title:'Source'}}]})
  }
  res.end('data: [DONE]\n\n')
})
tls.listen(3081,'127.0.0.1')
await once(tls,'listening')
try {
  await client('errors')
  await client('webfetch')
  await client('badca')
  await client('agent')
  assert.equal(step,3)
} finally {tls.close()}
if(!process.argv.includes('--real-acp')) process.exit()
let calls=0
const fake=http(async(req,res)=>{
  let body=''
  req.setEncoding('utf8')
  for await(const d of req) body+=d
  console.log('Local model',req.method,req.url)
  if(req.method!=='POST') {res.writeHead(404);res.end();return}
  const input=JSON.parse(body)
  const model=input.model
  calls++
  assert.ok(body.includes(calls===2?'第二轮':'你好 XP'))
  if(calls===2) assert.ok(body.includes('测试成功'))
  res.writeHead(200,{'content-type':'text/event-stream'})
  const send=(type,payload)=>res.write('event: '+type+'\ndata: '+JSON.stringify({type,...payload})+'\n\n')
  send('message_start',{message:{id:'msg_'+calls,type:'message',role:'assistant',model,content:[],stop_reason:null,stop_sequence:null,usage:{input_tokens:10,output_tokens:0}}})
  send('content_block_start',{index:0,content_block:{type:'text',text:''}})
  send('content_block_delta',{index:0,delta:{type:'text_delta',text:'测试成功'}})
  send('content_block_stop',{index:0})
  send('message_delta',{delta:{stop_reason:'end_turn',stop_sequence:null},usage:{output_tokens:4}})
  send('message_stop',{})
  res.end()
})
fake.listen(0,'127.0.0.1')
await once(fake,'listening')
mkdirSync('acp-work',{recursive:true})
mkdirSync('acp-home',{recursive:true})
const env={...process.env,DSH_HOME:resolve('acp-home'),DSH_BIND:'127.0.0.1',DSH_BRIDGE_TOKEN:'0123456789abcdef0123456789abcdef',
  DEEPSEEK_BASE_URL:'http://127.0.0.1:'+fake.address().port,DEEPSEEK_API_KEY:'local-test-only'}
const child=fork('../bridge/server.mjs',['acp-work'],{env})
try {
  const [ready]=await Promise.race([once(child,'message'),once(child,'exit'),delay(60000,null,{ref:false}).then(()=>[])])
  assert.equal(ready,'ready')
  await client('acp')
  assert.equal(calls,2)
  if(process.argv.includes('--gui')){
    const ui=spawn('pwsh',['-NoProfile','-File','../tests/window.ps1'],{stdio:'inherit',windowsHide:true})
    const [code]=await once(ui,'exit')
    assert.equal(code,0)
    assert.equal(calls,3)
  }
} finally {
  if(child.connected) child.send('stop')
  fake.close()
}
