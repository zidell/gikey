// No content polling, timers, MutationObservers or connections while idle.
const runs=new Map();
function framePrefix(id){
  const alphabet='abcdefghijklmnopqrstuvwxy';let code='';
  for(let i=0;i<5;i++){code=alphabet[id%25]+code;id=Math.floor(id/25);}
  if(id)throw Error('Frame namespace capacity exceeded');
  return 'z'+code;
}
chrome.runtime.onMessage.addListener((message,sender,reply)=>{
  if(message.type==='frame-namespace'){reply(framePrefix(sender.frameId));return;}
  if(message.type==='clear-hints'&&sender.tab){
    const job=runs.get(sender.tab.id);if(job)job.cancelled=true;
    clearAll(sender.tab.id).then(()=>reply({}),()=>reply({}));return true;
  }
  if(message.type==='benchmark'&&sender.url===chrome.runtime.getURL('bench.html')){
    benchmark(message.tabId).then(reply,error=>reply({error:String(error)}));return true;
  }
});
function clearAll(tabId){return chrome.scripting.executeScript({target:{tabId,allFrames:true},func:()=>globalThis.__gikeyDom?.clear()});}
async function run(tabId,job){
  try{
  const start=performance.now();
  // First paint depends only on the top document; slow child frames follow.
  const first=await chrome.scripting.executeScript({target:{tabId},files:['collector.js','show.js']});
  const top=first.find(r=>r.frameId===0)?.result;
  const firstMs=performance.now()-start;
  if(job.cancelled)throw Error('Cancelled');
  let extra=[],frameError='';
  try{
    const frames=await chrome.scripting.executeScript({target:{tabId,allFrames:true},files:['collector.js']});
    const children=frames.filter(r=>r.frameId!==0).map(r=>r.frameId);
    if(job.cancelled)throw Error('Cancelled');
    extra=children.length?await chrome.scripting.executeScript({target:{tabId,frameIds:children},files:['show.js']}):[];
  }catch(error){frameError=String(error);}
  const result={firstMs,completeMs:performance.now()-start,top,frameError,frames:extra.map(r=>({frameId:r.frameId,...r.result}))};
  await chrome.scripting.executeScript({target:{tabId},func:result=>globalThis.__gikeyDom?.report(result),args:[result]});
  return result;
  }finally{if(job.cancelled)await clearAll(tabId).catch(()=>{});}
}
async function benchmark(tabId){
  if(runs.has(tabId))return runs.get(tabId).pending;
  const job={cancelled:false},pending=run(tabId,job);job.pending=pending;runs.set(tabId,job);
  try{return await pending;}finally{runs.delete(tabId);}
}
chrome.action.onClicked.addListener(tab=>benchmark(tab.id).catch(console.error));
chrome.commands.onCommand.addListener(async command=>{
  if(command!=='show-hints')return;
  const [tab]=await chrome.tabs.query({active:true,lastFocusedWindow:true});
  if(tab)await benchmark(tab.id).catch(console.error);
});
