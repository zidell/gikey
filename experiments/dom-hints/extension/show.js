(async () => {
  const namespace=window===window.top?'':await chrome.runtime.sendMessage({type:'frame-namespace'});
  return globalThis.__gikeyDom.show(namespace);
})();
