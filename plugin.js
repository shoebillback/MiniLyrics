/* MiniLyrics — GPL-3.0-or-later. */
(() => {
  'use strict';
  window.__miniLyrics?.dispose();
  let playerAdapter=null;
  const C=window.MiniLyricsCore,lyrics=window.MiniLyricsLyrics,listeners=[],playback=C.createPlaybackState();
  const STALE_MS=4500,SEEK_TIMEOUT_MS=2500,SEEK_TOLERANCE_MS=1500;
  const MAX_RECONNECT_FAILURES=10;
  const MORE_ICON_SELECTOR='[aria-label="morefunctions"], [aria-label="ellipsis"], [aria-label="更多"]';
  const VOLUME_ICON_SELECTOR='[class*="cmd-icon-volume"], [data-testid*="volume"], [aria-label="音量"]';
  const PLAYBAR_CONTROL_SELECTOR='button, [role="button"], .cmd-button';
  const emptySong=()=>({id:'',ncmId:'',lyricId:'',lyricUserId:'',title:'',artist:'',cover:'',duration:0});
  let socket=null,timer=null,stopped=false,session=0,busy=false;
  let windowSession=null,reconnectTimer=null;
  let player=null,detachPlayer=null,song=emptySong(),wire=null;
  const clock={position:0,anchor:performance.now(),playing:false,valid:false,sample:null,playingSince:0};
  let offset=0,hostState=null,confirmedLyricCount=null;
  let songInfo=null,publishedLyrics=null,lyricRevision=0;
  const lyricState={mode:'waiting',error:'',transport:''};
  let pendingSeek=null,lastSeekId=0;
  let status='小窗未启动',statusView=null,retryLyricsButton=null,curve=0,stagger=true,wordMode=0;
  let shortcutButton=null,shortcutStyle=null,shortcutObserver=null,shortcutFrame=null,shortcutAnchor=null;
  const lyricStatus={waiting:'等待曲目',loading:'正在获取歌词',timed:'网易云歌词',untimed:'无时间轴歌词',empty:'暂无歌词',instrumental:'纯音乐',unsupported:'暂无在线歌词',error:'歌词获取失败'};
  function saveConfig(key,value){
    try{plugin.setConfig?.(key,value);return true;}
    catch(e){console.warn('[MiniLyrics] 保存设置失败',key,e);return false;}
  }
  const normalizeOffset=value=>Math.max(-10000,Math.min(10000,Math.round(C.finite(value))));
  const normalizeChoice=(value,min,max,fallback=0)=>
    Number.isInteger(value)&&value>=min&&value<=max?value:fallback;
  try{
    offset=normalizeOffset(plugin.getConfig?.('lyricOffset',0));
    curve=normalizeChoice(plugin.getConfig?.('lyricCurve',0),0,4,0);
    const rawStagger=plugin.getConfig?.('lyricStagger',true);
    stagger=typeof rawStagger==='boolean'?rawStagger:true;
    wordMode=normalizeChoice(plugin.getConfig?.('lyricWordMode',0),0,1,0);
  }catch{}
  function sendStyle(){send({type:'style',curve,stagger,wordMode});}
  const windowDefaults={showTime:false,opacity:100,opacityEnabled:false,translation:true,top:true,fps:60};
  const windowConfigKeys={showTime:'windowShowTime',opacity:'windowOpacity',opacityEnabled:'windowOpacityEnabled',translation:'windowTranslation',top:'windowTop',fps:'windowFps'};
  const windowFields=Object.keys(windowConfigKeys);
  const windowSettings={};
  let syncWindowUI=null,disposePanel=null;
  const validWindowSetting=(field,value)=>field==='opacity'?Number.isInteger(value)&&value>=10&&value<=100:field==='fps'?value===30||value===60:typeof value==='boolean';
  const windowSetting=field=>windowSettings[field]??windowDefaults[field];
  for(const field of windowFields){
    try{
      const value=plugin.getConfig?.(windowConfigKeys[field]);
      if(validWindowSetting(field,value))windowSettings[field]=value;
    }catch{}
  }
  function storeWindowSetting(field,value){
    if(!validWindowSetting(field,value)||windowSettings[field]===value)return false;
    windowSettings[field]=value;
    saveConfig(windowConfigKeys[field],value);
    return true;
  }
  function changeWindowSetting(field,value){
    if(storeWindowSetting(field,value))send({type:'window',[field]:value});
    syncWindowUI?.();
  }
  function receiveWindowState(message){
    for(const field of windowFields)storeWindowSetting(field,message[field]);
    syncWindowUI?.();
  }
  const normalizeFontSize=value=>Number.isFinite(Number(value))&&value!==''?Math.max(14,Math.min(36,Math.round(Number(value)))):21;
  let fontSize=21;try{fontSize=normalizeFontSize(plugin.getConfig?.('fontSize',21));}catch{}
  function sendFont(){send({type:'font',size:fontSize});}
  function changeFontSize(value){fontSize=normalizeFontSize(value);saveConfig('fontSize',fontSize);sendFont();}
  const backgroundRenderer='soft-light-v2',defaultBackground=7;
  const backgroundRates=[10,15,30,45,60];
  const speedChoices=[[.5,'慢速'],[1,'标准'],[2,'快速']];
  const backgroundStyles=[[defaultBackground,'自动流动'],[4,'自然流体'],[5,'经典柔光'],[6,'呼吸渐变'],[0,'静态渐变']];
  function normalizeBackground(value){
    const v=value&&typeof value==='object'?value:{},mode=Number(v.mode),speed=Number(v.speed),fps=Number(v.fps);
    return {mode:backgroundStyles.some(([id])=>id===mode)?mode:defaultBackground,animated:typeof v.animated==='boolean'?v.animated:true,
      speed:speedChoices.some(([value])=>speed===value)?speed:1,fps:backgroundRates.includes(fps)?fps:60};
  }
  let background;try{
    const saved=plugin.getConfig?.('background',{});
    background=normalizeBackground(saved);
    const retired=[1,2,3].includes(Number(saved?.mode));
    const revision=plugin.getConfig?.('backgroundRenderer','');
    if(retired||revision!==backgroundRenderer){
      if(revision==='soft-light-v1'){
        if([4,5].includes(background.mode))background.mode=defaultBackground;
      }else if(!retired&&(revision||background.mode!==0)){background.mode=defaultBackground;background.animated=true;}
      if(saveConfig('background',{...background}))saveConfig('backgroundRenderer',backgroundRenderer);
    }
  }catch{background=normalizeBackground();}
  function sendBackground(){send({type:'background',...background});}
  function changeBackground(patch){background=normalizeBackground({...background,...patch});saveConfig('background',{...background});sendBackground();}
  const listen=(target,name,fn)=>{target.addEventListener(name,fn);listeners.push([target,name,fn]);};
  const send=m=>wire?.send(m);
  const live=()=>clock.position+(clock.playing&&clock.valid?Math.max(0,performance.now()-clock.anchor):0);
  function resetClock(pos=0){
    clock.position=pos;clock.anchor=performance.now();clock.playing=false;clock.valid=false;clock.sample=null;clock.playingSince=0;
  }
  const {sendLike,resetLikeState,toggle}=window.MiniLyricsFavorite({
    songId:()=>song.id,connected:()=>!stopped&&socket?.readyState===1,send
  });
  function sendTrack(){send({type:'track',id:song.id,title:song.title,artist:song.artist,cover:song.cover,duration:song.duration});}
  function sendLyrics(){if(publishedLyrics)send({type:'lyrics',songId:song.id,revision:publishedLyrics.revision,mode:publishedLyrics.mode,lines:publishedLyrics.lines});}
  function publishLyrics(result){
    publishedLyrics={mode:result.mode,lines:result.lines,revision:++lyricRevision};
    confirmedLyricCount=null;lyricState.mode=result.mode;
    sendLyrics();refreshStatus();
  }
  function resetLyrics(){
    cancelLyrics();
    publishedLyrics=null;confirmedLyricCount=null;
    lyricState.mode='waiting';lyricState.error='';lyricState.transport='';
  }
  function resetWindowSong(){
    resetLyrics();songInfo=null;song=emptySong();
  }
  const {cancelLyrics,load}=window.MiniLyricsLoader({
    lyrics,lyricState,publishLyrics,refreshStatus,playerFor:()=>player,hasLyrics:()=>!!publishedLyrics
  });
  function loadLyrics(clearHost=false){
    if(!stopped&&windowSession)load(song,clearHost);
  }
  function syncSong(){
    let info;try{info=player?.getCurrentSong?.();}catch{return;}
    if(info&&info===songInfo)return;
    const next=C.metadata(info);if(!next)return;
    songInfo=info;
    if(Object.keys(next).every(key=>next[key]===song[key]))return;
    const newTrack=next.id!==song.id,newLyrics=newTrack||next.lyricId!==song.lyricId||next.lyricUserId!==song.lyricUserId;
    if(newTrack){
      finishSeek(pendingSeek,'cancelled',{resetStart:true});lastSeekId=0;playback.reset();
      resetClock();hostState=null;resetLikeState();
    }
    if(newLyrics)resetLyrics();
    song=next;sendTrack();sendLike(true);
    if(newLyrics)loadLyrics(!newTrack);
  }
  function sendClock(seekState='',regular=false){
    wire?.clock({type:'clock',songId:song.id,position:live(),playing:clock.playing,valid:clock.valid,
      duration:song.duration,offset,seekRequest:lastSeekId,seekState},regular);refreshStatus();
  }
  function playerTimelineFresh(){
    if(!player||!clock.valid||!clock.sample)return false;
    if(clock.sample.playing===false)return true;
    return performance.now()-Math.max(clock.sample.at,clock.playingSince)<STALE_MS;
  }
  function normalizeTimeline(t){
    if(!song.id||(t?.songId&&t.songId!==song.id)||t?.currentTime==null)return null;
    const position=Number(t.currentTime),duration=Number(t.totalTime);
    if(!Number.isFinite(position))return null;
    return {position:Math.max(0,position),kind:t.source??'progress',duration:duration>0?duration:0,
      sequence:Number.isFinite(t.sequence)?t.sequence:null};
  }
  function recoverTimeline(){
    try{return normalizeTimeline(player?.getTimeline?.());}catch{return null;}
  }
  function finishSeek(own,outcome,{reason='',resetStart=false}={}){
    if(!own||pendingSeek!==own)return;
    clearTimeout(own.timer);pendingSeek=null;
    own.adapter?.cancelSeek?.(own.id,outcome==='failed'||resetStart);
    if(outcome==='failed'){
      playback.resetProgress();
      const now=performance.now(),recovered=recoverTimeline();
      if(recovered){
        if(recovered.duration>0)song.duration=recovered.duration;
        clock.position=recovered.position;clock.anchor=now;clock.valid=recovered.kind!=='restore';
        clock.sample={position:recovered.position,playing:clock.playing,kind:recovered.kind,sequence:recovered.sequence,at:now};
      }else{
        clock.position=own.previous;clock.anchor=now;clock.valid=false;clock.sample=null;
      }
      status=reason+(clock.valid?'，已恢复进度':'，等待实际进度');
      sendClock('failed');
    }
  }
  function acceptTimeline(t,api,playbackStatus){
    const sample=api===player&&normalizeTimeline(t);
    if(!sample)return false;
    const {position:next,kind,duration:nextDuration,sequence:sampleSequence}=sample;
    const now=performance.now(),actual=kind!=='restore';
    const durationChanged=nextDuration>0&&nextDuration!==song.duration;
    if(durationChanged)song.duration=nextDuration;
    const state=playbackStatus===undefined?api.getPlaybackStatus?.():playbackStatus;
    const discontinuous=!!pendingSeek||!!t.seek||kind!=='progress';
    const nextPlaying=playback.sample(next,now,state,discontinuous);
    const prev=clock.sample;
    const newSample=sampleSequence!==null&&sampleSequence!==prev?.sequence;

    let seekState=pendingSeek?'pending':'';
    if(pendingSeek&&actual&&(sampleSequence===null||newSample)){
      const elapsed=nextPlaying?Math.max(0,now-pendingSeek.started):0;
      const expected=pendingSeek.target+elapsed;
      // Startup progress after a missed synchronous seek may begin slightly ahead
      // of target; reject bootstrap 0 / stale positions, accept authoritative seek.
      const reached=pendingSeek.startup
        ?next>=pendingSeek.target-250&&next<=expected+SEEK_TOLERANCE_MS
        :(Math.abs(next-expected)<=250||(!!t.seek&&Math.abs(next-pendingSeek.target)<=250));
      const newerSample=pendingSeek.sequence===undefined||t.sequence===undefined||t.sequence>pendingSeek.sequence;
      let staleIndex=-1;
      if(newerSample&&!reached&&pendingSeek.staleTargets?.length){
        staleIndex=pendingSeek.staleTargets.findIndex(item=>{
          const staleExpected=item.target+(nextPlaying?Math.max(0,now-item.started):0);
          return Math.abs(next-item.target)<=250||Math.abs(next-staleExpected)<=250;
        });
      }
      if(staleIndex>=0)pendingSeek.staleTargets.splice(staleIndex,1);
      else if(newerSample&&(reached||t.seek||(!pendingSeek.startup&&Math.abs(next-live())>SEEK_TOLERANCE_MS))){finishSeek(pendingSeek,'confirmed');seekState='confirmed';}
    }
    const snapshotChanged=!prev||newSample||next!==prev.position||nextPlaying!==prev.playing||kind!==prev.kind||seekState==='confirmed';
    if(!snapshotChanged&&!durationChanged)return false;
    if(snapshotChanged){
      if(nextPlaying&&!clock.playing)clock.playingSince=now;
      clock.sample={position:next,playing:nextPlaying,kind,sequence:sampleSequence,at:now};
      clock.position=next;clock.anchor=now;clock.playing=nextPlaying;clock.valid=actual;
    }
    if(socket?.readyState===1)status='已连接';
    sendClock(seekState,!discontinuous);return true;
  }
  function sample(playbackStatus){
    if(!player)return false;
    syncSong();
    try{return acceptTimeline(player.getTimeline(),player,playbackStatus);}catch(e){console.debug('[MiniLyrics] 网易云播放器 时间轴暂不可用',e);return false;}
  }
  function seek(ms,requestId,requestSong){
    syncSong();if(requestSong&&requestSong!==song.id)return;
    const target=Math.max(0,Math.min(song.duration||Infinity,Number(ms)));
    if(!Number.isFinite(target))return;
    lastSeekId=Number(requestId)||lastSeekId+1;
    const prevSeek=pendingSeek,started=performance.now();
    const staleTargets=prevSeek&&prevSeek.songId===song.id
      ?[...prevSeek.staleTargets,{target:prevSeek.target,started:prevSeek.started}]
        .filter(item=>started-item.started<=SEEK_TIMEOUT_MS*2).slice(-4)
      :[];
    finishSeek(pendingSeek,'cancelled');playback.resetProgress();
    const startup=typeof player?.isSeekSessionReady==='function'?!player.isSeekSessionReady():false;
    const own={id:lastSeekId,songId:song.id,adapter:player,timer:null,target,startup,sequence:player?.getTimeline?.()?.sequence,started,previous:live(),staleTargets};
    pendingSeek=own;
    own.timer=setTimeout(()=>finishSeek(own,'failed',{reason:'跳转未确认'}),SEEK_TIMEOUT_MS);
    sendClock('pending');
    try{
      if(typeof player?.seekTo!=='function')throw Error('网易云播放器 未就绪');
      const result=player.seekTo(target,own.id);
      if(result===false)finishSeek(own,'failed',{reason:'网易云播放器 未接受跳转'});
      else if(result?.then)result.then(value=>{if(value===false)finishSeek(own,'failed',{reason:'网易云播放器 未接受跳转'});},
        ()=>finishSeek(own,'failed',{reason:'网易云播放器 跳转失败'}));
    }catch{finishSeek(own,'failed',{reason:'网易云播放器 跳转失败'});}
  }
  function command(m){
    if(m.type!=='command')return;
    if(m.action==='seek')return seek(m.position,m.requestId,m.songId);
    if(m.action==='play'){if(player?.togglePlay)player.togglePlay();else player?.[player.getPlaybackStatus?.()==='Playing'?'pause':'play']?.();return;}
    if(m.action==='previous'||m.action==='next'){player?.[m.action]?.();return;}
    if(m.action==='like'){toggle();return;}
    if(m.action==='focusMain'){
      try{window.legacyNativeCmder?.call?.('winhelper.showWindow',()=>{},['']);}catch{}
      try{window.focus?.();}catch{}
    }
  }
  function attachPlayer(){
    if(stopped||!windowSession)return;
    playerAdapter??=window.MiniLyricsPlayer.createPlayerAdapter();
    const candidate=(playerAdapter.metadataReady??playerAdapter.ready)?playerAdapter:null;
    const api=typeof candidate?.getCurrentSong==='function'&&typeof candidate?.getTimeline==='function'?candidate:null;
    const connected=socket?.readyState===1;
    if(api===player){if(connected&&!api)status='等待 网易云播放器';return;}
    detachPlayer?.();detachPlayer=null;playback.reset();
    player=api;
    finishSeek(pendingSeek,'failed',{reason:'网易云播放器 连接变化，跳转已取消'});
    resetClock(live());
    if(!player){if(connected)status='等待 网易云播放器';sendClock();return;}
    const onTimeline=e=>{if(player!==api)return;syncSong();acceptTimeline(e.detail,api);};
    const onSong=()=>{if(player===api)sample();};
    const onPlaying=e=>{
      if(player!==api)return;
      const now=performance.now();
      clock.position=live();clock.anchor=now;playback.event(e.detail);
      if(!sample(e.detail)){
        const nextPlaying=playback.current();
        if(nextPlaying&&!clock.playing)clock.playingSince=now;
        clock.playing=nextPlaying;
        sendClock(pendingSeek?'pending':'');
      }
    };
    const onControlError=e=>{const own=pendingSeek;if(player===api&&own&&e.detail?.requestId===own.id&&e.detail?.songId===own.songId)finishSeek(own,'failed',{reason:e.detail.reason});};
    const bindings=[['timelineUpdate',onTimeline],['songChange',onSong],['playStateChange',onPlaying],['controlError',onControlError]];
    for(const [name,fn]of bindings)api.addEventListener?.(name,fn);
    detachPlayer=()=>{for(const [name,fn]of bindings)api.removeEventListener?.(name,fn);};
    if(connected)status='已连接';
  }
  function tick(){
    if(stopped||socket?.readyState!==1)return;
    try{
      attachPlayer();sample();sendLike();
      if(clock.playing&&clock.valid&&!pendingSeek&&!playerTimelineFresh()){
        clock.position=live();clock.anchor=performance.now();clock.valid=false;status='等待 网易云播放器 播放进度';sendClock();
      }
      refreshStatus();
    }catch(e){console.debug('[MiniLyrics] 状态同步暂不可用',e);}
    finally{
      wire?.heartbeat();
      if(!stopped&&socket?.readyState===1){clearTimeout(timer);timer=setTimeout(tick,1000);}
    }
  }
  function resyncPage(){
    if(stopped||!windowSession)return;
    if(socket?.readyState!==1){queueReconnect(windowSession,0);return;}
    try{attachPlayer();sample();}catch(e){console.debug('[MiniLyrics] 恢复同步失败',e);}
  }
  function canRetryLyrics(){return !stopped&&!!windowSession&&!!song.lyricId&&(lyricState.mode==='error'||lyricState.mode==='loading');}
  function refreshShortcut(){
    if(!shortcutButton)return;
    const connected=socket?.readyState===1;
    const opening=busy&&!connected;
    const idle=status==='小窗未启动'||status==='小窗已关闭'||status==='小窗未连接，请先打开小窗';
    const label=connected?'关闭 MiniLyrics 小窗':opening?'正在打开 MiniLyrics 小窗…':windowSession?'重新连接 MiniLyrics 小窗':
      idle?'打开 MiniLyrics 小窗':'小窗连接异常，点击重试';
    if(shortcutButton.title!==label)shortcutButton.title=label;
    if(shortcutButton.getAttribute?.('aria-pressed')!==String(connected))
      shortcutButton.setAttribute('aria-pressed',String(connected));
    if(shortcutButton.getAttribute?.('aria-disabled')!==String(opening))
      shortcutButton.setAttribute('aria-disabled',String(opening));
  }
  function findShortcutAnchor(){
    for(const footer of document.querySelectorAll('footer')){
      const more=footer.querySelector(MORE_ICON_SELECTOR);
      const volume=footer.querySelector(VOLUME_ICON_SELECTOR);
      if(more&&volume&&!more.contains(volume)&&!volume.contains(more)){
        // Insert at the shared controls row, outside any native button or tooltip wrapper.
        let element=more;
        while(!element.parentElement.contains(volume))element=element.parentElement;
        return {element,before:true};
      }
      const element=(more??volume)?.closest(PLAYBAR_CONTROL_SELECTOR);
      if(element&&footer.contains(element))return {element,before:!!more};
    }
    return null;
  }
  function shortcutIsPlaced(anchor){
    return anchor?.element.isConnected&&shortcutButton!==null&&
      (anchor.before?anchor.element.previousElementSibling:anchor.element.nextElementSibling)===shortcutButton;
  }
  function mountShortcut(){
    shortcutFrame=null;
    shortcutAnchor=findShortcutAnchor();
    if(!shortcutAnchor){shortcutButton?.remove();return;}
    if(!shortcutButton){
      shortcutStyle=document.createElement('style');
      shortcutStyle.textContent=`
        #miniLyrics-playbar-toggle{position:relative;display:inline-grid;place-items:center;
          flex:0 0 32px;width:32px;height:32px;box-sizing:border-box;align-self:center;
          padding:0;border:0;border-radius:6px;background:transparent;color:inherit;cursor:pointer}
        #miniLyrics-playbar-toggle::before{content:'';box-sizing:border-box;width:18px;height:15px;
          border:1.5px solid currentColor;border-radius:3px}
        #miniLyrics-playbar-toggle::after{content:'';position:absolute;left:12px;top:13px;
          width:8px;height:1.5px;background:currentColor;box-shadow:0 4px currentColor}
        #miniLyrics-playbar-toggle:hover{background:rgba(128,128,128,.16)}
        #miniLyrics-playbar-toggle:focus-visible{outline:2px solid currentColor;outline-offset:1px}
        #miniLyrics-playbar-toggle[aria-pressed="true"]{color:#e84d5e;background:rgba(232,77,94,.15)}
        #miniLyrics-playbar-toggle[aria-disabled="true"]{opacity:.5;cursor:wait}`;
      document.head.append(shortcutStyle);
      shortcutButton=document.createElement('button');
      shortcutButton.type='button';
      shortcutButton.id='miniLyrics-playbar-toggle';
      shortcutButton.setAttribute('aria-label','MiniLyrics 小窗');
      shortcutButton.onclick=()=>{
        if(busy)return;
        if(socket?.readyState===1)closeWindow();
        else open();
      };
    }
    if(!shortcutIsPlaced(shortcutAnchor)){
      const {element,before}=shortcutAnchor;
      if(before)element.before(shortcutButton);
      else element.after(shortcutButton);
    }
    refreshShortcut();
    if(socket?.readyState===1)sendLike();
  }
  function watchShortcut(){
    if(stopped||shortcutObserver||!document.documentElement)return;
    shortcutObserver=new MutationObserver(()=>{
      if(shortcutIsPlaced(shortcutAnchor))return;
      if(shortcutFrame===null)shortcutFrame=window.requestAnimationFrame(mountShortcut);
    });
    shortcutObserver.observe(document.documentElement,{childList:true,subtree:true});
    mountShortcut();
  }
  function refreshStatus(initial=false){
    refreshShortcut();
    if(!statusView||(!initial&&statusView.isConnected===false))return;
    if(retryLyricsButton){const disabled=!canRetryLyrics();if(retryLyricsButton.disabled!==disabled)retryLyricsButton.disabled=disabled;}
    const state=playerAdapter?.getDiagnostics?.()?.streamState,labels={'waiting-player':'播放器未就绪','waiting-subscription':'等待播放器初始化','subscription-lost':'播放同步已中断','waiting-progress':'等待实际播放进度','events-filtered':'收到进度但未接受','progress-stalled':'播放进度已中断','progress-live':'进度正常','progress-paused':'播放已暂停'};
    const count=publishedLyrics?.lines.length??0;
    const text=status+' · 进度：'+(labels[state]??(player?'网易云播放器':'等待 网易云播放器'))+' · '+Math.floor(live()/1000)+' 秒 · '+lyricStatus[lyricState.mode]+' · '+count+' 行 · 小窗确认：'+(confirmedLyricCount??'待回报');if(statusView.textContent!==text)statusView.textContent=text;
    const idle=status==='小窗未启动'||status==='小窗已关闭';
    const statusClass=socket?.readyState===1?'ml-status ml-status-connected':idle?'ml-status':'ml-status ml-status-alert';
    if(statusView.className!==statusClass)statusView.className=statusClass;
  }
  function connectSocket(port,own=null,probeFont=fontSize){
    return window.MiniLyricsProtocol.probe(port,own,probeFont,ownsWindow);
  }
  function retireSocket(ws,token){
    if(!ws)return;
    if(ws.readyState===1){ws.send(JSON.stringify({type:'hello',token}));ws.send(JSON.stringify({type:'exit'}));}
    ws.close();
  }
  async function retireHost(port,token){
    for(let i=0;i<6;i++){
      await new Promise(r=>setTimeout(r,200));
      try{const ws=await connectSocket(port);if(ws){retireSocket(ws,token);return;}}catch{}
    }
  }
  function retireWindow(own,ws=null){
    if(own.retired){ws?.close();return;}
    own.retired=true;
    if(ws)retireSocket(ws,own.token);else return retireHost(own.port,own.token);
  }
  const ownsWindow=own=>!stopped&&windowSession===own&&own.session===session;
  function rememberWindow(own){
    try{window.sessionStorage?.setItem('MiniLyrics.window',JSON.stringify({port:own.port,token:own.token}));}catch{}
  }
  function forgetWindow(){try{window.sessionStorage?.removeItem('MiniLyrics.window');}catch{}}
  function releaseConnection(){
    clearTimeout(timer);timer=null;finishSeek(pendingSeek,'cancelled',{resetStart:true});lastSeekId=0;playback.reset();
    resetClock(live());hostState=null;confirmedLyricCount=null;wire=null;resetLikeState();
  }
  function disconnectSocket(){
    const previous=socket;socket=null;releaseConnection();previous?.close();
    detachPlayer?.();detachPlayer=null;player=null;playerAdapter?.dispose();playerAdapter=null;
    resetWindowSong();
  }
  function endWindow(nextStatus,requestExit=false){
    windowSession=null;session++;busy=false;clearTimeout(reconnectTimer);reconnectTimer=null;forgetWindow();
    if(requestExit)send({type:'exit'});
    disconnectSocket();
    status=nextStatus;refreshStatus();
  }
  let welcome=null;
  function showWelcome(){
    if(welcome||!document.body||plugin.getConfig?.('guideSeen',false))return;
    const dialog=document.createElement('dialog');
    if(!dialog.showModal)return;
    dialog.id='miniLyrics-welcome';dialog.setAttribute('aria-label','欢迎使用 MiniLyrics');
    const title=document.createElement('strong'),actions=document.createElement('div');
    title.textContent='欢迎使用 MiniLyrics';actions.className='ml-dialog-actions';
    const more=document.createElement('button'),done=document.createElement('button');
    more.textContent='更多操作';done.textContent='知道了';
    const quick=window.MiniLyricsGuide(true);
    more.onclick=()=>{quick.replaceWith(window.MiniLyricsGuide());more.hidden=true;done.focus();};
    done.onclick=()=>dialog.close();
    dialog.onclose=()=>{
      if(welcome===dialog){welcome=null;saveConfig('guideSeen',true);}
      dialog.remove();
    };
    actions.append(more,done);dialog.append(title,quick,actions);document.body.append(dialog);
    try{dialog.showModal();welcome=dialog;}catch(e){dialog.remove();throw e;}
  }
  function bindSocket(ws,own,probeFont){
    // Recover the actual snapshot before initializing the same host again.
    try{attachPlayer();sample();}catch(e){console.debug('[MiniLyrics] 等待播放状态恢复',e);}
    socket=ws;wire=window.MiniLyricsProtocol.channel(ws);
    ws.onmessage=e=>{
      if(!ownsWindow(own)||socket!==ws)return;
      try{
        const m=JSON.parse(e.data);
        if(m.type==='lyrics-ack'){
          if(m.accepted===true&&m.songId===song.id&&publishedLyrics&&m.revision===publishedLyrics.revision){
            confirmedLyricCount=Number.isFinite(Number(m.lyricCount))?Number(m.lyricCount):publishedLyrics.lines.length;
            hostState=m;
          }
          refreshStatus();
        }else if(m.type==='window-state')receiveWindowState(m);
        else if(m.type==='host-state'||m.type==='background-state'){hostState=m;refreshStatus();}
        else command(m);
      }catch(err){console.debug('[MiniLyrics]',err);}
    };
    ws.onclose=e=>{
      if(!ownsWindow(own)||socket!==ws)return;
      if(e?.code===1000&&e?.reason==='host-closed'){endWindow('小窗已关闭');return;}
      socket=null;releaseConnection();status='小窗连接中断，等待恢复';refreshStatus();queueReconnect(own);
    };
    own.failures=0;
    rememberWindow(own);
    wire.snapshot(()=>{
      if(song.id){
        sendTrack();sendLike(true);
        sendLyrics();
        sendClock();
      }
      if(fontSize!==probeFont)sendFont();
      sendStyle();sendBackground();
      send({type:'window',...windowSettings});
    });
    status='已连接';tick();
    try{showWelcome();}catch(e){console.debug('[MiniLyrics] 使用引导',e);}
  }
  function connectWindow(own){
    if(!own.connection){
      own.connection=(async()=>{
        const probeFont=fontSize;
        let ws;
        try{
          ws=await connectSocket(own.port,own,probeFont);
          if(!ownsWindow(own)){if(stopped)ws?.close();else retireWindow(own,ws);return false;}
          if(!ws)return false;
          bindSocket(ws,own,probeFont);
          return socket===ws&&ws.readyState===1;
        }catch(e){
          if(ws&&socket===ws){socket=null;releaseConnection();}
          ws?.close();
          console.debug('[MiniLyrics] 等待小窗重新连接',e);
          return false;
        }
      })().finally(()=>{own.connection=null;});
    }
    return own.connection;
  }
  function queueReconnect(own,delay=1000){
    if(!ownsWindow(own)||own.failures>=MAX_RECONNECT_FAILURES||own.connection||socket?.readyState===1)return;
    clearTimeout(reconnectTimer);
    reconnectTimer=setTimeout(async()=>{
      reconnectTimer=null;if(!ownsWindow(own)||busy||socket?.readyState===1)return;
      if(await connectWindow(own)||!ownsWindow(own)||busy)return;
      if(++own.failures>=MAX_RECONNECT_FAILURES){
        // Keep the token for an explicit reopen or close, but stop automatic probes.
        disconnectSocket();
        status='小窗连接失败，请重新打开';refreshStatus();
      }
      else queueReconnect(own,2000);
    },delay);
  }
  async function open(){
    if(stopped||busy)return;
    if(socket?.readyState===1){send({type:'show'});return;}
    busy=true;refreshShortcut();let ownSession=session;
    const current=()=>!stopped&&ownSession===session;
    try{
      const previous=windowSession;
      if(previous){
        clearTimeout(reconnectTimer);reconnectTimer=null;
        const recovered=await connectWindow(previous);
        if(!ownsWindow(previous))return;
        if(recovered){send({type:'show'});return;}
        endWindow('正在重新打开小窗');
        retireWindow(previous);
        busy=true;refreshShortcut();
      }
      ownSession=++session;
      const bytes=new Uint8Array(24);crypto.getRandomValues(bytes);
      const token=Array.from(bytes,b=>b.toString(16).padStart(2,'0')).join('');
      const pluginPath=String(plugin.pluginPath??loadedPlugins.MiniLyrics?.pluginPath??'').replace(/\//g,'\\').replace(/\\\.\\/g,'\\');
      if(!pluginPath||/["\r\n]/.test(pluginPath))throw new Error('无法确定插件路径');
      let port=42000+Math.floor(Math.random()*6000);
      if(port===previous?.port)port=42000+(port-42000+1)%6000;
      const own={port,token,session:ownSession,connection:null,failures:0,launched:false};
      windowSession=own;
      const ok=await betterncm.app.exec('"'+pluginPath+'\\MiniLyricsHost.exe" --port '+port+' --token '+token,false,false);
      if(!current()){if(ok!==false&&!stopped)await retireWindow(own);return;}
      if(ok===false)throw new Error('原生窗口启动失败');
      own.launched=true;rememberWindow(own);
      for(let attempt=0;attempt<15;attempt++){
        await new Promise(r=>setTimeout(r,200));
        if(!current()){if(!stopped)await retireWindow(own);return;}
        if(await connectWindow(own)||!current())return;
      }
      status='小窗等待连接';refreshStatus();queueReconnect(own);
    }catch(e){
      if(current()){
        const own=windowSession;
        if(own?.launched){
          status='小窗等待恢复连接';queueReconnect(own);
        }else{windowSession=null;forgetWindow();status=String(e.message??e);}
        refreshStatus();console.error('[MiniLyrics]',e);
      }
    }finally{if(ownSession===session){busy=false;refreshShortcut();}}
  }
  function closeWindow(){
    const own=windowSession,connected=socket?.readyState===1;
    endWindow('小窗已关闭',true);
    if(own?.launched&&!connected&&!own.connection)retireWindow(own);
  }
  function dispose(){
    // Page reload/unload is temporary bridge loss, not a user close request.
    if(windowSession)rememberWindow(windowSession);
    stopped=true;session++;busy=false;clearTimeout(reconnectTimer);reconnectTimer=null;
    shortcutObserver?.disconnect();shortcutObserver=null;
    if(shortcutFrame!==null)window.cancelAnimationFrame(shortcutFrame);
    shortcutFrame=null;shortcutAnchor=null;
    shortcutButton?.remove();shortcutButton=null;shortcutStyle?.remove();shortcutStyle=null;
    welcome?.remove();welcome=null;
    syncWindowUI=null;disposePanel?.();disposePanel=null;
    disconnectSocket();
    for(const [target,name,fn]of listeners)target.removeEventListener?.(name,fn);
  }
  plugin.onLoad(()=>{
    try{
      const saved=JSON.parse(window.sessionStorage?.getItem('MiniLyrics.window')??'null');
      if(saved&&Number.isInteger(saved.port)&&saved.port>=42000&&saved.port<48000&&/^[0-9a-f]{48}$/.test(saved.token)){
        windowSession={port:saved.port,token:saved.token,session:++session,connection:null,failures:0,launched:true};queueReconnect(windowSession,0);
      }
    }catch{}
    watchShortcut();
  });
  plugin.onConfig(()=>{
    disposePanel?.();
    const panel=window.MiniLyricsSettingsView();
    const {el,create,button,makeSelect,makeSegmented,makeSwitch,makeNumber,addRow}=panel;
    const requireSocket=fn=>()=>{if(socket?.readyState===1)fn();else{status='小窗未连接，请先打开小窗';refreshStatus();}};
    const actions=create('div','ml-actions');
    retryLyricsButton=button('重试获取歌词',()=>{if(canRetryLyrics())loadLyrics(true);},'miniLyrics-retry-lyrics');
    actions.append(button('打开 / 找回小窗',open,'miniLyrics-open','ml-btn ml-primary'),
      button('退出鼠标穿透',requireSocket(()=>send({type:'unlock'}))),
      button('重置位置和尺寸',requireSocket(()=>send({type:'reset'}))),
      button('关闭小窗',closeWindow,'miniLyrics-close'),retryLyricsButton);
    statusView=create('p','ml-status');statusView.id='miniLyrics-status';
    el.append(actions,statusView);
    const guideBox=create('div','ml-section'),guide=window.MiniLyricsGuide();
    guide.id='miniLyrics-guide';
    try{guide.hidden=plugin.getConfig?.('guideCollapsed',false)===true;}catch{}
    const toggleGuide=button('操作指南与快捷键',()=>{
      guide.hidden=!guide.hidden;
      toggleGuide.setAttribute('aria-expanded',String(!guide.hidden));
      saveConfig('guideCollapsed',guide.hidden);
    },'miniLyrics-guide-toggle','ml-guide-toggle');
    toggleGuide.setAttribute('aria-controls',guide.id);
    toggleGuide.setAttribute('aria-expanded',String(!guide.hidden));
    guideBox.append(toggleGuide,guide);el.append(guideBox);

    const lyricsSection=create('section','ml-section'),windowSection=create('section','ml-section'),backgroundSection=create('section','ml-section');
    lyricsSection.append(create('h3',null,'歌词'));
    windowSection.append(create('h3',null,'小窗'));
    backgroundSection.append(create('h3',null,'背景'));
    function syncRange(range,value){
      range.value=String(value);
      const pct=(value-range.min)/(range.max-range.min)*100+'%';
      range.style.background='linear-gradient(to right,var(--ml-accent) '+pct+',var(--ml-track) '+pct+')';
    }
    const fontRange=create('input','ml-range');fontRange.type='range';fontRange.min='14';fontRange.max='36';fontRange.step='1';
    fontRange.setAttribute('aria-label','歌词字号滑块');
    const fontInput=makeNumber('miniLyrics-font-size',14,36,1,fontSize,'ml-num-font');
    const syncFontUI=()=>{
      fontInput.value=String(fontSize);syncRange(fontRange,fontSize);
    };
    syncFontUI();
    fontRange.oninput=()=>{changeFontSize(fontRange.value);syncFontUI();};
    fontInput.onchange=()=>{changeFontSize(fontInput.value);syncFontUI();};
    const fontReset=button('恢复默认',()=>{changeFontSize(21);syncFontUI();});
    const offsetInput=makeNumber('miniLyrics-lyric-offset',-10000,10000,50,offset);
    function changeOffset(value){offset=normalizeOffset(value);offsetInput.value=String(offset);saveConfig('lyricOffset',offset);sendClock(pendingSeek?'pending':'');}
    offsetInput.onchange=()=>changeOffset(offsetInput.value);
    const offsetMinus=button('−',()=>changeOffset(offset-50),null,'ml-step-btn');
    offsetMinus.setAttribute('aria-label','减少 50 毫秒');offsetMinus.title='-50 ms';
    const offsetPlus=button('+',()=>changeOffset(offset+50),null,'ml-step-btn');
    offsetPlus.setAttribute('aria-label','增加 50 毫秒');offsetPlus.title='+50 ms';
    const offsetStepper=create('div','ml-stepper');offsetStepper.append(offsetMinus,offsetInput,offsetPlus);
    const offsetReset=button('归零',()=>changeOffset(0),'miniLyrics-reset-lyric-offset');
    const curveChoices=[[0,'平滑'],[1,'利落'],[2,'缓慢'],[3,'缓出'],[4,'弹簧']];
    const curveInput=makeSelect('miniLyrics-lyric-curve',curveChoices,curve);
    const curveSeg=makeSegmented(curveInput,curveChoices);
    curveInput.onchange=()=>{const value=Number(curveInput.value);if(Number.isInteger(value)&&value>=0&&value<=4&&value!==curve){curve=value;saveConfig('lyricCurve',curve);sendStyle();}curveSeg.sync();};
    const staggerInput=makeSwitch('miniLyrics-lyric-stagger',stagger);
    staggerInput.onchange=()=>{if(stagger!==staggerInput.checked){stagger=staggerInput.checked;saveConfig('lyricStagger',stagger);sendStyle();}};
    const wordModeChoices=[[0,'整词淡入'],[1,'渐变扫光']];
    const wordModeInput=makeSelect('miniLyrics-lyric-word-mode',wordModeChoices,wordMode);
    const wordModeSeg=makeSegmented(wordModeInput,wordModeChoices);
    wordModeInput.onchange=()=>{const value=Number(wordModeInput.value);if((value===0||value===1)&&value!==wordMode){wordMode=value;saveConfig('lyricWordMode',wordMode);sendStyle();}wordModeSeg.sync();};
    addRow(lyricsSection,'歌词字号',[fontRange,fontInput,fontReset],{labelFor:fontInput.id,hint:'翻译和前后歌词按比例缩放'});
    addRow(lyricsSection,'歌词偏移（ms）',[offsetStepper,offsetReset],{labelFor:offsetInput.id,hint:'正值提前，负值延后'});
    addRow(lyricsSection,'换行动画',[curveInput,curveSeg.group],{labelFor:curveInput.id});
    addRow(lyricsSection,'错峰滚动',staggerInput,{labelFor:staggerInput.id});
    addRow(lyricsSection,'逐字高亮',[wordModeInput,wordModeSeg.group],{labelFor:wordModeInput.id});
    const translationInput=makeSwitch('miniLyrics-window-translation',windowSetting('translation'));
    const topInput=makeSwitch('miniLyrics-window-top',windowSetting('top'));
    const timeInput=makeSwitch('miniLyrics-show-time',windowSetting('showTime'));
    timeInput.onchange=()=>changeWindowSetting('showTime',timeInput.checked);
    const opacitySwitch=makeSwitch('miniLyrics-opacity-enabled',windowSetting('opacityEnabled'));
    const opacityRange=create('input','ml-range');
    opacityRange.id='miniLyrics-opacity';opacityRange.type='range';
    opacityRange.min='10';opacityRange.max='100';opacityRange.step='1';
    const opacityLabel=create('span','ml-opacity-value');
    opacityLabel.style.minWidth='4ch';
    let preview=null;
    function showOpacity(){
      const value=preview??windowSetting('opacity');
      opacitySwitch.checked=preview!==null||windowSetting('opacityEnabled');
      syncRange(opacityRange,value);
      opacityLabel.textContent=value+'%';
      opacityRange.setAttribute('aria-valuetext',value+'%');
    }
    showOpacity();
    function cancelPreview(){
      if(preview===null)return;
      preview=null;showOpacity();
      send({type:'opacity-preview'});
    }
    opacityRange.onpointercancel=opacityRange.onblur=cancelPreview;
    disposePanel=()=>{cancelPreview();panel.dispose();};
    opacitySwitch.onchange=()=>changeWindowSetting('opacityEnabled',opacitySwitch.checked);
    opacityRange.oninput=()=>{
      preview=Number(opacityRange.value);showOpacity();
      send({type:'opacity-preview',opacity:preview});
    };
    opacityRange.onchange=()=>{
      if(preview===null)return;
      const opacity=Number(opacityRange.value);
      preview=null;
      storeWindowSetting('opacity',opacity);
      storeWindowSetting('opacityEnabled',true);
      send({type:'window',opacity,opacityEnabled:true});
      showOpacity();
    };
    const fpsChoices=[[30,'30 FPS'],[60,'60 FPS']];
    const fpsInput=makeSelect('miniLyrics-window-fps',fpsChoices,windowSetting('fps'));
    const fpsSeg=makeSegmented(fpsInput,fpsChoices);
    syncWindowUI=()=>{
      showOpacity();
      translationInput.checked=windowSetting('translation');
      timeInput.checked=windowSetting('showTime');
      topInput.checked=windowSetting('top');
      fpsInput.value=String(windowSetting('fps'));
      fpsSeg.sync();
    };
    translationInput.onchange=()=>changeWindowSetting('translation',translationInput.checked);
    topInput.onchange=()=>changeWindowSetting('top',topInput.checked);
    fpsInput.onchange=()=>changeWindowSetting('fps',Number(fpsInput.value));
    addRow(lyricsSection,'显示翻译',translationInput,{labelFor:translationInput.id});
    addRow(windowSection,'显示播放时间',timeInput,{labelFor:timeInput.id,hint:'显示已播放时间和总时长，鼠标移入时切换为进度条。'});
    addRow(windowSection,'窗口置顶',topInput,{labelFor:topInput.id});
    addRow(windowSection,'窗口不透明度',[opacityRange,opacityLabel,opacitySwitch],{labelFor:opacityRange.id,hint:'拖动即启用，关闭后保留数值。开启鼠标穿透时自动启用。'});
    opacitySwitch.setAttribute('aria-label','启用窗口不透明度');
    addRow(windowSection,'小窗帧率',[fpsInput,fpsSeg.group],{labelFor:fpsInput.id});
    const mode=makeSelect('miniLyrics-background-mode',backgroundStyles,background.mode);
    const animated=makeSwitch('miniLyrics-background-animated',background.animated);
    const speed=makeSelect('miniLyrics-background-speed',speedChoices,background.speed);
    const speedSeg=makeSegmented(speed,speedChoices);
    const rate=makeSelect('miniLyrics-background-fps',backgroundRates.map(n=>[n,n+' FPS'+(n===60?'（默认）':'')]),background.fps);
    const rateSeg=makeSegmented(rate,backgroundRates.map(n=>[n,String(n)]));
    const refreshControls=()=>{animated.disabled=rate.disabled=background.mode===0;speed.disabled=animated.disabled||!background.animated;speedSeg.sync();rateSeg.sync();};
    mode.onchange=()=>{changeBackground({mode:Number(mode.value)});refreshControls();};
    animated.onchange=()=>{changeBackground({animated:animated.checked});refreshControls();};
    speed.onchange=()=>{changeBackground({speed:Number(speed.value)});speedSeg.sync();};
    rate.onchange=()=>{changeBackground({fps:Number(rate.value)});rateSeg.sync();};
    addRow(backgroundSection,'背景样式',mode,{labelFor:mode.id});
    addRow(backgroundSection,'动态流动',animated,{labelFor:animated.id});
    addRow(backgroundSection,'流动速度',[speed,speedSeg.group],{labelFor:speed.id});
    addRow(backgroundSection,'背景帧率',[rate,rateSeg.group],{labelFor:rate.id,hint:'FPS · 控制流动和换色过渡帧率'});
    refreshControls();
    el.append(lyricsSection,windowSection,backgroundSection);
    const footer=create('footer','ml-footer'),links=create('div','ml-links');
    footer.append(links);
    for(const [label,url]of [['源码与许可证','https://github.com/shoebillback/MiniLyrics'],['反馈问题','https://github.com/shoebillback/MiniLyrics/issues']]){
      const link=create('a',null,label);link.href=url;
      link.onclick=event=>{event.preventDefault();betterncm.ncm.openUrl(url);};links.append(link);
    }
    el.append(footer);refreshStatus(true);return el;
  });
  window.__miniLyrics={open,dispose,getStatus:()=>status,getDiagnostics:()=>({version:MINILYRICS_VERSION,status,songId:song.id,ncmId:song.ncmId,
    progressSource:player?'网易云播放器':'未同步',positionMs:live(),playing:clock.playing,valid:clock.valid,lyricCount:publishedLyrics?.lines.length??0,
    lyricMode:lyricState.mode,lyricError:lyricState.error,lyricTransport:lyricState.transport,lyricSource:lyricStatus[lyricState.mode],lyricRevision,lyricId:song.lyricId??'',offset,curve,stagger,wordMode,
    translation:windowSetting('translation'),top:windowSetting('top'),fps:windowSetting('fps'),
    host:hostState,playerVersion:player?.version??null,playerFresh:playerTimelineFresh(),playerDiagnostics:playerAdapter?.getDiagnostics?.()??null,
    seekPending:!!pendingSeek,seekRequest:lastSeekId,playbackState:playback.snapshot(),fontSize,background:{...background}})};
  listen(window,'focus',resyncPage);
  listen(document,'visibilitychange',resyncPage);
  listen(window,'beforeunload',dispose);
})();
