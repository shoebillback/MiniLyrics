// Pass actual plugin WebSocket payloads to the production C++ receiver without TCP.
const {fixture}=require('./bridge-fixture.cjs');
const {spawnSync}=require('node:child_process');
const assert=require('node:assert/strict');
async function replay(protocol){
 const f=fixture({protocol});
 try{
  await f.open();
  f.emitTimeline(24500);
  f.emitPlay('Paused');
  // The fixture emulates the negotiated response. A v1 sender did not
  // advertise protocol support. Reproduce its hello when testing the new host.
  const messages=f.sent.map(({token,...payload})=>{
   if(protocol===1&&payload.type==='hello')delete payload.protocol;
   return JSON.stringify(payload);
  });
  const child=spawnSync(process.argv[2],[process.argv[3],'replay'],{
   input:messages.join('\n')+'\n',encoding:'utf8',windowsHide:true,timeout:15000
  });
  assert.equal(child.status,0,child.stderr||String(child.error));
  const state=JSON.parse(child.stdout.trim());
  assert.equal(state.protocol,protocol);
  assert.equal(state.songId,'local-a');
  assert.equal(state.lyricCount,2);
  assert.equal(state.clockValid,true);
  assert.equal(state.positionMs,24500);
  assert.equal(state.playing,false);
  console.log('PASS: JS to native session replay v'+protocol);
 }finally{f.dispose();}
}
replay(1).then(()=>replay(2)).catch(error=>{console.error(error);process.exitCode=1;});
