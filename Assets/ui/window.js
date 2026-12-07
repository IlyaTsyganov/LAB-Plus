(() => {
  'use strict';
  const ui=WorkspaceUI,root=document.getElementById('control-root');
  window.chrome.webview.addEventListener('message',event=>{
    if(event.data.kind==='state'){
      ui.retainControls(event.data.retainedIds);
      const state=event.data.state;ui.text(document.getElementById('tool-title'),state.title);ui.text(document.getElementById('tool-subtitle'),state.subtitle);
      ui.text(document.getElementById('app-version'),state.appVersion);
      document.querySelector('.desktop-app').classList.toggle('dialog-window',!!state.dialog);
      document.querySelector('.desktop-app').classList.toggle('compact-dialog',!!state.compactDialog);
      document.querySelector('.desktop-app').dataset.tool=state.tool;
      ui.renderControls(root,state.tree);
      ui.rendered();
    }else if(event.data.kind==='error')ui.text(document.getElementById('feedback'),event.data.text);
  });
  ui.wireWindow();ui.ready();
})();
