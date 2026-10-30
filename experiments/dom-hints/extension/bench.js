globalThis.requestGikeyBenchmark=async tabId=>{
  const start=performance.timeOrigin+performance.now();
  const result=await chrome.runtime.sendMessage({type:'benchmark',tabId});
  if(result.error)throw Error(result.error);
  return {...result,messageToFirstMs:result.top.paintOpportunityAt-start};
};
