const {test}=require('node:test'),assert=require('node:assert/strict');
const {fixture,findControl}=require('./bridge-fixture.cjs');

function windowControls(f){
 const root=f.config();
 const translation=findControl(root,'miniLyrics-window-translation');
 const top=findControl(root,'miniLyrics-window-top');
 const fps=findControl(root,'miniLyrics-window-fps');
 const section=title=>root.children.find(node=>node.tagName==='section'&&node.children[0].textContent===title);
 assert.equal(findControl(section('歌词'),translation.id),translation);
 assert.equal(findControl(section('小窗'),top.id),top);
 assert.equal(findControl(section('小窗'),fps.id),fps);
 const rateRow=section('小窗').children.find(row=>findControl(row,fps.id));
 const buttons=rateRow.children[1].children[1].children;
 assert.deepEqual(buttons.map(button=>button.textContent),['30 FPS','60 FPS']);
 return {translation,top,fps,buttons};
}
const messages=f=>f.sent.filter(message=>message.type==='window');
function assertValues(f,controls,translation,top,fps){
 const diagnostics=f.diagnostics();
 assert.deepEqual([diagnostics.translation,diagnostics.top,diagnostics.fps],[translation,top,fps]);
 assert.deepEqual([controls.translation.checked,controls.top.checked,controls.fps.value],[translation,top,String(fps)]);
 assert.deepEqual(controls.buttons.map(button=>button.attributes['aria-pressed']),
  [String(fps===30),String(fps===60)]);
}
function assertSaved(f,translation,top,fps){
 assert.deepEqual([f.savedConfig.windowTranslation,f.savedConfig.windowTop,f.savedConfig.windowFps],
  [translation,top,fps]);
}
function toggle(input,value){input.checked=value;input.onchange();}

test('an unconfigured plugin queries the host and adopts its saved settings in place',async()=>{
 const f=fixture();
 try{
  const controls=windowControls(f);
  assertValues(f,controls,true,true,60);
  assertSaved(f,undefined,undefined,undefined);
  await f.open();
  assert.deepEqual(messages(f),[{type:'window'}]);
  f.hostMessage({type:'window-state',translation:false,top:false,fps:30});
  assertValues(f,controls,false,false,30);
  assertSaved(f,false,false,30);
  f.hostMessage({type:'window-state',translation:true,top:true,fps:30});
  assertValues(f,controls,true,true,30);
  assertSaved(f,true,true,30);
  assert.deepEqual(messages(f),[{type:'window'}],'host state does not echo a command back');
 }finally{f.dispose();}
});

test('offline edits persist, live edits send immediately, and settings survive reconnect and reload',async()=>{
 const f=fixture();
 try{
  const controls=windowControls(f);
  toggle(controls.translation,false);
  toggle(controls.top,false);
  controls.buttons[0].onclick();
  assertSaved(f,false,false,30);
  assert.deepEqual(messages(f),[]);
  await f.open();
  assert.deepEqual(messages(f),[{type:'window',translation:false,top:false,fps:30}]);
  toggle(controls.translation,true);
  assert.deepEqual(f.sent.at(-1),{type:'window',translation:true});
  toggle(controls.top,true);
  assert.deepEqual(f.sent.at(-1),{type:'window',top:true});
  controls.buttons[1].onclick();
  assert.deepEqual(f.sent.at(-1),{type:'window',fps:60});
  f.hostMessage({type:'window-state',translation:true,top:true,fps:60});
  assertValues(f,controls,true,true,60);
  assertSaved(f,true,true,60);
  f.closeSocket();
  await f.open();
  assert.equal(messages(f).length,5);
  assert.deepEqual(messages(f).at(-1),{type:'window',translation:true,top:true,fps:60});
 }finally{f.dispose();}
 const restored=fixture({config:f.savedConfig,storage:f.storage});
 try{
  assertValues(restored,windowControls(restored),true,true,60);
  await restored.open();
  assert.deepEqual(messages(restored),[{type:'window',translation:true,top:true,fps:60}]);
 }finally{restored.dispose();}
});

test('invalid settings fall back for display and only valid saved fields are sent',async()=>{
 const f=fixture({config:{windowTranslation:'false',windowTop:1,windowFps:45}});
 try{
  const controls=windowControls(f);
  assertValues(f,controls,true,true,60);
  await f.open();
  assert.deepEqual(messages(f),[{type:'window'}]);
  f.hostMessage({type:'window-state',translation:1,top:'false',fps:'30'});
  assertValues(f,controls,true,true,60);
  assertSaved(f,'false',1,45);
 }finally{f.dispose();}
 const partial=fixture({config:{windowTranslation:false,windowFps:'30'}});
 try{
  assertValues(partial,windowControls(partial),false,true,60);
  await partial.open();
  assert.deepEqual(messages(partial),[{type:'window',translation:false}]);
 }finally{partial.dispose();}
});

