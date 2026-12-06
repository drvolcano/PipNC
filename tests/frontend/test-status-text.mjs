import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext} from 'node:vm';
import {test} from 'node:test';
import {installStatusText} from './helpers/status-text.mjs';

const catalog=installStatusText(createContext({}));
test('the actual GUI catalog covers exactly every explicit native message ID without silent C/JS drift',()=>{
  const header=readFileSync(new URL('../../src/firmware/main/p4_messages.h',import.meta.url),'utf8');
  const enumeration=header.slice(header.indexOf('typedef enum {'),header.indexOf('} P4MessageId;'));
  const entries=Array.from(enumeration.matchAll(/P4_MSG_([A-Z0-9_]+)\s*=\s*(\d+)/g),match=>({name:match[1],id:Number(match[2])}));
  assert.equal(entries.length,218);assert.equal(new Set(entries.map(e=>e.id)).size,entries.length);
  assert.deepEqual(Array.from(catalog.ids).filter(id=>id<10000),entries.filter(e=>e.id!==0).map(e=>e.id).sort((a,b)=>a-b));
  for(const {id,name} of entries){
    const text=catalog.message({id,params:{}});assert.equal(typeof text,'string',name);
    if(id===0)assert.equal(text,'');else if(id!==1){assert.ok(text.length>0,name);assert.doesNotMatch(text,/Unbekannte Maschinenmeldung|\[object Object\]/,name);}
  }
});
test('descriptor parameters are factual, bounded and preserve all 64-bit decimal digits without mutating input',()=>{
  const descriptor=Object.freeze({id:1002,params:Object.freeze({axis:2,slave:4,index:0x8010,subindex:1,sequence:'18446744073709551615',actual:'-9223372036854775808',expected:'9223372036854775807'})});
  const before=JSON.stringify(descriptor),text=catalog.message(descriptor);
  assert.match(text,/Teilnehmer 4 · Z/);assert.match(text,/0x8010:01/);assert.match(text,/Folge 18446744073709551615/);assert.match(text,/-9223372036854775808 \/ 9223372036854775807/);assert.equal(JSON.stringify(descriptor),before);
  assert.match(catalog.message({id:1054,params:{actual:-1,expected:12}}),/−?\-1 \/ 12/);
  assert.match(catalog.message({id:1040,params:{actual:701,expected:700}}),/701 \/ 700 µs/);
  assert.doesNotMatch(catalog.message({id:1054,params:{}}),/undefined|NaN|0 \/|12/);
  const malformed={axis:'Z',slave:-1,index:65536,subindex:300,sequence:'<script>',actual:'18446744073709551616',expected:Infinity};
  assert.equal(catalog.message({id:1054,params:malformed}),catalog.message({id:1054,params:{}}));
});
test('NONE, unknown IDs, child reasons and malformed inputs never turn into native English or object strings',()=>{
  for(const value of [null,undefined,{id:0,params:{}}])assert.equal(catalog.message(value),'');
  assert.equal(catalog.message({id:999999,params:{}}),'Unbekannte Maschinenmeldung · Code 999999');
  assert.match(catalog.message({id:6017,params:{},child_id:4007}),/Echtzeitprüfung.*Bahnvorlauf/);
  for(const value of ['Ethernet PHY link is down',{},[],{id:'1014'},{id:NaN},{id:-1}]){
    const text=catalog.message(value);assert.match(text,/Unbekannte Maschinenmeldung/);assert.doesNotMatch(text,/Ethernet|\[object Object\]/);
  }
  for(const userText of ['Ethernet PHY link is down','T7 Fräser','G1 X10 F100','/GCODE/own-file.nc'])assert.equal(catalog.text(userText,false),userText);
  assert.match(catalog.text('Ethernet PHY link is down',true),/Unbekannte Maschinenmeldung/);
});
test('phase and controller-mode labels are a separate numeric presentation contract',()=>{
  const header=readFileSync(new URL('../../src/firmware/main/p4_messages.h',import.meta.url),'utf8');
  const entries=Array.from(header.matchAll(/P4_PHASE_([A-Z0-9_]+)\s*=\s*(\d+)/g),match=>({name:match[1],id:Number(match[2])}));assert.equal(entries.length,33);
  for(const {id,name} of entries)assert.notEqual(catalog.phase(id),'Phase '+id,name);
  assert.equal(catalog.phase(12),'Laden');assert.equal(catalog.phase(28),'Vorbereiten');assert.equal(catalog.phase(999),'Phase 999');
  for(let mode=0;mode<9;mode++)assert.ok(catalog.mode(mode).length>0);
  assert.equal(catalog.mode(4),'Halten');assert.equal(catalog.mode(999),'Reglermodus 999');assert.equal(catalog.phase(null),'—');
});
test('a program limit diagnostic explains the machine target, bound and source line',()=>{
  assert.equal(catalog.message({id:4008,params:{axis:2,sequence:2,actual:130000000,expected:125000000}}),
    'Z · Programm überschreitet die Fahrgrenze · Zeile 2 · Maschinenziel 130 mm · Obergrenze 125 mm');
  assert.match(catalog.message({id:4008,params:{axis:0,sequence:4,actual:-1500000,expected:0}}),
    /X · .*Zeile 4 · Maschinenziel -1,5 mm · Untergrenze 0 mm/);
});
test('failed boot checks and unexpected WKC values never become progress or a falsely specific missing-packet cause',()=>{
  assert.equal(catalog.message({id:6007,params:{}}),'Startprüfung fehlgeschlagen');
  assert.doesNotMatch(catalog.message({id:6007,params:{}}),/läuft|Vorbereit/);
  for(const id of [1034,1036,1054])for(const actual of [-1,8,13]){
    const text=catalog.message({id,params:{actual,expected:12}});assert.match(text,/weicht vom Sollwert ab/);assert.doesNotMatch(text,/unvollständig/);assert.ok(text.includes(actual+' / 12'));
  }
  assert.equal(catalog.message({id:1007,params:{}}),'Unerwartete Bewegung oder Schrittzähleränderung');
});
test('production prerequisites do not require a synthetic diagnostic while manual diagnostic messages remain specific',()=>{
  for(const id of [20001,21126])assert.doesNotMatch(catalog.message({id,params:{}}),/Echtzeitprüfung|Prüflauf|Shadow|bestandene/i);
  assert.match(catalog.message({id:6009,params:{}}),/Echtzeitprüfung.*läuft/);
  assert.match(catalog.message({id:5003,params:{}}),/virtuelle Echtzeitprüfung/);
});
test('the same central catalog covers every explicit CPU0 diagnostic ID and never ships printf placeholders',()=>{
 const header=readFileSync(new URL('../../src/backend/diagnostic.h',import.meta.url),'utf8'),enumText=header.slice(header.indexOf('typedef enum {'),header.indexOf('} PipNcDiagnosticId;'));
 const entries=Array.from(enumText.matchAll(/PIPNC_DIAG_([A-Z0-9_]+)\s*=\s*(\d+)/g),match=>({name:match[1],id:Number(match[2])})).filter(item=>item.id>0);
 assert.equal(new Set(entries.map(item=>item.id)).size,entries.length);assert.deepEqual(Array.from(catalog.ids).filter(id=>id>=10000),entries.map(item=>item.id).sort((a,b)=>a-b));
 for(const {id,name} of entries){const text=catalog.message({id,params:{}});assert.ok(text.length>0,name);if(id!==10000)assert.doesNotMatch(text,/Unbekannte Diagnose · Code/,name);assert.doesNotMatch(text,/%(?:\.\d+)?(?:z?[sducg]|zu)|\[object Object\]|undefined|NaN/,name);}
});
test('CPU0 diagnostics retain precise field/range, source-line, byte-I/O and allocation facts without mutation',()=>{
 const input={id:10026,params:{resource:2,line:19,axis:2,token:'max_speed',actual:31,minimum:.1,maximum:30,minimum_exclusive:true}},before=structuredClone(input),text=catalog.message(input);
 for(const part of ['Machine.ini','Zeile 19','Z','max_speed','Ist 31 mm/s','> 0,1','≤ 30 mm/s'])assert.ok(text.includes(part),part);assert.deepEqual(input,before);
 const io=catalog.message({id:11020,params:{token:'Machine.tmp',stage:11,result:-1,errno:5,position:'18446744073709551615',got:0,want:4096}});
 for(const part of ['Machine.tmp','Kontrolllesen: zu kurz','Rückgabe -1','Fehlercode 5','Byteposition 18446744073709551615 Byte','Gelesen/geschrieben 0 Byte','Angefordert 4096 Byte'])assert.ok(io.includes(part),part);assert.equal(io.includes('Machine.tmp.tmp'),false);
 const allocation=catalog.message({id:21022,params:{requested:'18446744073709551615',alignment:64,remainder:0,items:8192}});for(const part of ['Speicherbedarf 18446744073709551615 Byte','Ausrichtung 64 Byte','Ausrichtungsrest 0 Byte','Elemente 8192'])assert.ok(allocation.includes(part),part);
 const nc=catalog.message({id:30008,params:{line:4,word:70,token:'F'}});assert.ok(nc.includes('Zeile 4'));assert.ok(nc.includes('Wort F'));
});
test('CPU0 nonfinite observations, missing vs known-zero probes and malformed fields stay factual and safe',()=>{
 assert.match(catalog.message({id:10023,params:{axis:0,actual_kind:1}}),/X.*Ist keine Zahl/);
 assert.match(catalog.message({id:10026,params:{token:'max_speed',actual_kind:2}}),/Ist \+∞ mm\/s/);
 const probes=catalog.message({id:12007,params:{tmp_result:-1,tmp_errno:2,tmp_type:1,bak_result:0,bak_errno:0,bak_type:2}});assert.match(probes,/Temporäre Datei: fehlt, Rückgabe -1, Fehlercode 2/);assert.match(probes,/Sicherung: Datei, Rückgabe 0, Fehlercode 0/);
 const empty=catalog.message({id:12007,params:{}});assert.doesNotMatch(empty,/Rückgabe|Fehlercode|Temporäre Datei:/);
 const malformed={actual_kind:{toString:null,valueOf:null},token:'__proto__',actual:{},line:[],word:'F',resource:{},tmp_type:{},requested:'18446744073709551616'};
 assert.doesNotThrow(()=>catalog.message({id:10026,params:malformed}));assert.doesNotMatch(catalog.message({id:10026,params:malformed}),/\[object Object\]|NaN|undefined|Ist |Speicherbedarf/);
 const technical=catalog.message({id:30007,params:{line:0,token:'<script>\nG123',context:'source'}});assert.ok(technical.includes('<script>\\x0aG123'));assert.equal(technical.includes('Zeile 0'),false);
});
