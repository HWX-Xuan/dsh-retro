import {createServer} from 'node:https'
import {readFileSync,realpathSync} from 'node:fs'
import {randomBytes,timingSafeEqual} from 'node:crypto'
import {resolve} from 'node:path'
import {ACP,launch} from './acp.mjs'

const cwd=realpathSync(process.argv[2] || 'workspace')
const addr=process.env.DSH_BIND||'127.0.0.1'
const secret=process.env.DSH_BRIDGE_TOKEN||randomBytes(20).toString('hex')
if(!/^[A-Za-z0-9_-]{24,128}$/.test(secret)) throw Error('Use a 24-128 character bridge token')
const expected=Buffer.from('Bearer '+secret)
const pem=name=>readFileSync(resolve('pair',name))
const tls={key:pem('server.key'),cert:pem('server.pem'),minVersion:'TLSv1.2'}
const acp=new ACP(launch(cwd))
let current, busy=false
const server=createServer(tls,async(req,res)=>{
  function fail(code){res.writeHead(code);res.end()}
  const auth=Buffer.from(req.headers.authorization||'')
  if(auth.length!==expected.length||!timingSafeEqual(auth,expected)) return fail(401)
  if(req.method!=='POST'||req.url!=='/chat/completions') return fail(404)
  if(busy) return fail(409)
  busy=true
  let keepalive
  try {
    const bytes=[]
    let size=0
    for await(const chunk of req) {
      if((size+=chunk.length)>1048576) return fail(413)
      bytes.push(chunk)
    }
    let input
    try {input=JSON.parse(Buffer.concat(bytes).toString())} catch {return fail(400)}
    const text=input?.messages?.at?.(-1)?.content, sid=input?.session
    if(typeof text!=='string'||!text.trim()||typeof sid!=='string'||!/^[a-f0-9]{32}$/.test(sid)) return fail(400)
    res.writeHead(200,{'Content-Type':'text/event-stream','Cache-Control':'no-store'})
    res.flushHeaders()
    keepalive=setInterval(()=>res.write(': heartbeat\n\n'),15000)
    const event=obj=>res.write('data: '+JSON.stringify(obj)+'\n\n')
    const output=content=>event({choices:[{delta:{content}}]})
    if(current?.sid!==sid){
      if(current) await acp.close(current.id)
      current=undefined
      current={sid,id:await acp.open(cwd)}
      event({notice:'已创建主机会话'})
    }
    const sessionId=current.id
    if(res.destroyed) return
    let any=false
    res.once('close',()=>{if(!res.writableEnded) acp.cancel(sessionId)})
    acp.onUpdate=({sessionId:id,update:u})=>{
      if(id!==sessionId) return
      if(u.sessionUpdate==='agent_message_chunk'&&u.content?.type==='text'){
        output(u.content.text);any=true
      } else if(u.sessionUpdate==='tool_call'||u.sessionUpdate==='tool_call_update'){
        event({notice:[u.title||u.toolCallId,u.status].filter(Boolean).join(' · ')})
      }
    }
    acp.onDenied=()=>event({notice:'主机拒绝了需要授权的工具请求'})
    const result=await acp.request('session/prompt',{sessionId,prompt:[{type:'text',text}]},600000)
    if(!any) output('[ACP: '+result.stopReason+']')
    res.end('data: [DONE]\n\n')
  } catch(e) {
    console.error('DSH request failed:',e.message)
    if(current) acp.cancel(current.id)
    if(!res.headersSent) return fail(502)
    res.end('data: {"error":{"message":"ACP 请求失败，请检查主机日志。"}}\n\n')
  } finally {
    clearInterval(keepalive)
    acp.onUpdate=acp.onDenied=null
    busy=false
  }
})
async function shutdown(){
  if(process.connected) process.disconnect()
  server.close()
  server.closeAllConnections()
  if(current) await acp.close(current.id).catch(()=>{})
  acp.end()
}
process.once('SIGINT',shutdown)
process.once('SIGTERM',shutdown)
process.on('message',m=>{if(m==='stop') shutdown()})
server.once('error',e=>{acp.end();console.error(e.message);process.exitCode=1})
try {
  await acp.init()
  server.listen(3081,addr,()=>{
    console.log('ACP ready on '+addr+':3081 • '+cwd)
    if(!process.env.DSH_BRIDGE_TOKEN) console.log('One-run bridge token: '+secret)
    process.send?.('ready')
  })
} catch(e){acp.end();throw e}
