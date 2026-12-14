import {ACP,launch} from '../bridge/acp.mjs'
import {resolve} from 'node:path'
import {mkdirSync} from 'node:fs'
const cwd=resolve('build/acp-work')
process.env.DSH_HOME=resolve('build/acp-home')
for(const path of [cwd,process.env.DSH_HOME]) mkdirSync(path,{recursive:true})
delete process.env.DEEPSEEK_API_KEY
const a=new ACP(launch(cwd))
try {
  const r=await a.init()
  console.log('ACP v1',r.agentInfo)
  const id=await a.open(cwd)
  console.log('session/new OK')
  const list=await a.request('session/list',{cwd})
  console.log('session/list OK',list.sessions.length)
  await a.close(id)
  console.log('session/close OK')
} finally {a.end()}
