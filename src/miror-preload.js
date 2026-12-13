'use strict';

const { contextBridge, ipcRenderer } = require('electron');
contextBridge.exposeInMainWorld('portrait', {
  model: () => ipcRenderer.invoke('miror-model'),
  finish: (pixels, error) => ipcRenderer.send('miror-result', pixels, error)
});
