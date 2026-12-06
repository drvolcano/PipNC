"use strict";
// Local CAM source construction only. CODE validates it with the native interpreter.
window.PipNcGenerator=(()=>{
  const MAX_SOURCE=524288,PI=Math.PI,bits=new DataView(new ArrayBuffer(8));
  const object=(value,keys,name)=>{
    if(!value||typeof value!=='object'||Array.isArray(value))throw Error(name+': Objekt erforderlich.');
    for(const key of Object.keys(value))if(!keys.includes(key))throw Error(name+': unbekannter Parameter '+key+'.');
  };
  const number=(value,key,fallback)=>{
    if(!Object.hasOwn(value??{},key)&&fallback!==undefined)return fallback;
    const n=value?.[key];if(typeof n!=='number'||!Number.isFinite(n))throw Error(key+': endliche Zahl erforderlich.');return n;
  };
  const integer=(value,name,low,high)=>{
    if(!Number.isInteger(value)||value<low||value>high)throw Error(name+': ganze Zahl zwischen '+low+' und '+high+' erforderlich.');return value;
  };
  // printf %.9f: round the exact binary double to nearest/even, retain rounded -0.
  function coordinate(value){
    if(!Number.isFinite(value))throw Error('Berechnete Koordinate ist nicht endlich.');
    if(value===0)return '0';
    bits.setFloat64(0,Math.abs(value));const high=bits.getUint32(0),low=bits.getUint32(4),exponent=(high>>>20)&2047;
    let mantissa=(BigInt(high&0xfffff)<<32n)|BigInt(low),shift=exponent?exponent-1075:-1074;
    if(exponent)mantissa|=1n<<52n;
    let rounded=mantissa*1000000000n;
    if(shift>=0)rounded<<=BigInt(shift);
    else{
      const denominator=1n<<BigInt(-shift),quotient=rounded/denominator,remainder=rounded%denominator;
      rounded=quotient+(remainder*2n>denominator||(remainder*2n===denominator&&(quotient&1n))?1n:0n);
    }
    const text=rounded.toString().padStart(10,'0'),fraction=text.slice(-9).replace(/0+$/,'');
    return (value<0?'-':'')+text.slice(0,-9)+(fraction?'.'+fraction:'');
  }
  function layout(data){
    const shape=data?.shape,repeat=Object.hasOwn(data??{},'repeat')?data.repeat:{};
    object(shape,['length','width','corner_radius','angle'],'Form');object(repeat,['count_x','count_y','delta_x','delta_y'],'Muster');
    const length=number(shape,'length'),width=number(shape,'width'),radius=number(shape,'corner_radius'),angle=number(shape,'angle',0);
    const nx=integer(number(repeat,'count_x',1),'count_x',1,100),ny=integer(number(repeat,'count_y',1),'count_y',1,100);
    const dx=number(repeat,'delta_x',0),dy=number(repeat,'delta_y',0);
    if(length<=0||width<=0||radius<0||radius>Math.min(length,width)/2)throw Error('Ungültige Formabmessungen oder Eckenradius.');
    if(nx*ny>100||(nx>1&&dx===0)||(ny>1&&dy===0))throw Error('Höchstens 100 Bearbeitungen mit gültigem Wiederholungsabstand.');
    const co=Math.cos(angle*(PI/180)),si=Math.sin(angle*(PI/180)),centres=[];
    for(let y=0;y<ny;y++)for(let x=0;x<nx;x++)centres.push([x*dx,y*dy]);
    return {length,width,radius,angle,nx,ny,co,si,centres};
  }
  function sketch(recipe){
    const v=layout(recipe),ex=Math.abs(v.co)*(v.length/2-v.radius)+Math.abs(v.si)*(v.width/2-v.radius)+v.radius;
    const ey=Math.abs(v.si)*(v.length/2-v.radius)+Math.abs(v.co)*(v.width/2-v.radius)+v.radius;
    const xs=v.centres.map(p=>p[0]),ys=v.centres.map(p=>p[1]);
    const bounds={low:[Math.min(...xs)-ex,Math.min(...ys)-ey],high:[Math.max(...xs)+ex,Math.max(...ys)+ey]};
    if(![...bounds.low,...bounds.high].every(Number.isFinite))throw Error('Ungültige Kontur.');
    return {shape:{length:v.length,width:v.width,corner_radius:v.radius,angle:v.angle},centres:v.centres,bounds};
  }
  function tools(table){
    const resolved=new Map();if(table===null||table===undefined)return resolved;
    if(typeof table!=='object'||Array.isArray(table)||!Array.isArray(table.tools)||table.tools.length>200)throw Error('Ungültiger Werkzeugtabellen-Snapshot.');
    for(const row of table.tools){
      if(!row||typeof row!=='object'||Array.isArray(row)||typeof row.number!=='number'||!Number.isFinite(row.number))throw Error('Ungültiger Werkzeugeintrag.');
      const n=integer(row.number,'Werkzeugnummer',1,9999);if(resolved.has(n))throw Error('Doppelte Werkzeugnummer.');
      const d=row.diameter,c=row.diameter_correction,e=d+c;
      if(typeof d!=='number'||typeof c!=='number'||!Number.isFinite(d)||!Number.isFinite(c)||!Number.isFinite(e)||e<.001||e>1000)throw Error('Wirksamer Werkzeugdurchmesser außerhalb 0,001…1000 mm.');
      resolved.set(n,e);
    }return resolved;
  }
  async function generate(recipe,table=null){
    object(recipe,['shape','cut','repeat','tool_number','tool_revision'],'Programm');
    const resolved=tools(table);let tool=0;
    if(Object.hasOwn(recipe,'tool_number')){
      if(typeof recipe.tool_number!=='number'||!Number.isFinite(recipe.tool_number))throw Error('Werkzeugnummer muss ganzzahlig sein.');
      tool=integer(recipe.tool_number,'Werkzeugnummer',1,9999);
      if(!table||typeof recipe.tool_revision!=='string'||typeof table.revision!=='string'||recipe.tool_revision!==table.revision)throw Error('Werkzeugtabelle wurde geändert. Bitte neu laden und Bahn erneut prüfen.');
      if(!resolved.has(tool))throw Error('Werkzeug T'+tool+' ist nicht in der Tabelle vorhanden.');
    }else if(Object.hasOwn(recipe,'tool_revision'))throw Error('Werkzeugrevision benötigt eine Werkzeugnummer.');
    const v=layout(recipe),cut=recipe.cut;
    object(cut,['tool_diameter','depth','stepdown','stepover','feed','entry_feed','safe_z','mode'],'Fräsen');
    const depth=number(cut,'depth'),stepdown=number(cut,'stepdown'),stepover=number(cut,'stepover'),feed=number(cut,'feed'),entry=number(cut,'entry_feed'),safe=number(cut,'safe_z');
    const diameter=tool?resolved.get(tool):number(cut,'tool_diameter'),mode=Object.hasOwn(cut,'mode')?cut.mode:'clear';
    if(mode!=='clear'&&mode!=='contour')throw Error('Bearbeitungsart muss clear oder contour sein.');
    const clear=mode==='clear';
    if([diameter,depth,stepdown,stepover,feed,entry,safe].some(n=>n<=0))throw Error('Fräsparameter müssen größer als null sein.');
    if(diameter>=Math.min(v.length,v.width)||v.radius<diameter/2)throw Error('Fräser passt nicht in die Form oder deren Eckenradius.');
    if(clear&&stepover>diameter/2)throw Error('Ausräumen: seitliche Zustellung darf höchstens halben Fräserdurchmesser betragen.');
    const ratio=depth/stepdown,ringsGuard=Math.max(1,Math.min(v.length,v.width)/(2*stepover));
    if(!Number.isFinite(ratio)||ratio>100||(clear&&ringsGuard*Math.ceil(ratio)*v.nx*v.ny>2000))throw Error('Web-Vorschau zu groß: weniger Wiederholungen/Zustellungen wählen.');
    let operations=0;
    const writer=()=>({parts:[],length:0});
    async function append(buffer,text){
      if(buffer.length+text.length>MAX_SOURCE)throw Error('G-Code überschreitet 512 KiB.');
      buffer.parts.push(text);buffer.length+=text.length;
      if(++operations%64===0)await new Promise(resolve=>setTimeout(resolve,0));
    }
    const body=writer(),world=p=>[p[0]*v.co-p[1]*v.si,p[0]*v.si+p[1]*v.co];let current;
    async function go(p,z,speed,arc=false,centre=[0,0]){
      const xy=world(p);let text='G'+(arc?2:1)+' X'+coordinate(xy[0])+' Y'+coordinate(xy[1])+' Z'+coordinate(z)+' F'+coordinate(speed);
      if(arc){const c=world(centre);text+=' I'+coordinate(c[0]-current[0])+' J'+coordinate(c[1]-current[1]);}
      await append(body,text+'\n');current=xy;
    }
    async function outline(a,b,r,z0,z1,speed){
      const first=[a-r,-b],ends=[[-a+r,-b],[-a,-b+r],[-a,b-r],[-a+r,b],[a-r,b],[a,b-r],[a,-b+r],[a-r,-b]];
      const centres=[[0,0],[-a+r,-b+r],[0,0],[-a+r,b-r],[0,0],[a-r,b-r],[0,0],[a-r,-b+r]];
      const lengths=[];let previous=first,total=0,done=0;
      for(let k=0;k<8;k++){const length=k%2&&r>0?PI*r/2:Math.hypot(previous[0]-ends[k][0],previous[1]-ends[k][1]);lengths.push(length);total+=length;previous=ends[k];}
      await go(first,z0,speed);
      for(let k=0;k<8;k++)if(lengths[k]!==0){done+=lengths[k];await go(ends[k],z0+(z1-z0)*done/total,speed,k%2!==0&&r>0,centres[k]);}
    }
    const a=v.length/2-diameter/2,b=v.width/2-diameter/2,corner=v.radius-diameter/2,entryR=Math.min(diameter/4,a,b);
    const first=clear?[entryR,0]:[a-corner,-b],initial=world(first),safeText=coordinate(safe);
    await append(body,'G21 G90 G17 G91.1 G94\nG0 Z'+safeText+'\nG0 X'+coordinate(initial[0])+' Y'+coordinate(initial[1])+'\n');current=initial;
    await go(first,0,entry);
    await append(body,'G64 P0.002\n');
    let previous=0;
    for(let k=1;k<=Math.ceil(ratio);k++){
      const z=-Math.min(k*stepdown,depth);
      if(clear){
        await go(first,previous,feed);await go(first,z,entry,true);await go(first,z,feed,true);
        const inset=Math.min(a,b)-entryR,count=inset/stepover;
        if(!Number.isFinite(count)||count>10000)throw Error('Zu viele seitliche Zustellungen.');
        const rings=Math.max(1,Math.ceil(count));
        for(let q=0;q<=rings;q++){const inside=inset*(1-q/rings);await outline(a-inside,b-inside,Math.max(0,corner-inside),z,z,feed);}
      }else{await outline(a,b,corner,previous,z,entry);await outline(a,b,corner,z,z,feed);}
      previous=z;
    }
    await append(body,'G61\nG0 Z'+safeText+'\n');const source=writer();
    if(tool)await append(source,'T'+tool+' M6\n');
    await append(source,'G21 G90 G17 G91.1 G94\nG0 Z'+safeText+'\n');
    for(const [index,centre] of v.centres.entries())await append(source,'(Position '+(index+1)+')\nG52 X'+coordinate(centre[0])+' Y'+coordinate(centre[1])+'\nM98 P100\n');
    const prefix='G52 X0 Y0\nM2\n\nO100 (Bearbeitung relativ zum Formmittelpunkt)\n',suffix='M99\n';
    if(source.length+prefix.length+body.length+suffix.length>MAX_SOURCE)throw Error('G-Code überschreitet 512 KiB.');
    await append(source,prefix+body.parts.join('')+suffix);
    return {source:source.parts.join(''),centres:v.centres,tool_diameter:diameter};
  }
  return {generate,sketch};
})();
