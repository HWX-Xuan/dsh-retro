import {execFileSync} from 'node:child_process'
import {existsSync,mkdirSync,writeFileSync,unlinkSync} from 'node:fs'
const name=process.argv[2]||'localhost'
if(!/^[a-zA-Z0-9][a-zA-Z0-9.-]{0,238}$/.test(name)) throw Error('Provide a host name or IPv4 address')
const git='C:\\Program Files\\Git\\usr\\bin\\openssl.exe'
const openssl=process.env.OPENSSL||(existsSync(git)?git:'openssl')
const run=(...args)=>execFileSync(openssl,args,{cwd:'pair',windowsHide:true,stdio:['ignore','ignore','pipe']})
mkdirSync('pair',{mode:0o700})
writeFileSync('pair/extensions.cnf','basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:'+name+(/^[\d.]+$/.test(name)?',IP:'+name:'')+'\n')
    run('req','-new','-x509','-newkey','rsa:2048','-nodes','-sha256','-days','730','-subj','/CN=dsh-retro local CA','-addext','basicConstraints=critical,CA:TRUE','-addext','keyUsage=critical,keyCertSign','-keyout','ca.key','-out','ca.pem')
try {
  run('req','-new','-newkey','rsa:2048','-nodes','-subj','/CN='+name,'-keyout','server.key','-out','server.csr')
  run('x509','-req','-sha256','-days','365','-in','server.csr','-CA','ca.pem','-CAkey','ca.key','-CAcreateserial','-extfile','extensions.cnf','-out','server.pem')
  run('x509','-in','ca.pem','-outform','DER','-out','bridge.der')
} finally { unlinkSync('pair/ca.key') }
console.log('Copy only pair/bridge.der to the client. Connect to '+name+'.')
