(() => {
  if (globalThis.__gikeyDom) return;
  const selector = 'a[href],area[href],button,input:not([type="hidden"]),select,textarea,summary,' +
    '[role="button"],[role="link"],[role="checkbox"],[role="radio"],[role="switch"],' +
    '[role="combobox"],[role="tab"],[role="menuitem"],[contenteditable="true"],' +
    '[onclick],[onmousedown],[onpointerdown],[tabindex]';
  let state = null;
  const parent = el => el.parentElement || el.getRootNode()?.host || null;
  const rect = r => ({x:r.left,y:r.top,width:r.width,height:r.height});
  const intersects = (a,b) => ({x:Math.max(a.x,b.x),y:Math.max(a.y,b.y),
    width:Math.min(a.x+a.width,b.x+b.width)-Math.max(a.x,b.x),
    height:Math.min(a.y+a.height,b.y+b.height)-Math.max(a.y,b.y)});
  function collect() {
    const start = performance.now(), styles = new WeakMap(), clips = new WeakMap(), inertCache = new WeakMap();
    const style = el => {if(!styles.has(el))styles.set(el,getComputedStyle(el));return styles.get(el);};
    const viewport={x:0,y:0,width:innerWidth,height:innerHeight};
    let examined=0, truncated=false;
    function clipFor(el) {
      if(!el)return viewport;
      if(clips.has(el))return clips.get(el);
      const s=style(el);let clip=clipFor(parent(el));
      if(el!==document.body&&el!==document.documentElement&&/(hidden|clip|auto|scroll)/.test(s.overflowX+' '+s.overflowY)){
        const r=el.getBoundingClientRect(), sx=el.offsetWidth?r.width/el.offsetWidth:1,sy=el.offsetHeight?r.height/el.offsetHeight:1;
        const box={x:r.left+el.clientLeft*sx,y:r.top+el.clientTop*sy,width:el.clientWidth*sx,height:el.clientHeight*sy};
        const bounded=intersects(clip,box);
        if(s.overflowX!=='visible'){clip={...clip,x:bounded.x,width:bounded.width};}
        if(s.overflowY!=='visible'){clip={...clip,y:bounded.y,height:bounded.height};}
      }
      clips.set(el,clip);return clip;
    }
    function hit(el,x,y){
      let h=document.elementFromPoint(x,y);
      while(h?.shadowRoot){const deep=h.shadowRoot.elementFromPoint(x,y);if(!deep||deep===h)break;h=deep;}
      for(let p=h;p;p=parent(p))if(p===el)return true;
      return false;
    }
    function inert(el){
      if(!el)return false;
      if(!inertCache.has(el))inertCache.set(el,el.hasAttribute('inert')||el.getAttribute('aria-disabled')==='true'||inert(parent(el)));
      return inertCache.get(el);
    }
    const candidates=[],roots=[document];
    for(let ri=0;ri<roots.length;ri++){
      const root=roots[ri];
      for(const el of root.querySelectorAll(selector)){
        if(++examined>4000||performance.now()-start>250){truncated=true;break;}
        if(el.matches(':disabled')||inert(el))continue;
        // tabindex alone is focus evidence, not proof of a click action.
        if(!el.matches(selector.replace(',[tabindex]',''))&&!el.isContentEditable)continue;
        if(typeof el.checkVisibility==='function'&&!el.checkVisibility({opacityProperty:true,visibilityProperty:true,contentVisibilityAuto:true}))continue;
        const s=style(el);if(s.visibility!=='visible'||s.display==='none'||Number(s.opacity)===0)continue;
        // Fixed elements use the viewport unless a transformed ancestor contains them.
        let p=parent(el);
        if(s.position==='fixed'){
          while(p&&style(p).transform==='none'&&style(p).perspective==='none'&&!/(paint|layout|strict|content)/.test(style(p).contain))p=parent(p);
        }
        const clip=clipFor(p);
        for(const r of el.getClientRects()){
          const b=intersects(rect(r),clip);if(b.width<3||b.height<3)continue;
          const x=b.x+b.width/2,y=b.y+b.height/2;
          if(!hit(el,x,y))continue;
          candidates.push({element:el,box:b,point:{x,y},name:(el.getAttribute('aria-label')||el.getAttribute('alt')||el.innerText||el.tagName).trim().slice(0,100)});
          break;
        }
      }
      if(truncated)break;
      // Walking elements for open shadow roots performs no style/layout reads.
      const walker=document.createTreeWalker(root,NodeFilter.SHOW_ELEMENT);
      let el;while((el=walker.nextNode())){
        if(el.shadowRoot)roots.push(el.shadowRoot);
        if(performance.now()-start>250){truncated=true;break;}
      }
      if(truncated)break;
    }
    candidates.sort((a,b)=>a.box.y-b.box.y||a.box.x-b.box.x);
    return {candidates,examined,truncated,collectMs:performance.now()-start};
  }
  function clear(){
    if(!state)return;
    state.abort.abort();state.host.remove();state.finish?.();state=null;
  }
  function cancelAll(){
    if(!state)return;
    clear();chrome.runtime.sendMessage({type:'clear-hints'}).catch(()=>{});
  }
  async function show(prefix=''){
    clear();const start=performance.now(), scan=collect();
    const host=document.createElement('div');host.setAttribute('data-gikey-dom-experiment','');
    host.setAttribute('aria-hidden','true');
    host.style.cssText='all:initial!important;position:fixed!important;inset:0!important;pointer-events:none!important;z-index:2147483647!important;';
    const shadow=host.attachShadow({mode:'closed'}), sheet=document.createElement('style');
    sheet.textContent='span{all:initial;position:absolute;box-sizing:border-box;background:#ffe56b;color:#111;border:1px solid #624e00;border-radius:3px;padding:1px 3px;font:bold 13px monospace;line-height:16px;white-space:nowrap;pointer-events:none}';
    shadow.append(sheet);
    const alphabet='abcdefghijklmnopqrstuvwxy',base=alphabet.length;
    let width=1;while(base**width<scan.candidates.length)width++;
    const code=i=>{let s='';for(let n=0;n<width;n++){s=alphabet[i%base]+s;i=Math.floor(i/base);}return prefix+s;};
    scan.candidates.forEach((t,i)=>{const label=document.createElement('span');label.textContent=code(i);label.style.left=Math.max(0,t.box.x)+'px';label.style.top=Math.max(0,t.box.y)+'px';shadow.append(label);});
    document.documentElement.append(host);
    const abort=new AbortController();state={host,shadow,abort};
    const options={capture:true,signal:abort.signal};
    addEventListener('keydown',e=>{if(e.key==='Escape')cancelAll();},options);
    for(const event of ['scroll','resize','pagehide'])addEventListener(event,cancelAll,options);
    document.addEventListener('visibilitychange',cancelAll,options);
    const current=state;
    let painted=false;
    await new Promise(resolve=>{
      let first=0,second=0;
      const timeout=setTimeout(()=>{current.finish();if(state===current)clear();},250);
      current.finish=()=>{cancelAnimationFrame(first);cancelAnimationFrame(second);clearTimeout(timeout);resolve();};
      first=requestAnimationFrame(()=>{second=requestAnimationFrame(()=>{painted=true;current.finish();});});
    });
    return {count:scan.candidates.length,names:scan.candidates.map(t=>t.name),collectMs:scan.collectMs,
      paintOpportunityMs:performance.now()-start,paintOpportunityAt:performance.timeOrigin+performance.now(),truncated:scan.truncated,examined:scan.examined,
      displayed:painted&&state===current,labels:scan.candidates.map((_,i)=>code(i))};
  }
  function report(result){
    if(!state)return;
    const label=document.createElement('span');
    label.textContent=`Gikey DOM test: FIRST ${Math.round(result.firstMs)} ms / DOM ${Math.round(result.top.collectMs)} ms / ${result.top.count} targets / ALL ${Math.round(result.completeMs)} ms`;
    label.style.cssText='left:10px;bottom:10px;top:auto;background:#b8f7cc';
    state.shadow.append(label);
  }
  globalThis.__gikeyDom={show,clear,report};
})();
