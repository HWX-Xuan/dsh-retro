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
execFileSync(resolve('test.exe'),['--files'],{cwd:tmp,stdio:'inherit'})
if(!existsSync('pair/bridge.der')) execFileSync(process.execPath,['../bridge/pair.mjs','localhost'])
copyFileSync('pair/bridge.der','bridge.der')
async function client(mode) {
  const p=spawn(resolve('test.exe'),['--'+mode],{windowsHide:true,timeout:50000})
  let out=''
  p.stdout.setEncoding('utf8')
  p.stdout.on('data',d=>{out+=d;process.stdout.write(d)})
  const [code]=await once(p,'exit')
  assert.equal(code,0)
  if(mode!=='badca') assert.match(out,/测试成功/)
}
let step=0
const tls=https({cert:readFileSync('pair/server.pem'),key:readFileSync('pair/server.key')},async(req,res)=>{
  let data=''
  req.setEncoding('utf8')
  for await(const d of req) data+=d
  const body=JSON.parse(data)
  assert.equal(req.headers.authorization,'Bearer offline-test')
  assert.equal(body.model,'deepseek-flash')
  assert.ok(body.tools.some(t=>t.function.name==="edit_file"));assert.equal(body.messages.shift().role,"system")
  assert.equal(body.messages[0].content,'你好 XP')
  res.writeHead(200,{'content-type':'text/event-stream'})
  const send=delta=>res.write('data: '+JSON.stringify({choices:[{delta}]})+'\r\n\r\n')
  if(++step===1){
    send({tool_calls:[{index:0,id:'id1',function:{name:'read_file',arguments:'{"na'}}]})
    send({tool_calls:[{index:0,function:{arguments:'me":"test.txt"}'}}]})
  } else {
    assert.equal(body.messages[1].tool_calls[0].function.arguments,'{"name":"test.txt"}')
    assert.equal(body.messages[2].content,'Denied by user.')
    if(step===3) assert.equal(body.messages[4].content,'第二轮')
    send({content:'测试'})
    send({content:'成功'})
  }
  res.end('data: [DONE]\n\n')
})
tls.listen(3081,'127.0.0.1')
await once(tls,'listening')
try {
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
