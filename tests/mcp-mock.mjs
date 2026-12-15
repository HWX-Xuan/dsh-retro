import readline from 'node:readline'
const rl=readline.createInterface({input:process.stdin})
function reply(obj){process.stdout.write(JSON.stringify(obj)+'\n')}
rl.on('line',line=>{
  let m
  try{m=JSON.parse(line)}catch{return}
  if(m.id===undefined)return
  if(m.method==='initialize'){
    reply({jsonrpc:'2.0',id:m.id,result:{protocolVersion:'2024-11-05',capabilities:{tools:{}},serverInfo:{name:'mock',version:'1.0'}}})
  }else if(m.method==='tools/list'){
    reply({jsonrpc:'2.0',id:m.id,result:{tools:[{name:'echo',description:'Echo text',inputSchema:{type:'object',properties:{text:{type:'string'}},required:['text']}}]}})
  }else if(m.method==='tools/call'){
    const text=m.params&&m.params.arguments&&m.params.arguments.text
    reply({jsonrpc:'2.0',id:m.id,result:{content:[{type:'text',text:'mcp:'+(text||'')}]}})
  }else{
    reply({jsonrpc:'2.0',id:m.id,error:{code:-32601,message:'Method not found'}})
  }
})
