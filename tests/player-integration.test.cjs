const {test}=require('node:test'),assert=require('node:assert/strict');
const {fixture}=require('./bridge-fixture.cjs');
test('real adapter drives the widget without InfLink; stale events, seeks and unload are isolated',async()=>{
 const f=fixture({actualPlayer:true});
 const emit=(name,...args)=>{for(const fn of [...f.nativeEvents.get('audioplayer.'+name)??[]])fn(...args);};
 try{
  assert.equal(f.context.InfLinkApi,undefined);await f.open();assert.ok(f.diagnostics().positionMs>=10000&&f.diagnostics().positionMs<11000);assert.equal(f.diagnostics().songId,'local-a');
  emit('PlayState','old-song','end',4);assert.equal(f.diagnostics().playing,true);
  emit('PlayState','local-a','pause',2);assert.equal(f.diagnostics().playing,false);
  f.seek(50000);assert.equal(f.diagnostics().positionMs,10000);assert.equal(f.seeks.at(-1),50000);
  emit('Seek','local-a','seek',0,50);assert.equal(f.diagnostics().positionMs,50000);assert.equal(f.diagnostics().seekPending,false);
  f.setInfo({...f.info(),trackId:'local-b',ncmId:456});emit('PlayProgress','local-a',70);assert.equal(f.diagnostics().songId,'local-b');assert.equal(f.diagnostics().valid,false);
  emit('PlayProgress','local-b',3);assert.equal(f.diagnostics().positionMs,3000);
  const foreign=()=>{};f.nativeEvents.get('audioplayer.PlayProgress').add(foreign);f.dispose();assert.deepEqual([...f.nativeEvents.get('audioplayer.PlayProgress')],[foreign]);
 }finally{f.dispose();}
});

// The bundled plugin must leave native event names free until the first seek
// initializes playback, then acquire progress through its normal sampling loop.
test('fresh player can seek from the widget before original playback starts',async()=>{
 const f=fixture({actualPlayer:true,coldPlayer:true});
 const emit=(name,...args)=>{for(const fn of [...f.nativeEvents.get('audioplayer.'+name)??[]])fn(...args);};
 try{
  await f.open();assert.equal(f.nativeEvents.size,0);assert.equal(f.diagnostics().playing,false);
  f.seek(50000);assert.deepEqual(f.seeks,[50000]);assert.equal(f.nativeInitializations(),1);
  f.advance(1000);emit('Seek','local-a','seek',0,50);emit('PlayState','local-a','play',1);
  assert.equal(f.diagnostics().seekPending,false);assert.equal(f.diagnostics().positionMs,50000);
  emit('PlayProgress','local-a',51);assert.equal(f.diagnostics().positionMs,51000);assert.equal(f.diagnostics().valid,true);
  f.configControl('miniLyrics-close').onclick();
  await f.open();emit('PlayProgress','local-a',52);assert.equal(f.diagnostics().positionMs,52000);
  assert.equal(f.nativeInitializations(),1);
 }finally{f.dispose();}
});

const emitNative=(f,name,...args)=>{for(const fn of [...f.nativeEvents.get('audioplayer.'+name)??[]])fn(...args);};

test('widget recovers immediately from a missed synchronous first seek without a state notification',async()=>{
 const f=fixture({actualPlayer:true,coldPlayer:true});try{
  await f.open();assert.equal(f.diagnostics().valid,false);assert.equal(f.diagnostics().playerFresh,false);
  f.setSeek(target=>f.emitNativeSeek(target/1000,'early','local-a'));f.seek(50000);
  assert.equal(f.diagnostics().seekPending,true);assert.equal(f.diagnostics().playerDiagnostics.lastAcceptedSeekAt,null);
  emitNative(f,'PlayProgress','local-a',51);
  assert.equal(f.diagnostics().seekPending,false);assert.equal(f.diagnostics().positionMs,51000);assert.equal(f.diagnostics().valid,true);
  assert.equal(f.diagnostics().playerDiagnostics.hasActualProgress,true);assert.deepEqual(f.controls,['play']);
 }finally{f.dispose();}
});

