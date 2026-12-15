import {
  DataTexture, RGBAFormat, UnsignedByteType, RepeatWrapping, ClampToEdgeWrapping,
  LinearFilter, NearestFilter, LinearMipmapLinearFilter, NearestMipmapNearestFilter,
  SRGBColorSpace, NoColorSpace
} from 'three'

// PC VTF 7.0–7.5 for 2D map materials. Keep frame zero of animated textures.
// Header layout: https://github.com/ValveSoftware/source-sdk-2013/blob/master/src/public/vtf/vtf.h
// Format IDs: https://github.com/ValveSoftware/source-sdk-2013/blob/master/src/public/bitmap/imageformat.h
const raw = new Map([
  [0,'RGBA'], [1,'ABGR'], [2,'RGB'], [3,'BGR'], [5,'I'], [6,'IA'], [8,'A'],
  [11,'ARGB'], [12,'BGRA'], [16,'BGRX']
])
const block = new Map([[13,8],[14,16],[15,16],[20,8]])
const MiB=1024*1024
function check(test,reason) {
  if (!test) throw new Error('VTF — '+reason)
}
function imageSize(w,h,fmt) {
  if (!w && !h) return 0
  if (block.has(fmt)) return Math.ceil(w/4)*Math.ceil(h/4)*block.get(fmt)
  check(raw.has(fmt),'неподдерживаемый формат '+fmt)
  return w*h*raw.get(fmt).length
}

function header(bytes) {
  check(bytes instanceof Uint8Array && bytes.byteLength>=64, 'нужен Uint8Array с полным заголовком')
  check(bytes.byteLength<=256*MiB, 'файл больше 256 МиБ')
  const view=new DataView(bytes.buffer,bytes.byteOffset,bytes.byteLength)
  const u32=at=>view.getUint32(at,true), u16=at=>view.getUint16(at,true)
  check(u32(0)===0x00465456, 'неверная сигнатура')
  const minor=u32(8), size=u32(12)
  check(u32(4)===7 && minor<=5, 'поддерживаются версии 7.0–7.5')
  check(size>=(minor<2?64:minor<3?65:80) && size<=bytes.length, 'некорректная длина заголовка')
  const width=u16(16),height=u16(18),flags=u32(20),frames=u16(24)
  const format=u32(52),mipCount=bytes[56],tw=bytes[61],th=bytes[62]
  check(width && height && width<=8192 && height<=8192, 'некорректный размер или сторона больше 8192')
  check(!(flags&0x4000) && (minor<2 || u16(63)<=1), 'кубические и объёмные карты не поддерживаются')
  check(frames>0 && mipCount>0 && mipCount<=1+Math.floor(Math.log2(Math.max(width,height))), 'некорректное число кадров или mip-уровней')
  check((!tw && !th) || (tw && th), 'неполный размер миниатюры')
  const previewSize=imageSize(tw,th,u32(57))
  let high=size+previewSize,low=size
  const count=minor>=3?u32(68):0
  const other=[]
  if (count) {
    check(count<=32 && 80+count*8<=size, 'повреждена таблица ресурсов')
    high=null; low=null
    for (let i=0;i<count;i++) {
      const pos=80+i*8,tag=u32(pos)&0xffffff,offset=u32(pos+4)
      if (bytes[pos+3]&2) {
        check(tag!==0x30 && tag!==1, 'изображение указано как встроенное число')
        continue
      }
      check(offset>=size && offset<=bytes.length, 'ресурс за пределами файла')
      if (tag===0x30) {
        check(high===null, 'повторный блок изображения')
        high=offset
      } else if (tag===1) {
        check(low===null, 'повторный блок миниатюры')
        low=offset
      } else other.push(offset)
    }
    check(high!==null, 'ресурс основного изображения не найден')
  }
  // VTF stores the smallest level first, then every frame of the next larger level.
  // Validate the entire layout and decoded footprint before allocating any pixel buffers.
  const levels=[]
  let end=high,decoded=0
  for (let i=mipCount-1;i>=0;i--) {
    const w=Math.max(1,width>>i),h=Math.max(1,height>>i)
    const length=imageSize(w,h,format)
    decoded+=w*h*4
    check(decoded<=96*MiB, 'после декодирования потребуется больше 96 МиБ')
    levels[i]={width:w,height:h,offset:end}
    end+=length*frames
  }
  check(end<=bytes.length,'неполные данные кадров или mip-уровней')
  if (previewSize) check(low!==null && low+previewSize<=bytes.length &&
    (low+previewSize<=high || low>=end), 'повреждена миниатюра')
  check(!other.some(offset=>offset>=high && offset<end), 'ресурс перекрывает изображение')
  return {version:'7.'+minor,flags,frames,format,mipCount,levels}
}