test('configuration write failures still allow live edits and host-initiated updates',async()=>{
 const f=fixture();
 try{
  const controls=windowControls(f);
  await f.open();
  const warnings=[];
  f.context.console={...console,warn:(...args)=>warnings.push(args)};
  f.context.plugin.setConfig=()=>{throw Error('settings storage failure');};
  toggle(controls.translation,false);
  toggle(controls.top,false);
  controls.buttons[0].onclick();
  assert.deepEqual(messages(f).slice(1),[{type:'window',translation:false},{type:'window',top:false},{type:'window',fps:30}]);
  assertValues(f,controls,false,false,30);
  f.hostMessage({type:'window-state',translation:true,top:true,fps:30});
  assertValues(f,controls,true,true,30);
  assertSaved(f,undefined,undefined,undefined);
  assert.deepEqual(warnings.map(args=>args[1]),['windowTranslation','windowTop','windowFps','windowTranslation','windowTop']);
 }finally{f.dispose();}
});

test('opacity previews, commits, retains its value when off and follows native changes',async()=>{
 const f=fixture();
 try{
  const root=f.config(),range=findControl(root,'miniLyrics-opacity'),enabled=findControl(root,'miniLyrics-opacity-enabled');
  await f.open();
  assert.deepEqual([range.min,range.max,range.value,enabled.checked],['10','100','100',false]);
  range.value='22';range.oninput();range.onpointercancel();range.onchange();
  assert.deepEqual(f.sent.at(-1),{type:'opacity-preview'});
  assert.deepEqual([range.value,enabled.checked],['100',false]);
  range.value='10';range.oninput();
  assert.deepEqual(f.sent.at(-1),{type:'opacity-preview',opacity:10});
  assert.equal(f.savedConfig.windowOpacity,undefined);
  range.onchange();
  assert.deepEqual(messages(f).at(-1),{type:'window',opacity:10,opacityEnabled:true});
  toggle(enabled,false);
  assert.equal(f.savedConfig.windowOpacity,10);
  f.hostMessage({type:'window-state',opacity:75,opacityEnabled:true});
  assert.deepEqual([range.value,enabled.checked],['75',true]);
  range.value='34';range.oninput();f.config();
  assert.deepEqual(f.sent.at(-1),{type:'opacity-preview'});
  assert.equal(f.savedConfig.windowOpacity,75);
 }finally{f.dispose();}
});

test('playback time is opt-in and stays in sync with the native menu',async()=>{
 const f=fixture();
 try{
  const time=findControl(f.config(),'miniLyrics-show-time');
  await f.open();
  assert.equal(time.checked,false);
  toggle(time,true);
  assert.deepEqual(messages(f).at(-1),{type:'window',showTime:true});
  f.hostMessage({type:'window-state',showTime:false});
  assert.equal(time.checked,false);
  assert.equal(f.savedConfig.windowShowTime,false);
 }finally{f.dispose();}
});

test('guide remembers collapse and only welcomes until acknowledged',async()=>{
 const f=fixture();
 try{
  const panel=f.config(),toggleGuide=findControl(panel,'miniLyrics-guide-toggle');
  assert.equal(toggleGuide.attributes['aria-expanded'],'true');
  toggleGuide.onclick();
  assert.equal(f.savedConfig.guideCollapsed,true);
  assert.equal(findControl(f.config(),'miniLyrics-guide').hidden,true);
  const doc=f.context.document,create=doc.createElement;
  let shown=0,dialog=null;
  doc.body={append:node=>{dialog=node;}};
  doc.createElement=tag=>Object.assign(create(tag),{
   showModal(){shown++;},close(){this.onclose();},remove(){},focus(){},replaceWith(node){this.replaced=node;}
  });
  await f.open();
  assert.equal(shown,1);
  assert.equal(dialog.id,'miniLyrics-welcome');
  const [more,done]=dialog.children[2].children;
  more.onclick();
  assert.ok(dialog.children[1].replaced.children[1].innerHTML.includes('<svg'));
  done.onclick();
  assert.equal(f.savedConfig.guideSeen,true);
  f.closeSocket({code:1000,reason:'host-closed'});
  await f.open();
  assert.equal(shown,1);
 }finally{f.dispose();}
});
