/* MiniLyrics. GPL-3.0-or-later. Configuration panel UI and theme lifetime. */
window.MiniLyricsSettingsView=()=>{
    'use strict';
    const create=(tag,className,text)=>{
      const element=document.createElement(tag);
      if(className)element.className=className;
      if(text!==undefined)element.textContent=text;
      return element;
    };
    const el=create('div');
    const setTheme=value=>{
      const next='ml-config '+(value?'ml-dark':'ml-light');
      if(el.className!==next)el.className=next;
    };
    let dark=window.matchMedia?.('(prefers-color-scheme: dark)').matches??false;
    try{
      const theme=window.localStorage?.getItem('currentTheme');
      if(theme)dark=/^dark/i.test(theme);
    }catch{}
    setTheme(dark);
    const colorChannels=value=>value.match(/^rgba?\(([^)]+)\)$/i)?.[1].split(',').map(Number);
    const luminance=rgb=>[.2126,.7152,.0722].reduce((sum,weight,index)=>{
      const channel=rgb[index]/255;
      return sum+weight*(channel<=.04045?channel/12.92:((channel+.055)/1.055)**2.4);
    },0);
    let observer=null,disposed=false;
    const disconnectTheme=()=>{observer?.disconnect();observer=null;};
    const attachThemeObserver=()=>{
      if(observer||typeof MutationObserver!=='function')return;
      observer=new MutationObserver(()=>{
        if(!el.isConnected){disconnectTheme();return;}
        syncTheme();
      });
      for(const node of [document.documentElement,document.body]){
        if(node)observer.observe(node,{attributes:true,attributeFilter:['class','style']});
      }
    };
    const syncTheme=(attempt=0)=>{
      if(disposed)return;
      if(!el.isConnected){
        disconnectTheme();
        if(attempt<8)window.requestAnimationFrame?.(()=>syncTheme(attempt+1));
        return;
      }
      attachThemeObserver();
      if(typeof window.getComputedStyle!=='function')return;
      // Skin names may not describe the active palette. Read the mounted panel,
      // including translucent backgrounds layered over its ancestors.
      const text=colorChannels(window.getComputedStyle(el).color);
      const surface=[0,0,0];let uncovered=1;
      for(let parent=el.parentElement;parent&&uncovered>.01;parent=parent.parentElement){
        const rgb=colorChannels(window.getComputedStyle(parent).backgroundColor);
        if(!rgb)continue;
        const alpha=rgb[3]??1;
        const weight=alpha*uncovered;
        for(let i=0;i<3;i++)surface[i]+=rgb[i]*weight;
        uncovered*=1-alpha;
      }
      const foreground=text?luminance(text):null;
      const backdrop=uncovered<=.01?luminance(surface):null;
      if(backdrop!==null&&(foreground===null||Math.abs(backdrop-foreground)>.18))setTheme(backdrop<.23);
      else if(foreground!==null)setTheme(foreground>.35);
    };
    window.requestAnimationFrame?.(()=>syncTheme());
    const style=create('style');
    style.textContent=`
      .ml-config{--ml-text:#1c1d22;--ml-muted:#5b606b;--ml-card:rgba(0,0,0,.035);
        --ml-card-border:rgba(0,0,0,.09);--ml-divider:rgba(0,0,0,.07);
        --ml-control:#fff;--ml-control-hover:#f2f3f6;--ml-control-border:rgba(0,0,0,.15);
        --ml-seg-bg:rgba(0,0,0,.06);--ml-seg-active:#fff;--ml-seg-active-shadow:0 1px 2px rgba(0,0,0,.12);
        --ml-track:rgba(0,0,0,.14);--ml-switch-off:rgba(0,0,0,.22);--ml-thumb:#fff;
        --ml-option-bg:#fff;--ml-option-fg:#1c1d22;--ml-option-hover:#f2f3f6;
        --ml-accent:#d93842;--ml-accent-hover:#c22d36;--ml-accent-ring:rgba(217,56,66,.35);--ml-on-accent:#fff;
        --ml-state:#828794;--ml-connected:#209362;--ml-connected-ring:rgba(32,147,98,.22);
        --ml-alert:#c67617;--ml-alert-ring:rgba(198,118,23,.22);
        color-scheme:light;color:var(--ml-text);background:transparent;box-sizing:border-box;max-width:660px;
        padding:6px clamp(8px,2vw,16px) 16px;font:inherit;font-size:13px;line-height:1.5}
      .ml-config.ml-dark{--ml-text:#f2f3f7;--ml-muted:#a1a6b3;--ml-card:rgba(255,255,255,.048);
        --ml-card-border:rgba(255,255,255,.095);--ml-divider:rgba(255,255,255,.07);
        --ml-control:rgba(255,255,255,.075);--ml-control-hover:rgba(255,255,255,.135);--ml-control-border:rgba(255,255,255,.15);
        --ml-seg-bg:rgba(0,0,0,.28);--ml-seg-active:rgba(255,255,255,.16);--ml-seg-active-shadow:0 1px 2px rgba(0,0,0,.28);
        --ml-track:rgba(255,255,255,.16);--ml-switch-off:rgba(255,255,255,.22);--ml-thumb:#fff;
        --ml-option-bg:#25262b;--ml-option-fg:#f3f4f6;--ml-option-hover:#353740;
        --ml-accent:#e5434c;--ml-accent-hover:#f2545d;--ml-accent-ring:rgba(229,67,76,.45);--ml-on-accent:#fff;
        --ml-state:#8e93a0;--ml-connected:#3ecf8e;--ml-connected-ring:rgba(62,207,142,.25);
        --ml-alert:#f0a84c;--ml-alert-ring:rgba(240,168,76,.25);
        color-scheme:dark}
      .ml-config .ml-head{display:flex;align-items:center;gap:8px;flex-wrap:wrap;margin:0 0 12px}
      .ml-config h2{margin:0;color:var(--ml-text);font-size:18px;line-height:1.3;font-weight:700;letter-spacing:-.01em}
      .ml-config .ml-badge{display:inline-flex;align-items:center;padding:2px 8px;border-radius:999px;
        background:var(--ml-card);border:1px solid var(--ml-card-border);color:var(--ml-muted);
        font-size:11px;font-weight:600;line-height:1.4;font-variant-numeric:tabular-nums}
      .ml-config .ml-actions,.ml-config .ml-links{display:flex;align-items:center;flex-wrap:wrap;gap:7px}
      .ml-config .ml-section{padding:4px 14px;background:var(--ml-card);border:1px solid var(--ml-card-border);border-radius:12px}
      .ml-config .ml-section+.ml-section{margin-top:12px}
      .ml-config h3{display:flex;align-items:center;gap:8px;margin:0;padding:10px 0 7px;color:var(--ml-text);
        font-size:13px;font-weight:700;letter-spacing:.02em}
      .ml-config h3::before{content:'';width:3px;height:12px;border-radius:999px;background:var(--ml-accent);flex:none}
      .ml-config .ml-row{display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:8px 14px;
        padding:10px 0;border-top:1px solid var(--ml-divider)}
      .ml-config .ml-caption{flex:1 1 130px;min-width:0;overflow-wrap:anywhere}
      .ml-config .ml-label{display:block;color:var(--ml-text);font-size:13.5px;font-weight:500}
      .ml-config .ml-hint{display:block;margin-top:2px;color:var(--ml-muted);font-size:12px;line-height:1.4}
      .ml-config .ml-controls{display:inline-flex;align-items:center;flex-wrap:wrap;gap:8px;max-width:100%}
      .ml-config button,.ml-config input[type=number],.ml-config select{box-sizing:border-box;margin:0;
        font:inherit;line-height:1.35;color:var(--ml-text);background:var(--ml-control);
        border:1px solid var(--ml-control-border);
        transition:background-color .15s ease,border-color .15s ease,color .15s ease,box-shadow .15s ease}
      .ml-config .ml-btn{min-height:31px;border-radius:999px;padding:5px 12px;font-size:12.5px;font-weight:500;
        white-space:nowrap;cursor:pointer}
      .ml-config .ml-btn:hover:not(:disabled){background:var(--ml-control-hover)}
      .ml-config .ml-btn:active:not(:disabled){transform:translateY(.5px)}
      .ml-config button.ml-primary{background:var(--ml-accent);border-color:var(--ml-accent);color:var(--ml-on-accent);
        padding-inline:15px;font-weight:600;box-shadow:0 2px 8px var(--ml-accent-ring)}
      .ml-config button.ml-primary:hover:not(:disabled){background:var(--ml-accent-hover);border-color:var(--ml-accent-hover)}
      .ml-config input[type=number]{height:30px;border-radius:8px;padding:3px 6px;font-size:13px;
        text-align:center;font-variant-numeric:tabular-nums;-moz-appearance:textfield}
      .ml-config input[type=number]::-webkit-inner-spin-button,
      .ml-config input[type=number]::-webkit-outer-spin-button{-webkit-appearance:none;margin:0}
      .ml-config input[type=number]:hover,.ml-config input[type=number]:focus{border-color:var(--ml-accent)}
      .ml-config .ml-num-font{width:48px}
      .ml-config .ml-range{appearance:none;width:108px;height:5px;border-radius:999px;background:var(--ml-track);
        outline:none;cursor:pointer;margin:0;border:none;padding:0}
      .ml-config .ml-range::-webkit-slider-thumb{appearance:none;width:15px;height:15px;border-radius:50%;
        background:var(--ml-accent);border:2px solid #fff;box-shadow:0 1px 4px rgba(0,0,0,.3);cursor:pointer;
        transition:transform .12s ease}
      .ml-config .ml-range::-webkit-slider-thumb:hover{transform:scale(1.12)}
      .ml-config .ml-stepper{display:inline-flex;align-items:center;height:30px;border:1px solid var(--ml-control-border);
        border-radius:8px;background:var(--ml-control);overflow:hidden}
      .ml-config .ml-stepper input[type=number]{width:66px;height:100%;border:none;border-inline:1px solid var(--ml-divider);
        border-radius:0;background:transparent}
      .ml-config .ml-stepper input[type=number]:focus{outline:none;background:var(--ml-control-hover)}
      .ml-config .ml-step-btn{width:28px;height:100%;padding:0;border:none;border-radius:0;background:transparent;
        color:var(--ml-muted);font-size:15px;font-weight:500;display:inline-flex;align-items:center;justify-content:center;cursor:pointer}
      .ml-config .ml-step-btn:hover:not(:disabled){background:var(--ml-control-hover);color:var(--ml-text)}
      .ml-config .ml-sr-select{display:none}
      .ml-config .ml-seg{display:inline-flex;align-items:center;flex-wrap:wrap;max-width:100%;padding:3px;gap:2px;
        border-radius:9px;background:var(--ml-seg-bg);border:1px solid var(--ml-divider)}
      .ml-config .ml-seg-btn{border:none;border-radius:6px;padding:4px 10px;min-height:24px;font-size:12.5px;font-weight:500;
        background:transparent;color:var(--ml-muted);white-space:nowrap;cursor:pointer}
      .ml-config .ml-seg-btn:hover:not(:disabled){color:var(--ml-text)}
      .ml-config .ml-seg-btn.ml-seg-active{background:var(--ml-seg-active);color:var(--ml-text);font-weight:600;
        box-shadow:var(--ml-seg-active-shadow)}
      .ml-config .ml-seg-disabled{opacity:.5}
      .ml-config .ml-seg-disabled .ml-seg-btn:disabled{opacity:1}
      .ml-config select.ml-select{appearance:none;min-height:30px;min-width:176px;max-width:100%;border-radius:8px;
        padding:4px 30px 4px 10px;font-size:12.5px;cursor:pointer;
        background-color:var(--ml-option-bg);color:var(--ml-option-fg);
        background-image:url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='10' height='6' viewBox='0 0 10 6'%3E%3Cpath fill='none' stroke='%23888' stroke-width='1.5' stroke-linecap='round' stroke-linejoin='round' d='M1 1l4 4 4-4'/%3E%3C/svg%3E");
        background-repeat:no-repeat;background-position:right 10px center}
      .ml-config select.ml-select:hover:not(:disabled){background-color:var(--ml-option-hover)}
      .ml-config select option,.ml-config select optgroup{background-color:var(--ml-option-bg);color:var(--ml-option-fg)}
      @supports(appearance:base-select){
        .ml-config select.ml-select,.ml-config select.ml-select::picker(select){appearance:base-select}
        .ml-config select.ml-select{display:inline-flex;align-items:center;justify-content:space-between;gap:8px;
          padding-inline:10px;background-image:none}
        .ml-config select.ml-select::picker-icon{color:var(--ml-muted);transition:transform .15s ease}
        .ml-config select.ml-select:open::picker-icon{transform:rotate(180deg)}
        .ml-config select.ml-select::picker(select){margin-top:4px;padding:4px;border:1px solid var(--ml-control-border);
          border-radius:10px;background-color:var(--ml-option-bg);color:var(--ml-option-fg);box-shadow:0 8px 24px rgba(0,0,0,.28)}
        .ml-config select.ml-select option{padding:6px 10px;border-radius:6px}
        .ml-config select.ml-select option:hover,.ml-config select.ml-select option:focus,.ml-config select.ml-select option:checked{
          background-color:var(--ml-option-hover);color:var(--ml-option-fg)}
      }
      .ml-config :focus-visible{outline:2px solid var(--ml-accent);outline-offset:2px}
      .ml-config :disabled{opacity:.5;cursor:default}
      .ml-config .ml-switch{appearance:none;box-sizing:border-box;display:inline-flex;align-items:center;margin:0;
        width:38px;height:22px;border:1px solid transparent;border-radius:999px;background:var(--ml-switch-off);
        padding:2px;cursor:pointer;transition:background-color .16s ease,opacity .16s ease;flex:none}
      .ml-config .ml-switch::before{content:'';width:16px;height:16px;border-radius:50%;background:var(--ml-thumb);
        box-shadow:0 1px 3px rgba(0,0,0,.28);transform:translateX(0);transition:transform .16s ease}
      .ml-config .ml-switch:checked{background:var(--ml-accent)}
      .ml-config .ml-switch:checked::before{transform:translateX(16px)}
      @media(forced-colors:active){.ml-config .ml-switch{appearance:auto}.ml-config .ml-switch::before{content:none}}
      .ml-config .ml-status{position:relative;margin:10px 0 14px;padding:8px 12px 8px 26px;
        background:var(--ml-card);border:1px solid var(--ml-card-border);border-radius:10px;
        color:var(--ml-muted);font-size:12px;line-height:1.45;overflow-wrap:anywhere}
      .ml-config .ml-status::before{content:'';position:absolute;left:11px;top:13px;width:7px;height:7px;border-radius:50%;
        background:var(--ml-state)}
      .ml-config .ml-status-connected::before{background:var(--ml-connected);box-shadow:0 0 0 3px var(--ml-connected-ring)}
      .ml-config .ml-status-alert::before{background:var(--ml-alert);box-shadow:0 0 0 3px var(--ml-alert-ring)}
      .ml-config .ml-footer{display:flex;align-items:center;justify-content:space-between;gap:8px 14px;flex-wrap:wrap;
        margin:14px 2px 0}
      .ml-config .ml-help,.ml-config .ml-links{color:var(--ml-muted);font-size:12px}
      .ml-config .ml-links{gap:12px}
      .ml-config .ml-links a{color:var(--ml-muted);text-decoration:none;border-bottom:1px solid var(--ml-divider);padding-bottom:1px;
        transition:color .15s ease,border-color .15s ease}
      .ml-config .ml-links a:hover{color:var(--ml-accent);border-bottom-color:var(--ml-accent)}
      .ml-config .ml-help{margin:0;overflow-wrap:anywhere}
    `;
    el.append(style);
    const button=(text,onClick,id,className='ml-btn')=>{
      const control=create('button',className,text);
      control.type='button';
      if(id)control.id=id;
      control.onclick=onClick;
      return control;
    };
    const head=create('div','ml-head');
    head.append(create('h2',null,'MiniLyrics 音乐小窗'));
    if(typeof MINILYRICS_VERSION==='string'&&MINILYRICS_VERSION)head.append(create('span','ml-badge','v'+MINILYRICS_VERSION));
    el.append(head);
    const makeSelect=(id,choices,value,className='ml-select')=>{
      const control=create('select',className);control.id=id;
      for(const [v,text]of choices){const option=create('option',null,text);option.value=String(v);control.append(option);}
      control.value=String(value);return control;
    };
    const makeSegmented=(select,choices)=>{
      select.className='ml-sr-select';
      const group=create('div','ml-seg');
      group.setAttribute('role','group');
      const items=[];
      for(const [v,text]of choices){
        const item=create('button','ml-seg-btn',text);
        item.type='button';
        item.onclick=()=>{
          if(select.disabled)return;
          const next=String(v);
          if(select.value!==next){select.value=next;select.onchange?.();}
          else sync();
        };
        items.push([String(v),item]);
        group.append(item);
      }
      const sync=()=>{
        const current=String(select.value),off=!!select.disabled;
        group.className=off?'ml-seg ml-seg-disabled':'ml-seg';
        for(const [value,item]of items){
          const active=value===current;
          item.disabled=off;
          item.className=active?'ml-seg-btn ml-seg-active':'ml-seg-btn';
          item.setAttribute('aria-pressed',active?'true':'false');
        }
      };
      sync();
      return {group,sync};
    };
    const makeSwitch=(id,checked)=>{
      const control=create('input','ml-switch');control.id=id;control.type='checkbox';control.checked=checked;return control;
    };
    const makeNumber=(id,min,max,step,value,className)=>{
      const control=create('input',className);control.id=id;control.type='number';
      control.min=String(min);control.max=String(max);control.step=String(step);control.value=String(value);return control;
    };
    const addRow=(section,text,items,{labelFor,hint}={})=>{
      const row=create('div','ml-row'),caption=create('div','ml-caption'),label=create('label','ml-label',text);
      if(labelFor)label.htmlFor=labelFor;
      caption.append(label);
      const list=Array.isArray(items)?items:[items];
      if(hint){
        const description=create('span','ml-hint',hint);
        if(labelFor)description.id=labelFor+'-hint';
        caption.append(description);
        if(description.id&&list[0]?.setAttribute)list[0].setAttribute('aria-describedby',description.id);
      }
      const controls=create('div','ml-controls');
      controls.append(...list);
      row.append(caption,controls);section.append(row);
    };
    function dispose(){
      disposed=true;
      disconnectTheme();
    }
    return {el,create,button,makeSelect,makeSegmented,makeSwitch,makeNumber,addRow,dispose};
};