function rawPixels(bytes,start,layout,out) {
  if (layout==='RGBA') {
    out.set(bytes.subarray(start,start+out.length))
    return
  }
  const intensity=layout.indexOf('I')
  const channels=[...'RGBA'].map(c=>layout.includes(c)?layout.indexOf(c):c==='A'?-1:intensity)
  for(let i=0;i<out.length;i+=4,start+=layout.length)
    for(let k=0;k<4;k++) out[i+k]=channels[k]<0?255:bytes[start+channels[k]]
}

function color565(value,palette,i) {
  const r=value>>>11,g=(value>>>5)&63,b=value&31
  palette[i]=(r<<3)|(r>>>2)
  palette[i+1]=(g<<2)|(g>>>4)
  palette[i+2]=(b<<3)|(b>>>2)
  palette[i+3]=255
}

function compressedPixels(bytes,{offset,width,height},fmt,out) {
  const stride=block.get(fmt), alpha=new Uint8Array(8),palette=new Uint8Array(16)
  for(let y=0;y<height;y+=4) for(let x=0;x<width;x+=4,offset+=stride) {
    const start=offset+stride-8
    const c0=bytes[start]|(bytes[start+1]<<8),c1=bytes[start+2]|(bytes[start+3]<<8)
    color565(c0,palette,0)
    color565(c1,palette,4)
    // DXT3/5 always use four RGB interpolants, even when endpoint 0 <= endpoint 1.
    const three=stride===8 && c0<=c1
    for(let k=0;k<3;k++){
      const a=palette[k],b=palette[k+4]
      palette[k+8]=three?(a+b)/2:(2*a+b)/3
      palette[k+12]=three?0:(a+2*b)/3
    }
    palette[11]=255
    palette[15]=three?0:255
    if(fmt===15) {
      const a=alpha[0]=bytes[offset],b=alpha[1]=bytes[offset+1]
      const n=a>b?7:5
      for(let i=1;i<n;i++) alpha[i+1]=((n-i)*a+i*b)/n
      if(n===5){alpha[6]=0;alpha[7]=255}
    }
    for(let j=0;j<4 && y+j<height;j++) {
      let indices=bytes[start+4+j]
      const apos=offset+2+(j>>1)*3
      // Two rows occupy 24 bits. Avoid truncating DXT5's 48-bit index field.
      let alphaBits=fmt===15?(bytes[apos]|(bytes[apos+1]<<8)|(bytes[apos+2]<<16))>>>((j&1)*12)
        :fmt===14?bytes[offset+2*j]|(bytes[offset+2*j+1]<<8):0
      let p=((y+j)*width+x)*4
      for(let i=0;i<4 && x+i<width;i++,p+=4) {
        const k=(indices&3)*4
        out[p]=palette[k];out[p+1]=palette[k+1];out[p+2]=palette[k+2]
        out[p+3]=fmt===15?alpha[alphaBits&7]:fmt===14?(alphaBits&15)*17:palette[k+3]
        alphaBits >>>= fmt===15?3:4
        indices >>>= 2
      }
    }
  }
}

export function decodeVTF(bytes) {
  const {levels,...info}=header(bytes)
  const {flags,format}=info
  const mipmaps=levels.map(level=>{
    const {width,height}=level,data=new Uint8Array(width*height*4)
    if (raw.has(format)) rawPixels(bytes,level.offset,raw.get(format),data)
    else compressedPixels(bytes,level,format,data)
    return {width,height,data}
  })
  const {width,height,data}=mipmaps[0]
  const tex=new DataTexture(data,width,height,RGBAFormat,UnsignedByteType)
  tex.flipY=false
  tex.colorSpace=(flags&0x80)?NoColorSpace:SRGBColorSpace
  tex.wrapS=flags&4?ClampToEdgeWrapping:RepeatWrapping
  tex.wrapT=flags&8?ClampToEdgeWrapping:RepeatWrapping
  tex.magFilter=flags&1?NearestFilter:LinearFilter
  tex.minFilter=tex.magFilter
  if (mipmaps.length>1 && !(flags&0x100)) {
    tex.mipmaps=mipmaps
    tex.minFilter=flags&1?NearestMipmapNearestFilter:LinearMipmapLinearFilter
  }
  tex.generateMipmaps=false
  let hasAlpha=false
  for (let i=3;i<data.length;i+=4) if (data[i]!==255) {hasAlpha=true;break}
  tex.userData.vtf={...info,hasAlpha}
  tex.needsUpdate=true
  return tex
}
