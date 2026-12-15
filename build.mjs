import fs from 'node:fs'
import {anchors} from './tools/anchors.mjs'
import {spawn,execFileSync as run} from 'node:child_process'
import {createHash} from 'node:crypto'
import {fileURLToPath} from 'node:url'
process.chdir(fileURLToPath(new URL('.',import.meta.url)))
const dir='build/bearssl-0.6', archive=dir+'.tar.gz', lib='build/tls.a'
fs.mkdirSync('build/obj',{recursive:true})
if (!fs.existsSync(archive)) {
  for (const base of ['https://bearssl.org/','https://distfiles.macports.org/bearssl/']) {
    try {
      run('curl',['-fSL','--max-filesize','1000000','--connect-timeout','10',base+'bearssl-0.6.tar.gz','-o',archive],{stdio:'inherit'})
      break
    } catch {}
  }
}
if(createHash('sha256').update(fs.readFileSync(archive)).digest('hex')!=='6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14') throw Error('Incorrect BearSSL archive')
if(!fs.existsSync(dir+'/inc/bearssl.h')) run('tar',['-xf',archive,'-C','build'])
const cc=process.env.CC||'gcc'
const flags=['-m32','-march=i586','-Os','-fno-ident','-fno-stack-protector','-D_WIN32_WINNT=0x0500','-DWINVER=0x0500','-DBR_RDRAND=0','-DBR_AES_X86NI=0','-DBR_SSE2=0','-DBR_USE_WIN32_TIME=1','-DBR_USE_WIN32_RAND=1','-I'+dir+'/inc','-I'+dir+'/src']
if(!fs.existsSync(lib)){
  const queue=fs.readdirSync(dir+'/src',{recursive:true}).filter(n=>n.endsWith('.c'))
  const objects=[]
  async function worker(){
    while(queue.length){
      const n=queue.pop(), obj='build/obj/'+objects.length+'.o'
      objects.push(obj)
      await new Promise((ok,bad)=>{
        const p=spawn(cc,[...flags,'-c',dir+'/src/'+n,'-o',obj],{stdio:'inherit',windowsHide:true})
        p.on('error',bad)
        p.on('exit',code=>code?bad(Error(n)):ok())
      })
    }
  }
  await Promise.all(Array.from({length:5},worker))
  fs.writeFileSync('build/objects.txt',objects.join('\n'))
  run(process.env.AR||'ar',['rcs',lib,'@build/objects.txt'])
}
if(process.argv.includes('--deps')) process.exit()
fs.writeFileSync('build/anchors.h',anchors())
for(const kind of ['desktop','test','cli']){
  const test=kind==='test',cli=kind==='cli'
  run(cc,[...flags,'-Ivendor/cjson','-Ibuild','-std=c99','-DNAN=__builtin_nan(\x22\x22)','-fno-math-errno','-D__NO_ISOCEXT','-DCJSON_NESTING_LIMIT=48','-Wall','-Wextra','-Wno-missing-field-initializers','-DUNICODE','-D_UNICODE','-D__USE_MINGW_ANSI_STDIO=0','-finput-charset=UTF-8','-fexec-charset=UTF-8',
    ...(test?['-DTEST','-mconsole']:cli?['-DCLI','-mconsole','-Wno-unused-function']:['-mwindows']),...(process.argv.includes('--capture')?['-DCAPTURE']:[]),'-nostdlib','-Wl,-e,_start,--major-os-version,5,--minor-os-version,0,--major-subsystem-version,5,--minor-subsystem-version,0,--no-insert-timestamp,--disable-auto-import',
    'src/main.c','vendor/cjson/cJSON.c',lib,'-lgdi32','-luser32','-lws2_32','-ladvapi32','-lcrypt32','-lshell32','-lole32','-lcomdlg32','-lkernel32','-lmsvcrt','-lgcc','-s','-o',test?'build/test.exe':cli?'build/dsh.exe':'build/dsh-winxp.exe'],{stdio:'inherit'})
}
