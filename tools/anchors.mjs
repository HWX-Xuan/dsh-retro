import {X509Certificate} from 'node:crypto'
import {rootCertificates} from 'node:tls'
// Only emit the public key and subject DN needed by BearSSL, from Node's bundled roots.
function subject(raw){
  function field(i){
    const len=raw[i+1], count=len>127?len-128:0
    const data=i+2+count, end=data+(count?raw.readUIntBE(i+2,count):len)
    return {data,end}
  }
  let cursor=field(field(0).data).data
  if(raw[cursor]===160)cursor=field(cursor).end
  for(let i=0;i<4;i++)cursor=field(cursor).end
  return raw.subarray(cursor,field(cursor).end)
}
export function anchors(){
  const defs=[],entries=[]
  function data(bytes){
    const id='ta'+defs.length
    defs.push('static unsigned char '+id+'[]={'+[...bytes].join(',')+'};')
    return id+',sizeof '+id
  }
  for(const pem of rootCertificates){
    const c=new X509Certificate(pem),k=c.publicKey.export({format:'jwk'})
    if(!c.ca||!['RSA','EC'].includes(k.kty))continue
    let key
    if(k.kty==='RSA')key='{BR_KEYTYPE_RSA,{.rsa={'+data(Buffer.from(k.n,'base64url'))+','+data(Buffer.from(k.e,'base64url'))+'}}}'
    else {
      const curve={'P-256':23,'P-384':24,'P-521':25}[k.crv]
      if(!curve)continue
      key='{BR_KEYTYPE_EC,{.ec={'+curve+','+data(Buffer.concat([Buffer.of(4),Buffer.from(k.x,'base64url'),Buffer.from(k.y,'base64url')]))+'}}}'
    }
    entries.push('{{'+data(subject(c.raw))+'},BR_X509_TA_CA,'+key+'}')
  }
  return defs.join('\n')+'\nstatic const br_x509_trust_anchor web_roots[]={\n'+entries.join(',\n')+'\n};\n'
}
