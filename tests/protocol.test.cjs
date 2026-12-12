const {test}=require('node:test');
const assert=require('node:assert/strict');
const {fixture}=require('./bridge-fixture.cjs');

test('v2 restores a single ordered snapshot and resets the sequence after reconnect',async()=>{
 const f=fixture({protocol:2});
 try{
  await f.open();
  const snap=f.sent.find(m=>m.type==='snapshot');
  assert.equal(snap.seq,1);
  assert.equal(snap.items[0].type,'track');
  assert.equal(snap.items.find(m=>m.type==='clock').songId,snap.items[0].id);
  assert.deepEqual(snap.items.slice(-3).map(m=>m.type),['style','background','window']);
  f.emitTimeline(12000);
  assert.ok(f.sent.at(-1).seq>1);
  f.closeSocket({code:1006});f.advance(1500);
  await new Promise(setImmediate);
  const snapshots=f.sent.filter(m=>m.type==='snapshot');
  assert.equal(snapshots.length,2);assert.equal(snapshots[1].seq,1);
  assert.equal(snapshots[1].items.find(m=>m.type==='clock').seekRequest,0);
 }finally{f.dispose();}
});
test('v2 reduces continuous progress traffic but retains correction, pause and seek',async()=>{
 const f=fixture({protocol:2});
 try{
  await f.open();f.emitTimeline(20000);
  const start=f.sent.length;
  for(let n=1;n<=20;n++){f.advance(50);f.emitTimeline(20000+n*50);}
  const clocks=f.sent.slice(start).filter(m=>m.type==='clock');
  assert.equal(clocks.length,1);assert.equal(clocks[0].position,21000);
  f.advance(50);f.emitTimeline(21059);
  assert.equal(f.sent.at(-1).position,21059);
  f.emitPlay('Paused');assert.equal(f.sent.at(-1).playing,false);
  f.seek(32000,4);assert.equal(f.sent.at(-1).seekState,'pending');
  f.emitTimeline(32000,'Paused');assert.equal(f.sent.at(-1).seekState,'confirmed');
  f.advance(21000);
  assert.equal(f.sent.filter(m=>m.type==='ping').length,2);
 }finally{f.dispose();}
});
test('legacy host keeps the existing message contract without seq or snapshot',async()=>{
 const f=fixture();
 try{
  await f.open();f.emitTimeline(12345);
  assert.ok(f.sent.some(m=>m.type==='clock'));
  assert.ok(f.sent.every(m=>!('seq' in m)&&m.type!=='snapshot'));
 }finally{f.dispose();}
});
