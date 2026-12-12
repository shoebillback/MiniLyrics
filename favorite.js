/* MiniLyrics. GPL-3.0-or-later. Observers and fallback timers have a single owner. */
window.MiniLyricsFavorite=options=>{
  'use strict';
  const {songId,connected,send}=options;
  const FAVORITE_BUTTON_SELECTOR='[data-testid="tid_redstar_btn"], footer [data-testid*="redstar"], footer [aria-label="喜欢"], footer [aria-label="取消喜欢"]';
  let likeState={songId:'',available:false,liked:false},likeObserver=null,likeTarget=null,likeSyncTimers=[];
  function findFavoriteButton(){
    try{return document.querySelector?.(FAVORITE_BUTTON_SELECTOR)??null;}catch{return null;}
  }
  function readLikeState(observed){
    if(!songId())return {available:false,liked:false,button:null};
    const btn=observed?.isConnected&&observed===likeTarget?observed:findFavoriteButton();
    if(!btn||btn.disabled||btn.getAttribute?.('aria-disabled')==='true')return {available:false,liked:false,button:null};
    const icon=btn.querySelector?.('[role="img"], svg');
    const labels=[btn.getAttribute?.('aria-label'),icon?.getAttribute?.('aria-label'),icon?.getAttribute?.('title'),icon?.querySelector?.('title')?.textContent].filter(Boolean).join(' ');
    const liked=btn.getAttribute?.('aria-pressed')==='true'||!!btn.classList?.contains?.('loved')||/取消(?:喜欢|收藏)|已(?:喜欢|收藏)|liked|unlike/i.test(labels);
    return {available:true,liked,button:btn};
  }
  function clearLikeTimers(){
    for(const id of likeSyncTimers)clearTimeout(id);
    likeSyncTimers=[];
  }
  function disconnectLikeObserver(){
    likeObserver?.disconnect();likeObserver=null;likeTarget=null;
  }
  function resetLikeState(){
    clearLikeTimers();disconnectLikeObserver();
    likeState={songId:'',available:false,liked:false};
  }
  function watchLikeButton(btn){
    if(!connected()||!btn||btn===likeTarget||typeof MutationObserver!=='function')return;
    // Observe the favorite button element only when present so unrelated DOM observers stay untouched.
    disconnectLikeObserver();
    let scheduled=false;
    likeObserver=new MutationObserver(()=>{
      if(scheduled||!connected())return;
      scheduled=true;
      Promise.resolve().then(()=>{scheduled=false;if(connected()&&btn===likeTarget)sendLike(false,btn);});
    });
    try{
      likeObserver.observe(btn,{attributes:true,subtree:true,attributeFilter:['class','aria-pressed','aria-label','aria-disabled','disabled','title']});
      likeTarget=btn;
    }catch{disconnectLikeObserver();}
  }
  function sendLike(force=false,observed=null){
    if(!connected())return;
    const next=readLikeState(observed);
    if(next.button)watchLikeButton(next.button);
    else disconnectLikeObserver();
    if(!force&&likeState.songId===songId()&&likeState.available===next.available&&likeState.liked===next.liked)return;
    likeState={songId:songId(),available:next.available,liked:next.liked};
    send({type:'like',songId:songId(),liked:next.liked,available:next.available});
  }
  function toggle(){
    const btn=findFavoriteButton();
    if(btn&&!btn.disabled&&btn.getAttribute?.('aria-disabled')!=='true'){
      btn.click?.();
      clearLikeTimers();
      likeSyncTimers.push(setTimeout(()=>sendLike(),120),setTimeout(()=>sendLike(),500));
    }else sendLike(true);
  }
  return {sendLike,resetLikeState,toggle};
};
