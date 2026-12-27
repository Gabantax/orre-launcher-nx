'use strict';
const { contextBridge, ipcRenderer } = require('electron');
contextBridge.exposeInMainWorld('maker', {
  first: () => ipcRenderer.invoke('first'),
  look: options => ipcRenderer.invoke('look', options),
  pick: (kind, now) => ipcRenderer.invoke('pick', kind, now),
  start: options => ipcRenderer.invoke('start', options),
  stop: () => ipcRenderer.invoke('stop'),
  progress: share => ipcRenderer.invoke('progress', share),
  open: out => ipcRenderer.invoke('open', out),
  onEvent: tell => ipcRenderer.on('event', (_event, event) => tell(event))
});
