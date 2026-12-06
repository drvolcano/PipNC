const PipNcHmi = (() => {
  const {version, offsets, permissions} = __PIPNC_HMI_LAYOUT__;
  const HELLO=1, STATE=2, MESSAGE=3, TOUCH=4, TOUCH_XY=5;
  const encoder=new TextEncoder(), decoder=new TextDecoder('utf-8',{fatal:true,ignoreBOM:true});
  const headerSize=4;
  const maxInput=2*524288+4096;
  function header(bytes,kind){bytes.set(version,0);bytes[3]=kind;}
  function touch(message){
    const xy=message.velocity_x_mm_s!==undefined||message.velocity_y_mm_s!==undefined;
    const positionSample=message.displacement_mm!==undefined;
    const speed=xy?message.velocity_x_mm_s:message.velocity_mm_s;
    const extra=xy?message.velocity_y_mm_s:message.displacement_mm;
    if(message.action!=='touch_delta'||!Number.isFinite(speed)||!Number.isFinite(message.age_ms)||
       xy&&(positionSample||message.velocity_mm_s!==undefined)||(xy||positionSample)&&!Number.isFinite(extra)||
       message.delta_mm!==undefined||message.dt_ms!==undefined||
       !/^p4-[0-9a-f]{16}$/.test(message.controller_epoch)||!/^[0-9a-f]{32}$/.test(message.token)||
       !/^[0-9a-f]{32}$/.test(message.ticket)||!Number.isSafeInteger(message.id)||message.id<1||
       !Number.isInteger(message.sequence)||message.sequence<1||message.sequence>0xffffffff)return null;
    const bytes=new Uint8Array(xy||positionSample?80:72), view=new DataView(bytes.buffer);
    header(bytes,xy?TOUCH_XY:TOUCH);
    view.setBigUint64(4,BigInt('0x'+message.controller_epoch.slice(3)),true);
    view.setBigUint64(12,BigInt(message.id),true);
    view.setUint32(20,message.sequence,true);
    view.setFloat64(24,message.age_ms,true);
    for(let i=0;i<16;i++){
      bytes[32+i]=parseInt(message.token.slice(i*2,i*2+2),16);
      bytes[48+i]=parseInt(message.ticket.slice(i*2,i*2+2),16);
    }
    view.setFloat64(64,speed,true);
    if(xy||positionSample)view.setFloat64(72,extra,true);
    return bytes;
  }
  function encode(message){
    const sample=touch(message);
    if(sample)return sample;
    let bytes=new Uint8Array(256), view=new DataView(bytes.buffer), length=headerSize;
    header(bytes,MESSAGE);
    function reserve(size){
      const offset=length;
      length+=size;
      if(length>maxInput)throw new RangeError('Telegramm zu groß.');
      if(length>bytes.length){
        const next=new Uint8Array(Math.min(maxInput,Math.max(length,bytes.length*2)));
        next.set(bytes);bytes=next;view=new DataView(next.buffer);
      }
      return offset;
    }
    function byte(value){ const index=reserve(1); bytes[index]=value; }
    function word(value){const index=reserve(4);view.setUint32(index,value,true);}
    function text(value,key){
      const data=encoder.encode(value);
      if(key){
        if(!data.length||data.length>255)throw new RangeError('Ungültiger Feldname.');
        byte(data.length);
      }else word(data.length);
      const index=reserve(data.length);bytes.set(data,index);
    }
    function value(item,depth){
      if(depth>16)throw new RangeError('Telegramm zu tief verschachtelt.');
      if(item==null||typeof item==='number'&&!Number.isFinite(item)){byte(0);return;}
      if(typeof item==='boolean'){byte(item?2:1);return;}
      if(typeof item==='number'){
        if(Number.isInteger(item)&&item>=0&&item<=0xffffffff){byte(3);word(item);return;}
        if(Number.isInteger(item)&&item<0&&item>=-0x80000000){byte(4);word(item);return;}
        byte(5);const index=reserve(8);view.setFloat64(index,item,true);return;
      }
      if(typeof item==='string'){byte(6);text(item,false);return;}
      if(Array.isArray(item)){byte(7);word(item.length);for(const entry of item)value(entry,depth+1);return;}
      const entries=Object.entries(item).filter(([,entry])=>entry!==undefined);
      byte(8);word(entries.length);
      for(const [key,entry] of entries){text(key,true);value(entry,depth+1);}
    }
    value(message,0);
    return bytes.subarray(0,length);
  }
  function applyStatus(message,view){
    const at=offset=>headerSize+offset;
    const flags=view.getUint8(at(offsets.FLAGS)), refs=view.getUint8(at(offsets.REFERENCED));
    message.hardware_connected=!!(flags&1);message.busy=!!(flags&8);
    message.spindle=!!(flags&16);message.coolant=!!(flags&32);
    message.can_control=!!(flags&64);message.control_available=!!(flags&128);
    message.direction_block_mask=view.getUint8(at(offsets.DIRECTION_BLOCKS));
    message.jog_mask=view.getUint8(at(offsets.JOG_MASK));
    message.absolute={};message.relative={};message.work_offset={};message.referenced={};
    for(const [axis,i] of [['X',0],['Y',1],['Z',2]]){
      const counts=view.getUint32(at(offsets.COUNTS_PER_MM)+i*4,true);
      const position=view.getBigInt64(at(offsets.POSITION)+i*8,true);
      const offset=view.getBigInt64(at(offsets.WORK_OFFSET)+i*8,true);
      message.absolute[axis]=counts&&(flags&2)?Number(position)/counts:null;
      const relative=position-offset;
      message.relative[axis]=counts&&(flags&2)&&BigInt.asIntN(64,relative)===relative?Number(relative)/counts:null;
      message.work_offset[axis]=counts&&(flags&4)?Number(offset)/counts:null;
      message.referenced[axis]=!!(refs&(1<<i));
    }
    const mask=view.getUint32(at(offsets.PERMISSIONS),true);
    message.controller.permissions=Object.fromEntries(permissions.map((name,i)=>{
      const id=view.getUint16(at(offsets.REASONS)+i*2,true);
      return [name,{allowed:!!(mask&(1<<i)),reason:id?{id,params:{}}:null}];
    }));
    message.controller.diagnostics.primary.step=view.getUint8(at(offsets.STEP));
    const progress=view.getUint8(at(offsets.PROGRESS));
    message.program.progress_percent=progress<=100?progress:null;
    return message;
  }
  function decode(buffer,statusAllowed=true){
    const bytes=new Uint8Array(buffer), view=new DataView(bytes.buffer);
    if(bytes.length<headerSize)throw new RangeError('Unvollständiger Telegrammheader.');
    if(version.some((value,i)=>value!==bytes[i]))return {type:'version_mismatch'};
    const kind=bytes[3];
    if(kind===HELLO){
      if(bytes.length!==13)throw new RangeError('Ungültige Verbindungskennung.');
      if(bytes[12])return {type:'version_mismatch'};
      return {type:'hello',epoch:'p4-'+view.getBigUint64(4,true).toString(16).padStart(16,'0')};
    }
    if(kind===STATE&&!statusAllowed)throw new TypeError('Versionsprüfung fehlt.');
    if(kind!==STATE&&kind!==MESSAGE)throw new RangeError('Unbekannte Telegrammart.');
    let offset=headerSize+(kind===STATE?offsets.STATUS_SIZE:0);
    let budget=bytes.length;
    function consume(size){
      const index=offset;offset+=size;
      if(offset>bytes.length)throw new RangeError('Unvollständige Nutzdaten.');
      return index;
    }
    const byte=()=>view.getUint8(consume(1));
    const word=()=>view.getUint32(consume(4),true);
    function text(size){const start=consume(size);return decoder.decode(bytes.subarray(start,start+size));}
    function value(depth){
      if(depth>16||--budget<0)throw new RangeError('Ungültige Nutzdatenstruktur.');
      const tag=byte();
      switch(tag){
        case 0:return null;
        case 1:return false;
        case 2:return true;
        case 3:return word();
        case 4:return view.getInt32(consume(4),true);
        case 5:return view.getFloat64(consume(8),true);
        case 6:return text(word());
        case 7:
        case 8:{
          const count=word();
          if(count>bytes.length-offset)throw new RangeError('Ungültige Feldanzahl.');
          if(tag===7)return Array.from({length:count},()=>value(depth+1));
          const result=Object.create(null);
          for(let i=0;i<count;i++){
            const key=text(byte());
            if(!key||Object.hasOwn(result,key))throw new TypeError('Ungültiger Feldname.');
            result[key]=value(depth+1);
          }
          return result;
        }
        default:throw new TypeError('Unbekannter Feldtyp.');
      }
    }
    const result=value(0);
    if(offset!==bytes.length||!result||Array.isArray(result)||typeof result!=='object')throw new TypeError('Ungültiges Telegramm.');
    return kind===STATE?applyStatus(result,view):result;
  }
  return {encode,decode};
})();
