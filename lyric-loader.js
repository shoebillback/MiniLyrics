/* MiniLyrics. GPL-3.0-or-later. Own the one active request and bounded song cache. */
window.MiniLyricsLoader=options=>{
  'use strict';
  const {lyrics,lyricState,publishLyrics,refreshStatus,playerFor,hasLyrics}=options;
  const LYRIC_TIMEOUT_MS=8000,CLIENT_LYRIC_TIMEOUT_MS=1500,LYRIC_RETRY_DELAYS=[1000,2500],LYRIC_CACHE_LIMIT=24;
  const lyricCache=new Map();
  let lyricTask=null;
  function cancelLyrics(){lyricTask?.cancel();lyricTask=null;}
  function cacheLyrics(key,result){
    lyricCache.delete(key);
    lyricCache.set(key,result);
    if(lyricCache.size>LYRIC_CACHE_LIMIT)lyricCache.delete(lyricCache.keys().next().value);
  }
  function publishResult(key,result,source){
    lyricState.error='';lyricState.transport=source;
    cacheLyrics(key,result);publishLyrics(result);
  }
  function createLyricTask(id,userId,key,transport){
    const task={
      timer:null,controller:null,checkedClient:false,
      active:()=>lyricTask===task,
      setTimer(fn,ms){clearTimeout(task.timer);task.timer=setTimeout(fn,ms);},
      clearAttempt(){
        clearTimeout(task.timer);task.timer=null;task.controller=null;
      },
      cancel(){
        const ctrl=task.controller;
        task.clearAttempt();ctrl?.abort();
      },
      commit(result,source){
        if(!task.active())return;
        lyricTask=null;
        publishResult(key,result,source);
      },
      tryClientCache(onMiss){
        let lookup;
        if(!userId&&!task.checkedClient){
          task.checkedClient=true;
          try{lookup=playerFor()?.getCachedLyrics?.(id);}catch{}
        }
        if(!lookup){onMiss();return;}
        let finished=false;
        function finish(payload){
          if(finished||!task.active())return;
          finished=true;task.clearAttempt();
          let result;
          if(payload)try{result=lyrics.parseLyrics(payload);}catch{}
          if(result&&result.mode!=='empty'){task.commit(result,'client-cache');return;}
          onMiss();
        }
        task.setTimer(()=>finish(null),CLIENT_LYRIC_TIMEOUT_MS);
        Promise.resolve(lookup).then(finish,()=>finish(null));
      },
      startAttempt(index){
        if(!task.active())return;
        const controller=new AbortController();task.controller=controller;
        const current=()=>task.active()&&task.controller===controller;
        const onFail=(error,timedOut=false)=>{
          if(!current())return;
          task.clearAttempt();
          if(timedOut)controller.abort();
          lyricState.error=String(error?.message??error);
          task.tryClientCache(()=>{
            if(!task.active())return;
            const delay=LYRIC_RETRY_DELAYS[index];
            if(delay!==undefined&&error?.retryable!==false&&error?.name!=='AbortError'){
              console.debug('[MiniLyrics] 歌词请求失败，将重试',id,lyricState.error);
              task.setTimer(()=>task.startAttempt(index+1),delay);
              if(!hasLyrics())publishLyrics({mode:'loading',lines:[]});
              else refreshStatus();
              return;
            }
            lyricTask=null;console.warn('[MiniLyrics] 歌词获取失败',id,lyricState.error);
            publishLyrics({mode:'error',lines:[]});
          });
        };
        task.setTimer(()=>onFail(new Error('歌词请求超时（8 秒）'),true),LYRIC_TIMEOUT_MS);
        lyrics.fetchLyrics(id,{signal:controller.signal,userId}).then(result=>{
          if(!current())return;
          task.clearAttempt();
          if(result.mode==='empty')task.tryClientCache(()=>task.commit(result,transport));
          else task.commit(result,transport);
        },onFail);
      }
    };
    return task;
  }
  function load(song,clearHost){
    cancelLyrics();
    const id=song.lyricId,userId=song.lyricUserId;
    if(!id){publishLyrics({mode:'unsupported',lines:[]});return;}
    const key=userId?'cloud:'+userId+':'+id:id;
    const transport=userId?'cloud':'direct';
    const cached=lyricCache.get(key);
    if(cached)return publishResult(key,cached,'memory');
    if(clearHost&&lyricState.mode!=='loading')publishLyrics({mode:'loading',lines:[]});
    else{lyricState.mode='loading';refreshStatus();}
    const task=createLyricTask(id,userId,key,transport);
    lyricTask=task;
    task.startAttempt(0);
  }
  return {cancelLyrics,load};
};
