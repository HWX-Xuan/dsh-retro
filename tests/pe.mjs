import {execFileSync} from 'node:child_process'
import {readFileSync} from 'node:fs'
import assert from 'node:assert/strict'
const files=['build/dsh-winxp.exe','build/test.exe','build/dsh.exe']
for (const f of files) {
  const data=readFileSync(f)
  const p=data.readUInt32LE(60)
  assert.equal(data.readUInt32LE(p),0x4550)
  assert.equal(data.readUInt16LE(p+4),0x14c)
  const opt=p+24
  assert.equal(data.readUInt16LE(opt),0x10b)
  assert.equal(data.readUInt32LE(opt+40),5)
  assert.equal(data.readUInt32LE(opt+48),5)
  const imports=execFileSync(process.env.OBJDUMP||'objdump',['-p',f],{encoding:'utf8'})
  const dlls=[...imports.matchAll(/DLL Name: (\S+)/gi)].map(m=>m[1].toLowerCase())
  assert.ok(dlls.length)
  const allowed=['user32.dll','shell32.dll','ole32.dll','crypt32.dll','gdi32.dll','comdlg32.dll','kernel32.dll','advapi32.dll','ws2_32.dll','msvcrt.dll']
  for(const name of dlls) assert.ok(allowed.includes(name),name)
  assert.doesNotMatch(imports,/\b(GetTickCount64|InitializeCriticalSectionEx|GetAddrInfoW|getaddrinfo|GetModuleHandleExW|GetFileSizeEx|SetDefaultDllDirectories|BCrypt\w+|GetSystemTimePreciseAsFileTime)\b/i)
  const disasm=execFileSync(process.env.OBJDUMP||'objdump',['-d',f],{encoding:'utf8',maxBuffer:8*1024*1024})
  assert.doesNotMatch(disasm,/\b(?:xmm|ymm|zmm)[0-9]+\b|[\t ](?:rdrand|rdseed|aesenc|pclmulqdq)[ \t]/)
  console.log(f,data.length,'bytes, i386 PE32, OS & subsystem 5.0, imported:',dlls.join(' '))
}