test('a missed acknowledgement with no later authoritative progress times out honestly',async()=>{
 const f=fixture({actualPlayer:true,coldPlayer:true});try{
  await f.open();f.setSeek(target=>f.emitNativeSeek(target/1000,'early','local-a'));f.seek(50000);f.advance(2600);
  const d=f.diagnostics();assert.equal(d.seekPending,false);assert.equal(d.valid,false);assert.equal(d.playerDiagnostics.hasActualProgress,false);
  assert.equal(f.sent.some(m=>m.type==='clock'&&m.seekState==='confirmed'),false);assert.match(d.status,/跳转未确认/);assert.match(d.status,/等待实际进度/);
 }finally{f.dispose();}
});

test('restored position cannot confirm a pending seek; equal actual progress can validate it later',async()=>{
 const f=fixture();try{
  await f.open();f.seek(50000);const notify=f.apiEvents.get('timelineUpdate');
  notify({detail:{songId:'local-a',currentTime:50000,totalTime:90000,sequence:1,source:'restore'}});
  assert.equal(f.diagnostics().seekPending,true);assert.equal(f.diagnostics().valid,false);
  notify({detail:{songId:'local-a',currentTime:50000,totalTime:90000,sequence:2,source:'progress'}});
  assert.equal(f.diagnostics().seekPending,false);assert.equal(f.diagnostics().valid,true);
 }finally{f.dispose();}
});

test('settings distinguish initialization, filtered progress and a stalled stream',async()=>{
 const f=fixture({actualPlayer:true,coldPlayer:true});try{
  await f.open();const status=f.configControl('miniLyrics-status');assert.match(status.textContent,/等待播放器初始化/);
  f.seek(50000);f.advance(1000);assert.match(status.textContent,/等待实际播放进度/);
  emitNative(f,'PlayProgress','old-song',50);f.advance(1000);assert.match(status.textContent,/收到进度但未接受/);
  emitNative(f,'PlayState','local-a','play',1);emitNative(f,'PlayProgress','local-a',51);assert.match(status.textContent,/进度正常/);
  f.advance(5000);assert.match(status.textContent,/播放进度已中断/);assert.equal(f.diagnostics().playerDiagnostics.progressAgeMs,5000);
 }finally{f.dispose();}
});
test('superseding external native Seek during cold-start startup clears seekPending immediately',async()=>{
 const f=fixture({actualPlayer:true,coldPlayer:true,deferStartup:true});try{
  await f.open();f.seek(50000);assert.equal(f.diagnostics().seekPending,true);
  f.completeNativeStartup();f.advance(1000);
  emitNative(f,'Seek','local-a','external-seek',0,15);
  assert.equal(f.diagnostics().seekPending,false);
  assert.equal(f.diagnostics().positionMs,15000);
 }finally{f.dispose();}
});
test('new native progress at the exact stalled position recovers the clock',async()=>{
 const f=fixture({actualPlayer:true});try{
  await f.open();
  emitNative(f,'PlayProgress','local-a',10);
  assert.equal(f.diagnostics().valid,true);assert.equal(f.diagnostics().positionMs,10000);
  f.advance(5000);
  assert.equal(f.diagnostics().valid,false);
  emitNative(f,'PlayProgress','local-a',10);
  assert.equal(f.diagnostics().valid,true);assert.equal(f.diagnostics().positionMs,10000);
 }finally{f.dispose();}
});
test('late acknowledgement from a replaced seek does not confirm or cancel the newer seek',async()=>{
 const f=fixture({actualPlayer:true});try{
  await f.open();
  f.seek(30000,1);f.seek(45000,2);
  emitNative(f,'Seek','local-a','s1',0,30);
  assert.equal(f.diagnostics().seekPending,true);
  assert.equal(f.diagnostics().positionMs,30000);
  let lastClock=f.sent.filter(m=>m.type==='clock').at(-1);
  assert.equal(lastClock.seekRequest,2);assert.equal(lastClock.seekState,'pending');
  emitNative(f,'Seek','local-a','s2',0,45);
  assert.equal(f.diagnostics().seekPending,false);
  assert.equal(f.diagnostics().positionMs,45000);
  lastClock=f.sent.filter(m=>m.type==='clock').at(-1);
  assert.equal(lastClock.seekRequest,2);assert.equal(lastClock.seekState,'confirmed');

  f.seek(30000,3);f.seek(45000,4);
  emitNative(f,'Seek','local-a','s3',0,30);
  assert.equal(f.diagnostics().seekPending,true);
  f.advance(2600);
  assert.equal(f.diagnostics().seekPending,false);
  lastClock=f.sent.filter(m=>m.type==='clock').at(-1);
  assert.equal(lastClock.seekRequest,4);assert.equal(lastClock.seekState,'failed');
 }finally{f.dispose();}
});

