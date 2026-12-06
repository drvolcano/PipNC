import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {runInNewContext} from 'node:vm';

const read=path=>readFileSync(new URL(path,import.meta.url),'utf8');
const layout=read('../../src/firmware/main/p4_hmi_layout.def');
const offsets=Object.fromEntries([...layout.matchAll(/P4_HMI_OFFSET\((\w+), (\d+)\)/g)].map(([,name,value])=>[name,Number(value)]));
const permissions=[...layout.matchAll(/P4_HMI_PERMISSION\(\w+, (\w+)\)/g)].map(([,name])=>name);
const version=read('../../src/firmware/CMakeLists.txt').match(/VERSION (\d+)\.(\d+)\.(\d+)[)]/).slice(1).map(Number);
const codec=runInNewContext(read('../../src/frontend/hmi.js').replace('__PIPNC_HMI_LAYOUT__',JSON.stringify({version,offsets,permissions}))+'\nPipNcHmi',
  {TextEncoder,TextDecoder,Uint8Array,DataView});
const object=value=>JSON.parse(JSON.stringify(value));

test('version bytes are checked before reading an unknown payload',()=>{
  const header=Uint8Array.of(...version,2);
  assert.throws(()=>codec.decode(header,false),/Versionsprüfung fehlt/);
  header[2]^=1;
  assert.deepEqual(object(codec.decode(header,false)),{type:'version_mismatch'});
  const hello=Uint8Array.of(...version,1,1,0,0,0,0,0,0,0,0);
  assert.deepEqual(object(codec.decode(hello,false)),{type:'hello',epoch:'p4-0000000000000001'});
  hello[12]=1;
  assert.deepEqual(object(codec.decode(hello,false)),{type:'version_mismatch'});
});

test('fixed HMI image restores exact relative increments, flags and permissions',()=>{
  const message={type:'state',controller:{diagnostics:{primary:{}}},program:{}};
  const extension=codec.encode(message).subarray(4);
  const bytes=new Uint8Array(4+offsets.STATUS_SIZE+extension.length);
  const view=new DataView(bytes.buffer,4,offsets.STATUS_SIZE);
  bytes.set([...version,2]);bytes.set(extension,4+offsets.STATUS_SIZE);
  view.setBigInt64(offsets.POSITION,-9007199254740993n,true);
  view.setBigInt64(offsets.WORK_OFFSET,-9007199254740995n,true);
  view.setUint32(offsets.COUNTS_PER_MM,100,true);
  view.setUint8(offsets.FLAGS,0x77);view.setUint8(offsets.REFERENCED,1);
  view.setUint8(offsets.STEP,3);view.setUint8(offsets.PROGRESS,48);
  view.setUint8(offsets.DIRECTION_BLOCKS,0b00010010);
  view.setUint8(offsets.JOG_MASK,3);
  view.setUint32(offsets.PERMISSIONS,1<<permissions.indexOf('network_save'),true);
  view.setUint16(offsets.REASONS,1234,true);
  const state=codec.decode(bytes);
  assert.equal(state.relative.X,0.02);
  assert.equal(state.absolute.Y,null);
  assert.equal(state.can_control,true);
  assert.equal(state.busy,false);
  assert.equal(state.spindle,true);
  assert.equal(state.coolant,true);
  assert.equal(state.referenced.X,true);
  assert.equal(state.program.progress_percent,48);
  assert.equal(state.controller.diagnostics.primary.step,3);
  assert.equal(state.direction_block_mask,0b00010010);
  assert.equal(state.jog_mask,3);
  assert.equal(state.controller.permissions.home.reason.id,1234);
  assert.equal(state.controller.permissions.network_save.allowed,true);
  assert.throws(()=>codec.decode(bytes.subarray(0,bytes.length-1)));
});

test('fixed handwheel sample keeps full precision and both contacts',()=>{
  const message={type:'command',action:'touch_delta',id:9007199254740991,controller_epoch:'p4-f012456789123456',
    sequence:18,age_ms:1.2916,token:'19'.repeat(16),ticket:'af'.repeat(16),velocity_mm_s:-3.125,displacement_mm:0.123456};
  const bytes=codec.encode(message),view=new DataView(bytes.buffer);
  assert.equal(bytes.length,80);
  assert.deepEqual([...bytes.slice(0,4)],[...version,4]);
  assert.equal(view.getBigUint64(4,true),0xf012456789123456n);
  assert.equal(view.getBigUint64(12,true),BigInt(message.id));
  assert.equal(view.getUint32(20,true),18);
  assert.equal(view.getFloat64(24,true),message.age_ms);
  assert.deepEqual([...bytes.slice(32,64)],[...Array(16).fill(0x19),...Array(16).fill(0xaf)]);
  assert.equal(view.getFloat64(64,true),message.velocity_mm_s);
  assert.equal(view.getFloat64(72,true),message.displacement_mm);
  delete message.displacement_mm;
  const speed=codec.encode(message);
  assert.equal(speed.length,72);
  assert.deepEqual([...speed],[...bytes.subarray(0,72)]);
  delete message.velocity_mm_s;
  const xy=codec.encode({...message,velocity_x_mm_s:-1.125,velocity_y_mm_s:3.375});
  assert.equal(xy.length,80);
  assert.deepEqual([...xy.slice(0,4)],[...version,5]);
  assert.equal(new DataView(xy.buffer).getFloat64(64,true),-1.125);
  assert.equal(new DataView(xy.buffer).getFloat64(72,true),3.375);
});

test('variable binary HTTP body preserves a large UTF-8 G-code source',()=>{
  const source='(Fräser Ø2)\r\nG1 X-3.125\r\n'.repeat(4096);
  const message={type:'request',action:'program_save',data:{name:'ä.nc',source},id:'request-1'};
  const packet=codec.encode(message);
  assert.deepEqual(object(codec.decode(packet)),message);
  assert.throws(()=>codec.decode(Uint8Array.from([...packet,0])),/Ungültiges Telegramm/);
});
