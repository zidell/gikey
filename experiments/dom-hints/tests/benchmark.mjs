import {chromium} from 'playwright';
import {createServer} from 'node:http';
import {readFile,mkdtemp,mkdir,writeFile,rm} from 'node:fs/promises';
import {resolve,dirname} from 'node:path';
import {fileURLToPath} from 'node:url';
import {tmpdir} from 'node:os';
import assert from 'node:assert/strict';

const root=resolve(dirname(fileURLToPath(import.meta.url)),'../../..');
const extension=resolve(root,'experiments/dom-hints/extension');
const output=resolve(root,'experiments/dom-hints/results');
const live=process.argv.includes('--live');
const server=createServer(async(req,res)=>{
  res.setHeader('Content-Type','text/html; charset=utf-8');
  if(req.url==='/stress'){
    const buttons=Array.from({length:48},(_,i)=>'<div role="group">'.repeat(24)+`<button>Stress ${i+1}</button>`+'</div>'.repeat(24)).join('');
    res.end(`<!doctype html><title>Deep DOM stress</title><style>body{margin:15px}.grid{display:grid;grid-template-columns:repeat(8,1fr);gap:8px}button{height:60px;width:120px}</style><div class="grid">${buttons}</div>`+'<div><span>passive</span></div>'.repeat(12000));return;
  }
  if(req.url==='/clipping'){
    res.end(`<!doctype html><title>Clipping and frames</title><style>body{margin:10px}</style>
      <div style="width:120px;height:40px;overflow:hidden"><button style="margin-left:105px;width:100px;height:35px">Partial button</button></div>
      <div style="opacity:0"><button>Transparent button</button></div>
      <div inert><button>Inert button</button></div>
      <div inert id="inert-shadow"></div><script>document.querySelector('#inert-shadow').attachShadow({mode:'open'}).innerHTML='<button>Inert shadow button</button>';</script>
      <div style="position:relative;left:-500px"><button style="position:relative;left:500px">Overflow child</button></div>
      <div style="overflow:hidden;width:1px;height:1px"><button style="position:fixed;left:200px;top:100px">Fixed child</button></div>
      <iframe style="width:400px;height:100px" src="http://localhost:${server.address().port}/cross"></iframe>
      <iframe style="display:none" src="/cross"></iframe>`);return;
  }
  if(req.url==='/cross'){res.end('<button>Cross origin button</button>');return;}
  const files={'/discovery':'web-hints.html','/latency':'hint-latency.html'};
  try{res.end(await readFile(resolve(root,'tests/fixtures',files[req.url]||'not-found')));}catch{res.statusCode=404;res.end('Not found');}
});
await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
const profile=await mkdtemp(resolve(tmpdir(),'gikey-dom-test-'));
let context;
const reports=[];
try{
  await mkdir(output,{recursive:true});
  context=await chromium.launchPersistentContext(profile,{channel:'chromium',headless:true,
    viewport:{width:1829,height:1029},args:[`--disable-extensions-except=${extension}`,`--load-extension=${extension}`]});
  const worker=context.serviceWorkers()[0]||await context.waitForEvent('serviceworker');
  const id=new URL(worker.url()).host;
  const harness=await context.newPage();await harness.goto(`chrome-extension://${id}/bench.html`);
  const page=await context.newPage();
  const cdp=await context.newCDPSession(harness);
  const base=`http://127.0.0.1:${server.address().port}`;
  const expectedDiscovery=['Native button','Custom click action','ARIA button','Visible child of empty parent',
    'Outside layout wrapper','Shadow button','Frame button','Pagination 3','Clickable image','Standard textarea'];
  async function measure(label,url,expected,rounds=5){
    const response=await page.goto(url,{waitUntil:'domcontentloaded',timeout:45000});
    await page.waitForLoadState('load',{timeout:15000}).catch(()=>{});
    await page.bringToFront();
    const tabId=await harness.evaluate(async url=>(await chrome.tabs.query({})).find(t=>t.url===url)?.id,page.url());
    assert.ok(tabId,'Test page tab missing');
    const series=[];
    for(let i=0;i<rounds;i++){
      let workerStopped=false;
      if(i===0){
        for(const w of context.serviceWorkers())w.once('close',()=>{workerStopped=true;});
        await cdp.send('ServiceWorker.enable');await cdp.send('ServiceWorker.stopAllWorkers');
      }
      const start=performance.now();
      const result=await harness.evaluate(id=>requestGikeyBenchmark(id),tabId);
      const roundTripMs=performance.now()-start;
      assert.ok(result.top?.displayed,`${label}: top hints not painted`);
      assert.ok(!result.top.truncated,`${label}: incomplete top scan`);
      const frames=[result.top,...result.frames.filter(f=>f.displayed)];
      assert.ok(frames.every(f=>!f.truncated),`${label}: incomplete frame scan`);
      const names=new Set(frames.flatMap(f=>f.names));
      for(const name of expected)assert.ok(names.has(name),`${label}: missing ${name}`);
      for(const name of ['Covered button','Disabled button','Passive image','Transparent button','Inert button','Inert shadow button'])assert.ok(!names.has(name),`${label}: included ${name}`);
      assert.ok(result.completeMs<1500,`${label}: child-frame completion stalled`);
      const codes=frames.flatMap(f=>f.labels);assert.equal(new Set(codes).size,codes.length,'Frame hint collision');
      series.push({firstMs:result.messageToFirstMs,collectMs:result.top.collectMs,completeMs:result.completeMs,
        roundTripMs,topTargets:result.top.count,childTargets:result.frames.reduce((n,f)=>n+f.count,0),workerRestart:workerStopped});
      // Remove overlays through their ordinary cancellation path.
      await page.keyboard.press('Escape');
      for(const frame of page.frames())await frame.locator('[data-gikey-dom-experiment]').waitFor({state:'detached',timeout:3000});
      assert.equal(await page.locator('[data-gikey-dom-experiment]').count(),0,'Overlay/listeners survived Escape');
    }
    const summary={label,url:page.url(),title:await page.title(),httpStatus:response.status(),nodeCount:await page.locator('*').count(),series};
    reports.push(summary);
    const times=series.map(r=>r.firstMs).sort((a,b)=>a-b);
    console.log(JSON.stringify({label,nodes:summary.nodeCount,firstMs:series.map(r=>Math.round(r.firstMs)),
      medianMs:Math.round(times[Math.floor(times.length/2)]),maxMs:Math.round(times.at(-1)),counts:series.map(r=>r.topTargets)}));
    assert.ok(Math.max(...times)<500,`${label}: 500ms goal missed`);
    return tabId;
  }
  await measure('discovery',base+'/discovery',expectedDiscovery);
  await measure('48 six-level buttons',base+'/latency',Array.from({length:48},(_,i)=>`Latency target ${i+1}`));
  await measure('deep 25000-node layout',base+'/stress',Array.from({length:48},(_,i)=>`Stress ${i+1}`));
  await measure('clipping and cross-origin frame',base+'/clipping',['Partial button','Overflow child','Fixed child','Cross origin button']);
  if(live){
    const tab=await measure('Etoland requested page','https://etoland.co.kr/b/etohumor07/view/-9541629',[],8);
    await page.screenshot({path:resolve(output,'etoland-hints.png')});
    console.log(JSON.stringify({liveTitle:await page.title(),httpStatus:reports.at(-1).httpStatus}));
    assert.ok(reports.at(-1).series.every(r=>r.topTargets>20),'Live site did not expose a representative page');
    await harness.evaluate(id=>requestGikeyBenchmark(id),tab);
    await page.screenshot({path:resolve(output,'etoland-hints.png')});
  }
  await writeFile(resolve(output,'benchmark.json'),JSON.stringify({browser:context.browser().version(),headless:true,
    metric:'Extension message dispatch through second requestAnimationFrame; excludes native Gikey hotkey/IPC and physical presentation',reports},null,2));
  console.log('PASS: visible targets, clipping, open shadow DOM, same/cross-origin frames, unique codes, Escape cleanup; no native tray restart');
}finally{
  await context?.close();await new Promise(resolve=>server.close(resolve));await rm(profile,{recursive:true,force:true});
}
