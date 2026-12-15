/* Image input helpers for DeepSeek vision. Pure C, no runtime dependencies. */
#define MAX_IMAGES 4
#define MAX_IMAGE_RAW (8u*1024u*1024u)
#define MAX_IMAGE_DATA (16u*1024u*1024u)
#define MAX_REQUEST_BYTES (24u*1024u*1024u)
static int image_mime(const unsigned char *d,size_t n,char *mime,size_t cap) {
    const char *m=NULL;
    if(n>=3&&d[0]==0xff&&d[1]==0xd8&&d[2]==0xff)m="image/jpeg";
    else if(n>=8&&d[0]==0x89&&d[1]==0x50&&d[2]==0x4e&&d[3]==0x47&&d[4]==0x0d&&d[5]==0x0a&&d[6]==0x1a&&d[7]==0x0a)m="image/png";
    else if(n>=6&&!memcmp(d,"GIF87a",6))m="image/gif";
    else if(n>=6&&!memcmp(d,"GIF89a",6))m="image/gif";
    else if(n>=12&&!memcmp(d,"RIFF",4)&&!memcmp(d+8,"WEBP",4))m="image/webp";
    if(!m)return 0;
    if(strlen(m)+1>cap)return 0;
    strcpy(mime,m);
    return 1;
}
static char *image_bytes_to_data_url(const unsigned char *data,size_t len,char *err,int errcap) {
    char mime[24];
    if(!image_mime(data,len,mime,sizeof mime)) {
        if(err&&errcap)wsprintfA(err,"不支持的图片格式（支持 JPEG、PNG、GIF、WebP）。");
        return NULL;
    }
    size_t b64len=4*((len+2)/3);
    size_t pre=5+strlen(mime)+8;
    char *url=malloc(pre+b64len+1);
    if(!url){if(err&&errcap)wsprintfA(err,"内存不足。");return NULL;}
    static const char tab[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t off=0;
    memcpy(url,"data:",5);off=5;
    memcpy(url+off,mime,strlen(mime));off+=strlen(mime);
    memcpy(url+off,";base64,",8);off+=8;
    size_t i=0;
    while(i+3<=len) {
        unsigned v=((unsigned)data[i]<<16)|((unsigned)data[i+1]<<8)|data[i+2];
        url[off++]=tab[(v>>18)&63];url[off++]=tab[(v>>12)&63];
        url[off++]=tab[(v>>6)&63];url[off++]=tab[v&63];
        i+=3;
    }
    if(i<len) {
        unsigned v=(unsigned)data[i]<<16;
        if(i+1<len)v|=(unsigned)data[i+1]<<8;
        url[off++]=tab[(v>>18)&63];url[off++]=tab[(v>>12)&63];
        url[off++]=i+1<len?tab[(v>>6)&63]:'=';
        url[off++]='=';
    }
    url[off]=0;
    return url;
}
static char *load_image_data_url(const wchar_t *path,char *err,int errcap) {
    DWORD size=0;
    char *raw=readfile(path,MAX_IMAGE_RAW,&size);
    if(!raw||!size) {
        free(raw);
        if(err&&errcap)wsprintfA(err,"图片无法读取、为空或超过 8 MiB。");
        return NULL;
    }
    char *url=image_bytes_to_data_url((const unsigned char*)raw,size,err,errcap);
    free(raw);
    return url;
}
static unsigned long png_crc(const unsigned char *type,const unsigned char *data,size_t len) {
    static unsigned long table[256];
    static int ready=0;
    if(!ready) {
        for(unsigned long n=0;n<256;n++) {
            unsigned long c=n;
            for(int k=0;k<8;k++)c=(c&1)?0xedb88320UL^(c>>1):c>>1;
            table[n]=c;
        }
        ready=1;
    }
    unsigned long c=0xffffffffUL;
    for(int i=0;i<4;i++)c=table[(c^type[i])&255]^(c>>8);
    for(size_t i=0;i<len;i++)c=table[(c^data[i])&255]^(c>>8);
    return c^0xffffffffUL;
}
static void png_put32(unsigned char *p,unsigned long v) {
    p[0]=(unsigned char)(v>>24);p[1]=(unsigned char)(v>>16);
    p[2]=(unsigned char)(v>>8);p[3]=(unsigned char)v;
}
static unsigned long adler32(const unsigned char *d,size_t len) {
    unsigned long a=1,b=0;
    while(len) {
        size_t n=len<5552?len:5552;
        len-=n;
        while(n--) {a+=*d++;b+=a;}
        a%=65521;b%=65521;
    }
    return (b<<16)|a;
}
/* PNG uses a zlib stream; stored (uncompressed) deflate blocks are enough and tiny. */
static unsigned char *png_deflate_store(const unsigned char *raw,size_t len,size_t *outlen) {
    size_t blocks=len?(len+65534)/65535:1;
    size_t total=2+len+blocks*5+4;
    unsigned char *z=malloc(total);
    if(!z)return NULL;
    size_t pos=0,off=0;
    z[pos++]=0x78;z[pos++]=0x01;
    do {
        size_t chunk=len-off;if(chunk>65535)chunk=65535;
        int final=(off+chunk>=len);
        z[pos++]=(unsigned char)(final?1:0);
        z[pos++]=(unsigned char)(chunk&255);z[pos++]=(unsigned char)((chunk>>8)&255);
        z[pos++]=(unsigned char)((~chunk)&255);z[pos++]=(unsigned char)(((~chunk)>>8)&255);
        if(chunk){memcpy(z+pos,raw+off,chunk);pos+=chunk;off+=chunk;}
        if(final)break;
    } while(1);
    unsigned long ad=adler32(raw,len);
    z[pos++]=(unsigned char)(ad>>24);z[pos++]=(unsigned char)(ad>>16);
    z[pos++]=(unsigned char)(ad>>8);z[pos++]=(unsigned char)ad;
    *outlen=pos;
    return z;
}
static size_t png_chunk(unsigned char *out,const char *type,const unsigned char *data,unsigned long len) {
    png_put32(out,len);
    memcpy(out+4,type,4);
    if(len)memcpy(out+8,data,len);
    png_put32(out+8+len,png_crc((const unsigned char*)type,data,len));
    return 12+(size_t)len;
}
static unsigned char *png_from_rgb(const unsigned char *raw,size_t rawlen,int w,int h,size_t *outlen,char *err,int errcap) {
    unsigned char *z=png_deflate_store(raw,rawlen,outlen);
    if(!z){if(err&&errcap)wsprintfA(err,"内存不足。");return NULL;}
    size_t total=8+25+12+12+*outlen;
    unsigned char *png=malloc(total);
    if(!png){free(z);if(err&&errcap)wsprintfA(err,"内存不足。");return NULL;}
    static const unsigned char sig[8]={0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a};
    memcpy(png,sig,8);
    size_t pos=8;
    unsigned char ihdr[13];
    png_put32(ihdr,(unsigned long)w);png_put32(ihdr+4,(unsigned long)h);
    ihdr[8]=8;ihdr[9]=2;ihdr[10]=0;ihdr[11]=0;ihdr[12]=0;
    pos+=png_chunk(png+pos,"IHDR",ihdr,13);
    pos+=png_chunk(png+pos,"IDAT",z,(unsigned long)*outlen);
    pos+=png_chunk(png+pos,"IEND",NULL,0);
    free(z);
    *outlen=total;
    return png;
}
static unsigned char *png_from_dib(const unsigned char *dib,size_t len,size_t *outlen,char *err,int errcap) {
    if(len<40){if(err&&errcap)wsprintfA(err,"剪贴板位图头无效。");return NULL;}
    const BITMAPINFOHEADER *bi=(const BITMAPINFOHEADER*)dib;
    int w=bi->biWidth,h=bi->biHeight;
    int bpp=bi->biBitCount;
    if(w<=0||h==0){if(err&&errcap)wsprintfA(err,"剪贴板位图尺寸无效。");return NULL;}
    int topdown=h<0;if(topdown)h=-h;
    if(w>8192||h>8192){if(err&&errcap)wsprintfA(err,"剪贴板图片尺寸过大。");return NULL;}
    if((size_t)w*(size_t)h>30000000){if(err&&errcap)wsprintfA(err,"剪贴板图片像素过多。");return NULL;}
    if(bpp!=24&&bpp!=32){if(err&&errcap)wsprintfA(err,"仅支持 24 位或 32 位剪贴板位图。");return NULL;}
    if(bi->biCompression!=BI_RGB&&bi->biCompression!=BI_BITFIELDS){if(err&&errcap)wsprintfA(err,"不支持的剪贴板位图压缩方式。");return NULL;}
    size_t hdr=bi->biSize>40?bi->biSize:40;
    size_t stride=(((size_t)w*bpp+31)/32)*4;
    size_t need=stride*(size_t)h;
    if(hdr+need>len){if(err&&errcap)wsprintfA(err,"剪贴板位图数据不完整。");return NULL;}
    size_t rawlen=((size_t)w*3+1)*(size_t)h;
    unsigned char *raw=malloc(rawlen);
    if(!raw){if(err&&errcap)wsprintfA(err,"内存不足。");return NULL;}
    for(int y=0;y<h;y++) {
        int sy=topdown?y:h-1-y;
        const unsigned char *src=dib+hdr+(size_t)sy*stride;
        unsigned char *dst=raw+(size_t)y*((size_t)w*3+1);
        dst[0]=0;
        for(int x=0;x<w;x++) {
            const unsigned char *p=src+(size_t)x*(bpp/8);
            unsigned char *q=dst+1+(size_t)x*3;
            q[0]=p[2];q[1]=p[1];q[2]=p[0];
        }
    }
    unsigned char *png=png_from_rgb(raw,rawlen,w,h,outlen,err,errcap);
    free(raw);
    return png;
}
static char *clipboard_image_data_url(char *err,int errcap) {
    if(!IsClipboardFormatAvailable(CF_DIB))return NULL;
    if(!OpenClipboard(NULL)){if(err&&errcap)wsprintfA(err,"无法打开剪贴板。");return NULL;}
    char *url=NULL;
    HANDLE h=GetClipboardData(CF_DIB);
    if(!h){if(err&&errcap)wsprintfA(err,"剪贴板没有位图。");}
    else {
        const unsigned char *p=(const unsigned char*)GlobalLock(h);
        if(!p){if(err&&errcap)wsprintfA(err,"无法读取剪贴板位图。");}
        else {
            size_t n=(size_t)GlobalSize(h),pnglen=0;
            unsigned char *png=png_from_dib(p,n,&pnglen,err,errcap);
            GlobalUnlock(h);
            if(png) {
                url=image_bytes_to_data_url(png,pnglen,err,errcap);
                free(png);
            }
        }
    }
    CloseClipboard();
    return url;
}