// Shared by the first connection dialog and the collapsible settings guide.
window.MiniLyricsGuide=(compact=false)=>{
  const root=document.createElement('div');
  root.className='ml-guide';
  const style=document.createElement('style');
  style.textContent=`
    .ml-guide{font:13px/1.55 "Microsoft YaHei UI",sans-serif;color:inherit}
    .ml-guide .ml-instruction{display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:4px;padding:6px 0}
    .ml-guide kbd{font:inherit;font-size:12px;padding:2px 6px;border:1px solid #9298ad55;border-bottom-width:2px;border-radius:5px;background:#9199b312}
    .ml-guide .ml-note{opacity:.78;margin:9px 0 0;padding-top:9px;border-top:1px solid #9298ad33}
    .ml-guide svg{display:block;width:100%;max-width:420px;height:auto;margin:10px auto}
    .ml-config .ml-guide-toggle{width:100%;display:flex;justify-content:space-between;background:transparent;color:inherit;border:none;cursor:pointer;padding:8px 0;font:inherit;font-weight:600}
    .ml-guide-toggle:after{content:'⌄'}
    .ml-guide-toggle[aria-expanded=true]:after{content:'⌃'}
    .ml-guide[hidden]{display:none}
    dialog#miniLyrics-welcome{position:fixed;inset:0;margin:auto;box-sizing:border-box;width:min(360px,92vw);max-height:86vh;overflow:auto;
      color:#f3f4ff;background:linear-gradient(145deg,#292d48,#16192b);border:1px solid #ffffff24;border-radius:18px;
      padding:22px;box-shadow:0 18px 60px #08091766;font:14px/1.6 "Microsoft YaHei UI",sans-serif;-webkit-app-region:no-drag}
    #miniLyrics-welcome::backdrop{background:#0c102337}
    #miniLyrics-welcome strong{font-size:18px;display:block;margin-bottom:12px}
    #miniLyrics-welcome .ml-dialog-actions{display:flex;justify-content:space-between;margin-top:18px}
    #miniLyrics-welcome button{font:inherit;border:0;border-radius:9px;background:#ffffff12;color:inherit;padding:7px 13px;cursor:pointer}
    #miniLyrics-welcome button:last-child{background:#d1d8ff;color:#181d32}
    #miniLyrics-welcome button:hover{filter:brightness(1.12)}
  `;
  root.append(style);
  if(!compact){
    const diagram=document.createElement('div');
    diagram.innerHTML=`<svg viewBox="0 0 364 168" xmlns="http://www.w3.org/2000/svg" role="img" aria-label="拖动封面移动小窗，双击封面播放或暂停，拖动右下角调整大小">
      <g font-size="12" fill="currentColor"><text x="12" y="14">拖动封面移动小窗 · 双击播放或暂停</text><text x="223" y="163">拖动右下角调整大小</text></g>
      <rect x="8" y="32" width="348" height="104" rx="15" fill="#303754"/>
      <rect x="22" y="46" width="76" height="76" rx="9" fill="#8589bc"/>
      <circle cx="72" cy="69" r="10" fill="#ffe1bf"/><path d="M22 94L45 71 74 104 98 82V113Q98 122 89 122H31Q22 122 22 113Z" fill="#434b80"/>
      <g fill="#e2e6ff"><rect x="114" y="48" width="89" height="5" rx="2.5" opacity=".55"/><rect x="114" y="72" width="165" height="10" rx="5"/><rect x="114" y="91" width="128" height="6" rx="3" opacity=".56"/>
      <rect x="114" y="115" width="143" height="3" rx="1.5" opacity=".45"/><circle cx="178" cy="116.5" r="4"/><path d="M278 112L272 117 278 122V112M299 112V122L307 117ZM326 112V122L332 117Z"/></g>
      <g stroke="#99a6ed" stroke-width="1.6" fill="none"><path d="M59 19V46M345 126V159H338"/><rect x="21" y="45" width="78" height="78" rx="10"/><circle cx="345" cy="126" r="9"/></g>
      <path d="M341 128L347 122M345 130L349 126" stroke="white" stroke-width="1.5"/></svg>`;
    root.append(diagram);
  }
  const rows=compact?[['移动小窗','拖动封面'],['播放或暂停','双击封面']]:[['浏览歌词','滚轮'],['跳转到有时间轴的歌词','点击歌词'],['打开快捷菜单','右键小窗']];
  rows.push(['调整不透明度 ±5%','Ctrl','滚轮'],['快进或快退 5 秒','Shift','滚轮']);
  for(const [label,key,second] of rows){
    const row=document.createElement('div'),action=document.createElement('span');
    row.className='ml-instruction';row.textContent=label;
    if(second||key==='滚轮'){
      for(const name of [key,second].filter(Boolean)){
        if(name===second){const plus=document.createElement('span');plus.textContent=' + ';action.append(plus);}
        const cap=document.createElement('kbd');cap.textContent=name;action.append(cap);
      }
    }else action.textContent=key;
    row.append(action);root.append(row);
  }
  if(!compact){
    const note=document.createElement('p');note.className='ml-note';
    note.textContent='滚动浏览同步歌词后，约 4 秒自动回到当前句。开启鼠标穿透后，点击右上角的指针按钮，或在设置中选择「退出鼠标穿透」。';
    root.append(note);
  }
  return root;
};
