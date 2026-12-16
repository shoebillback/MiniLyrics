const {test}=require('node:test'),assert=require('node:assert/strict');
const {fixture}=require('./bridge-fixture.cjs');
const plain=value=>JSON.parse(JSON.stringify(value));
function controls(f){const all=[];const walk=n=>{all.push(n);for(const c of n.children??[])walk(c);};walk(f.config());return Object.fromEntries(all.filter(n=>n.id).map(n=>[n.id.replace('miniLyrics-background-',''),n]));}
test('auto flow defaults to animated and exposes the five supported styles',async()=>{
 const f=fixture();try{await f.open();assert.deepEqual(f.sent.find(m=>m.type==='background'),{type:'background',mode:7,animated:true,speed:1,fps:60});const c=controls(f);assert.deepEqual(c.fps.children.map(n=>n.value),['10','15','30','45','60']);assert.deepEqual(c.mode.children.map(n=>[n.value,n.textContent]),[['7','自动流动'],['4','自然流体'],['5','经典柔光'],['6','呼吸渐变'],['0','静态渐变']]);assert.equal(c.animated.disabled,false);assert.equal(c.speed.disabled,false);}finally{f.dispose();}
});
test('configuration page saves all four background controls before opening the widget',async()=>{
 const f=fixture();try{const c=controls(f);c.mode.value='4';c.mode.onchange();assert.equal(c.animated.disabled,false);assert.equal(c.speed.disabled,false);c.speed.value='2';c.speed.onchange();c.fps.value='45';c.fps.onchange();assert.equal(f.savedConfig.background.fps,45);c.fps.value='60';c.fps.onchange();c.animated.checked=false;c.animated.onchange();assert.equal(c.speed.disabled,true);assert.equal(c.fps.disabled,false);
  assert.deepEqual(f.savedConfig.background,{mode:4,animated:false,speed:2,fps:60});assert.deepEqual(plain(f.diagnostics().background),f.savedConfig.background);assert.equal(f.sent.length,0);await f.open();assert.deepEqual(f.sent.find(m=>m.type==='background'),{type:'background',...f.savedConfig.background});
 }finally{f.dispose();}
});
test('live background changes apply immediately and survive reconnect and reloading configuration',async()=>{
 const f=fixture({config:{backgroundRenderer:'soft-light-v1',background:{mode:0,animated:true,speed:.5,fps:10}}});let saved;
 try{await f.open();const c=controls(f);assert.equal(c.speed.value,'0.5');c.mode.value='4';c.mode.onchange();assert.deepEqual(f.sent.at(-1),{type:'background',mode:4,animated:true,speed:.5,fps:10});f.hostMessage({type:'background-state',background:{mode:4},lyricCount:2});assert.equal(f.diagnostics().host.background.mode,4);
  f.closeSocket();await f.open();assert.deepEqual(f.sent.filter(m=>m.type==='background').at(-1),{type:'background',mode:4,animated:true,speed:.5,fps:10});saved=plain(f.savedConfig);
 }finally{f.dispose();}
 const restored=fixture({config:saved});try{const c=controls(restored);assert.equal(c.mode.value,'4');assert.equal(c.speed.value,'0.5');assert.equal(c.fps.value,'10');assert.equal(c.animated.checked,true);}finally{restored.dispose();}
});
test('malformed background settings fall back to supported choices',()=>{
 const f=fixture({config:{backgroundRenderer:'soft-light-v1',background:{mode:99,animated:'false',speed:Infinity,fps:1}}});try{assert.deepEqual(plain(f.diagnostics().background),{mode:7,animated:true,speed:1,fps:60});}finally{f.dispose();}
});
test('upgrade from the legacy Lyricify setting selects auto flow once',()=>{
 const old=fixture({config:{backgroundRenderer:'lyricify-v1',background:{mode:0,animated:false,speed:2,fps:10}}});let saved;
 try{assert.deepEqual(plain(old.diagnostics().background),{mode:7,animated:true,speed:2,fps:10});const c=controls(old);c.animated.checked=false;c.animated.onchange();c.mode.value='0';c.mode.onchange();saved=plain(old.savedConfig);}finally{old.dispose();}
 const restored=fixture({config:saved});try{assert.deepEqual(plain(restored.diagnostics().background),{mode:0,animated:false,speed:2,fps:10});assert.equal(restored.savedConfig.backgroundRenderer,'soft-light-v2');}finally{restored.dispose();}
});

test('retired backgrounds migrate without changing motion preferences',()=>{
 for(const mode of [1,2,3]){
  const f=fixture({config:{backgroundRenderer:'soft-light-v1',background:{mode,animated:false,speed:.5,fps:30}}});
  try{assert.deepEqual(plain(f.savedConfig.background),{mode:7,animated:false,speed:.5,fps:30});assert.equal(controls(f).mode.value,'7')}finally{f.dispose()}
 }
});

for(const mode of [4,5])test('one-time migration of fluid mode '+mode,()=>{
 const f=fixture({config:{backgroundRenderer:'soft-light-v1',background:{mode,animated:false,speed:2,fps:45}}});
 try{assert.deepEqual(plain(f.savedConfig.background),{mode:7,animated:false,speed:2,fps:45});assert.equal(f.savedConfig.backgroundRenderer,'soft-light-v2')}finally{f.dispose()}
});
for(const mode of [4,5,6,7])test('background '+mode+' persists and respects motion controls',async()=>{
 const f=fixture({config:{backgroundRenderer:'soft-light-v1',background:{mode:0,animated:true,speed:2,fps:30}}});
 let saved;
 try{
  await f.open();const c=controls(f);
  assert.equal(c.animated.disabled,true);assert.equal(c.fps.disabled,true);c.mode.value=String(mode);c.mode.onchange();
  assert.equal(c.animated.disabled,false);assert.equal(c.speed.disabled,false);
  assert.deepEqual(f.sent.at(-1),{type:'background',mode,animated:true,speed:2,fps:30});
  c.animated.checked=false;c.animated.onchange();assert.equal(c.fps.disabled,false);
  saved=plain(f.savedConfig);
 }finally{f.dispose()}
 const restored=fixture({config:saved});
 try{assert.deepEqual(plain(restored.diagnostics().background),{mode,animated:false,speed:2,fps:30})}finally{restored.dispose()}
});

test('explicit static settings without a renderer marker survive migration',()=>{
 const background={mode:0,animated:false,speed:1,fps:30};
 const f=fixture({config:{background}});
 try{assert.deepEqual(plain(f.diagnostics().background),background);}finally{f.dispose();}
});