test('reopening after retry exhaustion rebinds each native event once and restores cached lyrics',async()=>{
 let offline=false;
 const f=fixture({actualPlayer:true,socketBehavior:()=>offline?'refuse':null});
 const checkBindings=count=>{
  for(const event of ['PlayProgress','Seek','PlayState'])
   assert.equal(f.nativeEvents.get('audioplayer.'+event)?.size,count,event);
 };
 try{
  await f.open();await new Promise(setImmediate);checkBindings(1);
  offline=true;f.closeSocket();
  for(let i=0;i<10;i++){f.advance(i?2000:1000);await new Promise(setImmediate);}
  checkBindings(0);
  const before=f.sent.length,requests=f.lyricRequests.length;
  offline=false;await f.open();await new Promise(setImmediate);checkBindings(1);
  assert.equal(f.launches.length,1);
  assert.equal(f.lyricRequests.length,requests);
  assert.ok(f.sent.slice(before).some(m=>m.type==='lyrics'&&m.songId==='local-a'&&m.lines.length));
 }finally{f.dispose();}
});

test('control flow bundle: first seek starts normally and bootstrap progress cannot confirm the target',async()=>{
 const f=fixture({actualPlayer:true,coldPlayer:true});try{
  await f.open();f.setSeek(ms=>f.emitNativeSeek(ms/1000,'seek','local-a'));
  f.seek(50000);assert.deepEqual(f.controls,['play']);assert.equal(f.nativeInitializations(),1);assert.equal(f.diagnostics().seekPending,true);
  emitNative(f,'PlayProgress','local-a',0);assert.equal(f.diagnostics().seekPending,true,'initial playback position is not seek confirmation');
  await Promise.resolve();assert.equal(f.diagnostics().seekPending,false);assert.equal(f.diagnostics().positionMs,50000);
  emitNative(f,'PlayProgress','local-a',51);assert.equal(f.diagnostics().positionMs,51000);assert.equal(f.diagnostics().valid,true);
 }finally{f.dispose();}
});

test('control flow bundle: toggle uses the original state and loaded paused seeks stay paused',async()=>{
 const f=fixture({actualPlayer:true});try{
  await f.open();emitNative(f,'PlayState','local-a','pause',2);assert.equal(f.diagnostics().playing,false);
  f.command('play');assert.deepEqual(f.controls,['pause'],'the original model decides while the widget has a stale pause flag');
  f.setSeek(ms=>f.emitNativeSeek(ms/1000,'seek','local-a'));f.seek(30000);
  assert.deepEqual(f.controls,['pause']);assert.equal(f.diagnostics().playing,false);assert.equal(f.diagnostics().positionMs,30000);
 }finally{f.dispose();}
});

test('control flow bundle: close cancels a startup follow-up before delayed initialization finishes',async()=>{
 const f=fixture({actualPlayer:true,coldPlayer:true,deferStartup:true});try{
  await f.open();f.seek(50000);assert.equal(f.diagnostics().seekPending,true);assert.deepEqual(f.seeks,[]);
  f.configControl('miniLyrics-close').onclick();f.completeNativeStartup();await Promise.resolve();
  assert.deepEqual(f.seeks,[50000],'only the original queued startup position is applied; no later MiniLyrics seek');
 }finally{f.dispose();}
});
