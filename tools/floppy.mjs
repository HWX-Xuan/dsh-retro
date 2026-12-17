import {readFileSync,writeFileSync,mkdirSync} from 'node:fs'
// Standard 1.44 MB FAT12 data disk. No boot code, OS or third-party runtime.
const disk=Buffer.alloc(2880*512)
const put16=(p,v)=>disk.writeUInt16LE(v,p)
disk.set([0xeb,0x3c,0x90])
disk.write('MSDOS5.0',3)
put16(11,512);disk[13]=1;put16(14,1);disk[16]=2
put16(17,224);put16(19,2880);disk[21]=0xf0
put16(22,9);put16(24,18);put16(26,2)
disk[38]=0x29;disk.writeUInt32LE(0x50485344,39)
disk.write('DSH RETRO  ',43)
disk.set([0xcd,0x18],62);put16(510,0xaa55)
disk.set([0xf0,0xff,0xff],512)
let cluster=2,entry=19*512
function file(name,data) {
  if(name.length!==11)throw Error(name)
  const bytes=Buffer.isBuffer(data)?data:Buffer.from(data.replace(/\r?\n/g,'\r\n'))
  const n=Math.ceil(bytes.length/512)
  if(cluster+n>2849)throw Error('Floppy full')
  disk.write(name,entry)
  disk[entry+11]=0x20
  put16(entry+24,0x5d8e)
  put16(entry+26,cluster)
  disk.writeUInt32LE(bytes.length,entry+28)
  entry+=32
  disk.set(bytes,(31+cluster)*512)
  for(let i=0;i<n;i++,cluster++){
    const offset=512+Math.floor(1.5*cluster)
    const v=i+1===n?0xfff:cluster+1
    const word=disk.readUInt16LE(offset)
    put16(offset,cluster%2?(word&15)|(v<<4):(word&0xf000)|v)
  }
}
file('DSHRETROEXE',readFileSync('build/dsh-retro.exe'))
file('DSH     EXE',readFileSync('build/dsh.exe'))
file('TEST    EXE',readFileSync('build/test.exe'))
file('LICENSE TXT',['LICENSE','vendor/BearSSL-LICENSE.txt','vendor/cjson/LICENSE'].map(p=>readFileSync(p,'utf8')).join('\n\n'))
file('SUMMARY MD ',readFileSync('skills/summary/SKILL.md'))
file('CHECK   BAT','@echo off\nsetlocal\nset "lab=%TEMP%\\DSH-%RANDOM%-%RANDOM%"\nif exist "%lab%" goto end\nmkdir "%lab%\\skills\\summary"\ncopy "%~dp0DSHRETRO.EXE" "%lab%"\ncopy "%~dp0TEST.EXE" "%lab%"\ncopy "%~dp0SUMMARY.MD" "%lab%\\skills\\summary\\SKILL.md"\ncd /d "%lab%"\nTEST.EXE --files > "%~dp0RESULT.TXT" 2>&1\necho EXIT %errorlevel% >> "%~dp0RESULT.TXT"\ntype "%~dp0RESULT.TXT"\nstart "" DSHRETRO.EXE\n:end\n')
file('README  TXT','dsh-retro 0.4.0. Data disk only. Copy to a writable local folder.\nRun TEST.EXE (offline) or TEST.EXE --probe (HTTPS, fake key, expect 401).\nRun DSHRETRO.EXE for the desktop UI. Ctrl+Enter sends a message.\nOptional skill: copy SUMMARY.MD to skills\\summary\\SKILL.md.\n')
file('COPYDSH BAT','@echo off\nsetlocal\nif exist "%TEMP%\\dsh-retro\\DSHRETRO.EXE" goto exists\nmkdir "%TEMP%\\dsh-retro\\skills\\summary"\ncopy /-Y "%~dp0DSHRETRO.EXE" "%TEMP%\\dsh-retro\\"\ncopy /-Y "%~dp0TEST.EXE" "%TEMP%\\dsh-retro\\"\ncopy /-Y "%~dp0LICENSE.TXT" "%TEMP%\\dsh-retro\\"\ncopy /-Y "%~dp0SUMMARY.MD" "%TEMP%\\dsh-retro\\skills\\summary\\SKILL.md"\ncd /d "%TEMP%\\dsh-retro"\nTEST.EXE\nif errorlevel 1 goto done\nstart "" DSHRETRO.EXE\ngoto done\n:exists\necho Already copied to %TEMP%\\dsh-retro\n:done\npause\n')
disk.copy(disk,10*512,512,10*512)
mkdirSync('dist',{recursive:true})
writeFileSync('dist/dsh-retro.flp',disk)
