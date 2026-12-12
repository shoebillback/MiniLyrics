/* MiniLyrics. GPL-3.0-or-later. Each socket negotiates independently. */
window.MiniLyricsProtocol=(()=>{
  'use strict';
  const v2=new WeakSet();
  function probe(port,own,fontSize,ownsWindow){
    const ws=new WebSocket(`ws://127.0.0.1:${port}/`);
    return new Promise(resolve=>{
      let settled=false;
      function finish(ok){
        if(settled)return;
        settled=true;
        clearTimeout(timeout);
        if(!ok)ws.close();
        resolve(ok?ws:null);
      }
      const timeout=setTimeout(()=>finish(false),800);
      ws.onopen=()=>{
        if(!own||!ownsWindow(own)){finish(true);return;}
        ws.onmessage=e=>{
          let reply;
          try{reply=JSON.parse(e.data);}catch{return;}
          if(reply?.type!=='host-state'||reply.accepted!==true)return;
          if(reply.protocol===2)v2.add(ws);
          finish(true);
        };
        try{
          ws.send(JSON.stringify({type:'hello',token:own.token,protocol:2}));
          ws.send(JSON.stringify({type:'font',size:fontSize}));
        }catch{finish(false);}
      };
      ws.onerror=()=>finish(false);
      ws.onclose=()=>finish(false);
    });
  }
  function channel(ws){
    const modern=v2.has(ws);
    let seq=0,lastSentAt=performance.now(),batch=null,anchor=null;
    const encode=m=>JSON.stringify(m,(_,v)=>typeof v==='string'?window.MiniLyricsCore.wellFormed(v):v);
    function transmit(message,encoded){
      if(modern)++seq;
      ws.send(encoded??encode(modern?{...message,seq}:message));
      lastSentAt=performance.now();
    }
    function send(message){
      if(ws.readyState!==1)return;
      if(batch){batch.push(message);return;}
      try{transmit(message);}
      catch(error){console.debug('[MiniLyrics] WebSocket',error);ws.close();}
    }
    function snapshot(collect){
      if(!modern){collect();return;}
      const items=[];
      batch=items;
      try{collect();}finally{batch=null;}
      // Each item is also a legal delta. Fall back to separate frames when
      // the combined UTF-8 envelope could exceed the host's 4 MiB limit.
      const envelope={type:'snapshot',items};
      try{
        const encoded=encode({...envelope,seq:seq+1});
        if(encoded.length>1300000){
          for(const item of items)send(item);
        }else transmit(envelope,encoded);
      }catch(error){console.debug('[MiniLyrics] Snapshot',error);ws.close();}
    }
    function clock(m,regular=false){
      const now=performance.now();
      if(modern&&regular&&anchor&&m.playing&&m.valid&&!m.seekState&&
         anchor.playing&&anchor.valid&&!anchor.seekState&&m.songId===anchor.songId&&
         m.duration===anchor.duration&&m.offset===anchor.offset&&m.seekRequest===anchor.seekRequest){
        const elapsed=now-anchor.at;
        // Compare with the last transmitted anchor, never a suppressed one.
        if(elapsed>=0&&elapsed<1000&&Math.abs(m.position-anchor.position-elapsed)<8)return;
      }
      anchor={...m,at:now};
      send(m);
    }
    function heartbeat(){
      if(performance.now()-lastSentAt>=(modern?10000:1000))send({type:'ping'});
    }
    return {send,snapshot,clock,heartbeat};
  }
  return {probe,channel};
})();
