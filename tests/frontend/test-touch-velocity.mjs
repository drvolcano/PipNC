// Signed velocity sampling only. No DOM, sockets, devices or dependencies.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext,Script} from 'node:vm';

const source=readFileSync(new URL('../../src/frontend/pages/touch/page.js',import.meta.url),'utf8');
new Script(source);
const marker=source.indexOf('// Touch page DOM');
assert.ok(marker>0);
const sandbox={window:{}};
runInNewContext(source.slice(0,marker),sandbox);
const {VelocityStroke}=sandbox.window.PipNcTouchModel;
const close=(actual,expected)=>assert.ok(Math.abs(actual-expected)<1e-10,`${actual} != ${expected}`);
let count=0;
const test=(name,run)=>{try{run();count++;}catch(error){error.message=name+': '+error.message;throw error;}};

test('a stationary touch supplies explicit zero velocity with the current ticket',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');
  const packet=stroke.packet(25,'current');
  assert.equal(packet.velocity_mm_s,0);assert.equal(packet.delta_mm,0);assert.equal(packet.ticket,'current');
  assert.equal(packet.age_ms,0);assert.equal('displacement_mm' in packet,false);
});
test('invalid multiplier scales cannot create a stroke',()=>{
  for(const scale of [0,-1,NaN,Infinity])assert.throws(()=>new VelocityStroke(scale,100,0,'start'),/Auflösung/);
});
test('upward movement produces positive speed from raw elapsed sample time',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');
  stroke.move(90,30,'sample',10);const packet=stroke.packet(35,'newer');
  close(packet.velocity_mm_s,5);close(packet.delta_mm,.1);assert.equal(packet.dt_ms,20);
  assert.equal(packet.age_ms,15);assert.equal(packet.ticket,'newer');
});
test('downward movement produces negative speed',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');stroke.move(110,20,'sample');
  close(stroke.packet(25,'current').velocity_mm_s,-5);
});
test('a delayed pointerdown anchors velocity to its raw timestamp',()=>{
  const stroke=new VelocityStroke(.01,100,40,'start',40);
  stroke.move(99,50,'sample',40);const packet=stroke.packet(55,'current');
  close(packet.velocity_mm_s,1);assert.equal(packet.dt_ms,10);assert.equal(packet.age_ms,45);
});
test('a batch combines signed distance and raw elapsed intervals',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');
  stroke.move(95,10,'first',5);stroke.move(90,25,'second',5);
  const packet=stroke.packet(30,'current');
  close(packet.delta_mm,.1);close(packet.velocity_mm_s,5);assert.equal(packet.dt_ms,20);
  assert.equal(packet.ticket,'current');assert.equal(packet.age_ms,25);
});
test('opposite samples in one batch produce their signed net speed',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');
  stroke.move(90,10,'first');stroke.move(94,20,'second');
  close(stroke.packet(25,'current').velocity_mm_s,3);
});
test('equal opposite samples produce zero instead of retaining the prior direction',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');
  stroke.move(90,10,'first');stroke.move(100,20,'second');
  assert.equal(stroke.packet(25,'current').velocity_mm_s,0);
});
test('a short repeat uses the current channel grant while preserving increasing raw age',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');stroke.move(90,20,'sample');
  const first=stroke.packet(25,'current-a'),repeat=stroke.packet(40,'current-b');
  close(repeat.velocity_mm_s,first.velocity_mm_s);assert.equal(first.ticket,'current-a');assert.equal(repeat.ticket,'current-b');
  assert.equal(first.age_ms,5);assert.equal(repeat.age_ms,20);
});
test('a backward repeat time cannot emit negative-age nonzero speed',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');stroke.move(90,20,'sample');stroke.packet(25,'current');
  const packet=stroke.packet(10,'fresh');assert.equal(packet.velocity_mm_s,0);assert.equal(packet.age_ms,0);
  assert.equal(packet.ticket,'fresh');
});
test('at seventy-five milliseconds without a fresh sample velocity becomes zero with a current ticket',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');stroke.move(90,20,'sample');stroke.packet(25,'old-current');
  const packet=stroke.packet(95,'fresh-current');
  assert.equal(packet.velocity_mm_s,0);assert.equal(packet.ticket,'fresh-current');assert.equal(packet.age_ms,0);
});
test('samples between forty and seventy-five milliseconds old receive new grants without becoming younger',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');stroke.move(90,20,'sample');stroke.packet(25,'current');
  for(const now of [60,94]){
    const packet=stroke.packet(now,'new-current');assert.equal(packet.velocity_mm_s,5);
    assert.equal(packet.ticket,'new-current');assert.equal(packet.age_ms,now-20);
  }
});
test('steady fifty-millisecond raw samples do not alternate speed and zero at twenty-five-millisecond flushes',()=>{
  const stroke=new VelocityStroke(.1,250,0,'start');let y=250;const packets=[];
  for(let time=5;time<=200;time+=5){
    if(time===10||(time>10&&(time-10)%50===0)){
      y-=time===10?1:5;stroke.move(y,time,'sample-'+time);
    }
    if(time%25===0)packets.push(stroke.packet(time,'current-'+time));
  }
  assert.equal(packets.length,8);
  for(const packet of packets){close(packet.velocity_mm_s,10);assert.match(packet.ticket,/^(sample|current)-/);assert.ok(packet.age_ms<=80);}
});
test('dirty and repeated samples use current grants while preserving raw sample age',()=>{
  const stroke=new VelocityStroke(.01,100,0,'issued-0');stroke.move(91,45,'issued-0');
  const captured=stroke.packet(50,'issued-50');assert.equal(captured.ticket,'issued-50');assert.equal(captured.age_ms,5);
  const repeat=stroke.packet(100,'issued-100');assert.equal(repeat.ticket,'issued-100');assert.equal(repeat.age_ms,55);
  close(repeat.velocity_mm_s,captured.velocity_mm_s);
  assert.ok((100-Number(repeat.ticket.split('-')[1]))+repeat.age_ms<=150);
});
test('jittery intervals up to seventy milliseconds keep steady speed within the ticket-plus-raw-age budget',()=>{
  const stroke=new VelocityStroke(.1,250,0,'issued-0');let y=250,lastSample=0;const packets=[];
  for(let time=5;time<=300;time+=5){
    if([45,115,165,230,285].includes(time)){
      y-=(time-lastSample)*.1;lastSample=time;stroke.move(y,time,'issued-'+(Math.floor(time/50)*50));
    }
    if(time%25===0){const packet=stroke.packet(time,'issued-'+(Math.floor(time/50)*50));if(time>=50)packets.push([time,packet]);}
  }
  assert.equal(packets.length,11);
  for(const [time,packet] of packets){
    close(packet.velocity_mm_s,10);assert.ok(packet.age_ms<=80);
    assert.ok(time-Number(packet.ticket.split('-')[1])+packet.age_ms<=150);
  }
});
test('a repeat without a valid current channel grant cannot emit latched motion',()=>{
  for(const ticket of ['',null,42]){
    const stroke=new VelocityStroke(.01,100,0,'sample');stroke.move(90,20,'sample');stroke.packet(25,'current');
    assert.equal(stroke.packet(40,ticket),null);
    assert.equal(stroke.packet(50,'new-grant').velocity_mm_s,0);
  }
});
test('the first-sample eighty millisecond age limit also bounds a recent last sample',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');
  stroke.move(90,10,'first');stroke.move(80,60,'last');stroke.packet(70,'current');
  assert.notEqual(stroke.packet(85,'current-2').velocity_mm_s,0);
  const expired=stroke.packet(95,'fresh');assert.equal(expired.velocity_mm_s,0);assert.equal(expired.ticket,'fresh');
});
test('a stale dirty batch becomes a fresh zero rather than a delayed movement',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');stroke.move(90,10,'sample');
  const packet=stroke.packet(91,'fresh');assert.equal(packet.velocity_mm_s,0);assert.equal(packet.ticket,'fresh');
});
test('out-of-order raw timestamps are rejected even when processing time increases',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');stroke.move(90,50,'sample-a');stroke.packet(55,'current');
  assert.equal(stroke.move(80,60,'sample-b',20),false);
  assert.equal(stroke.packet(65,'fresh').velocity_mm_s,0);
});
test('invalid or browser-delayed samples clear a previously nonzero velocity',()=>{
  for(const [y,age] of [[80,81],[NaN,0],[Infinity,0],[80,-1]]){
    const stroke=new VelocityStroke(.01,100,0,'start');stroke.move(90,10,'sample');stroke.packet(15,'current');
    assert.equal(stroke.move(y,20,'bad',age),false);
    assert.equal(stroke.packet(25,'fresh').velocity_mm_s,0);
  }
});
test('fresh motion after a zero uses only the new interval and distance',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');stroke.move(90,20,'first');stroke.packet(25,'current');
  stroke.packet(100,'zero');stroke.move(88,120,'fresh');
  const packet=stroke.packet(125,'current-2');close(packet.delta_mm,.02);close(packet.velocity_mm_s,.2);
});
test('all multipliers scale speed without using device pixels',()=>{
  for(const factor of [1,10,100]){
    const stroke=new VelocityStroke(.001*factor,100,0,'start');stroke.move(90,20,'sample');
    close(stroke.packet(25,'current').velocity_mm_s,.5*factor);
  }
});
test('finite coordinate and scaling overflow cannot create infinite speed',()=>{
  for(const [scale,start,end] of [[.01,1e308,-1e308],[Number.MAX_VALUE,0,-2]]){
    const stroke=new VelocityStroke(scale,start,0,'start');
    assert.equal(stroke.move(end,10,'sample'),false);assert.equal(stroke.packet(25,'fresh').velocity_mm_s,0);
  }
});
test('no usable current ticket means no manufactured fallback zero command',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');
  for(const ticket of ['',null,42])assert.equal(stroke.packet(25,ticket),null);
});
test('ending the velocity stroke permanently suppresses movement and zero packets',()=>{
  const stroke=new VelocityStroke(.01,100,0,'start');stroke.move(90,10,'sample');stroke.end();
  assert.equal(stroke.packet(25,'fresh'),null);assert.equal(stroke.move(80,30,'sample-b'),false);
});

test('a dirty sample cannot send movement without a usable current grant',()=>{const stroke=new VelocityStroke(.01,100,0,'old');stroke.move(90,20,'old');assert.equal(stroke.packet(25,null),null);assert.equal(stroke.packet(50,'new').velocity_mm_s,0);});
console.log(`${count} touch velocity packet tests passed.`);
export {count};
