import {spawn} from 'node:child_process'
import {createInterface} from 'node:readline'
import {existsSync} from 'node:fs'
import {join} from 'node:path'

// No user prompts, workspace paths or tokens are interpolated into a shell command.
export function launch(cwd) {
  let exe=process.env.DSH_BIN || 'dsh', args=['--profile','acp']
  const env={...process.env}
  delete env.DSH_BRIDGE_TOKEN
  const desktop=join(env.LOCALAPPDATA||'', 'Programs','DeepSeek Harness')
  if(!process.env.DSH_BIN && process.platform==='win32' && existsSync(join(desktop,'DeepSeek Harness.exe'))) {
    exe=join(desktop,'DeepSeek Harness.exe')
    env.ELECTRON_RUN_AS_NODE='1'
    args.unshift('--expose-internals',join(desktop,'resources','app.asar','dsh','node_modules','@deepseek-ai','dsh-desktop-host','lib','cli.js'))
  } else if(/\.[cm]?js$/i.test(exe)) {
    args.unshift(exe)
    exe=process.execPath
  }
  return spawn(exe,args,{env,cwd,stdio:['pipe','pipe','inherit'],windowsHide:true})
}

export class ACP {
  pending=new Map()
  seq=0
  constructor(child) {
    this.child=child
    const fail=err=>{
      this.closed=true
      for(const p of this.pending.values()) p.reject(err)
      this.pending.clear()
    }
    child.on('error',fail)
    child.stdin.on('error',fail)
    child.on('exit',code=>fail(Error('DSH exited '+code)))
    createInterface({input:child.stdout}).on('line',line=>{
      let m
      try {m=JSON.parse(line)} catch {return}
      if(m.method==='session/update') this.onUpdate?.(m.params)
      else if(m.method==='session/request_permission') {
        // A remote controller never grants host permissions silently.
        const option=m.params.options.find(x=>x.kind==='reject_once')
        const outcome=option?{outcome:'selected',optionId:option.optionId}:{outcome:'cancelled'}
        this.send({id:m.id,result:{outcome}})
        this.onDenied?.(m.params)
      } else if(m.method&&m.id!=null) {
        this.send({id:m.id,error:{code:-32601,message:'Method not supported'}})
      } else if(this.pending.has(m.id)) {
        const p=this.pending.get(m.id)
        this.pending.delete(m.id)
        if(m.error) p.reject(Error(m.error.message))
        else p.resolve(m.result)
      }
    })
  }
  send(m) {
    if(!this.closed) this.child.stdin.write(JSON.stringify({jsonrpc:'2.0',...m})+'\n')
  }
  request(method,params,timeout=60000) {
    if(this.closed) return Promise.reject(Error('DSH unavailable'))
    const id=++this.seq
    let timer
    return new Promise((resolve,reject)=>{
      timer=setTimeout(()=>reject(Error('Timeout: '+method)),timeout)
      this.pending.set(id,{resolve,reject})
      this.send({id,method,params})
    }).finally(()=>{clearTimeout(timer);this.pending.delete(id)})
  }
  async init() {
    const r=await this.request('initialize',{protocolVersion:1,clientCapabilities:{},clientInfo:{name:'dsh-winxp',version:'0.1.0'}})
    if(r.protocolVersion!==1) throw Error('Expected ACP v1')
    return r
  }
  async open(cwd) {
    const {sessionId}=await this.request('session/new',{cwd,mcpServers:[]})
    if(!sessionId) throw Error('Missing sessionId')
    return sessionId
  }
  cancel(sessionId){this.send({method:'session/cancel',params:{sessionId}})}
  close(sessionId){return this.request('session/close',{sessionId})}
  end(){
    this.child.stdin.end()
    setTimeout(()=>{if(!this.closed)this.child.kill()},6000).unref()
  }
}
