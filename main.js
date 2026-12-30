const {
  app, BrowserWindow, ipcMain, session, desktopCapturer,
  systemPreferences, shell, globalShortcut, Menu, dialog
} = require('electron');
const path = require('path');
const fs = require('fs');
const { spawn, execFile } = require('child_process');
const control = require('./control');
const updater = require('./updater');
let inCall = false;
updater.setCallChecker(() => inCall);

app.setName('Audio Share');

let win = null;
const sourceCache = new Map();   // desktopCapturer source id -> source
let pendingShare = null;         // what the next getDisplayMedia() call should capture
let controlActive = false;

if (process.env.AUDIOSHARE_SELFTEST) {
  app.commandLine.appendSwitch('use-fake-device-for-media-stream');
  app.commandLine.appendSwitch('use-fake-ui-for-media-stream');
}

function createWindow() {
  const w = new BrowserWindow({
    width: 1280,
    height: 820,
    minWidth: 900,
    minHeight: 600,
    title: 'Audio Share',
    backgroundColor: '#0f1115',
    webPreferences: {
      preload: path.join(__dirname, 'preload.js'),
      contextIsolation: true,
      nodeIntegration: false,
      sandbox: true,
      backgroundThrottling: false
    }
  });

  if (!win) win = w;
  w.loadFile(path.join(__dirname, 'src', 'index.html'));

  // Links (e.g. in chat) open in the normal web browser, never inside the app.
  w.webContents.setWindowOpenHandler(({ url }) => {
    if (/^https?:\/\//i.test(url)) shell.openExternal(url);
    return { action: 'deny' };
  });
  w.webContents.on('will-navigate', (e, url) => {
    if (!url.startsWith('file://')) {
      e.preventDefault();
      if (/^https?:\/\//i.test(url)) shell.openExternal(url);
    }
  });

  w.on('closed', () => {
    if (win === w) { win = null; stopControl(); }
  });
  return w;
}

function setupSession() {
  const ses = session.defaultSession;
  const allowed = new Set(['media', 'display-capture', 'fullscreen', 'clipboard-sanitized-write', 'notifications']);
  ses.setPermissionRequestHandler((_wc, permission, cb) => cb(allowed.has(permission)));
  ses.setPermissionCheckHandler((_wc, permission) => allowed.has(permission));

  // Decides what navigator.mediaDevices.getDisplayMedia() captures.
  ses.setDisplayMediaRequestHandler(async (_request, callback) => {
    const share = pendingShare;
    pendingShare = null;
    try {
      if (share && share.mode === 'screen') {
        const src = sourceCache.get(share.sourceId);
        if (src) return callback({ video: src });
      } else if (share && share.mode === 'loopback' && process.platform === 'win32') {
        const sources = await desktopCapturer.getSources({ types: ['screen'] });
        if (sources[0]) return callback({ video: sources[0], audio: 'loopback' });
      }
    } catch (err) {
      console.error('[display-media]', err);
    }
    callback({});
  });
}

function startControl(displayId) {
  control.start(displayId);
  controlActive = true;
  try {
    globalShortcut.register('CommandOrControl+Shift+X', () => {
      if (win) win.webContents.send('control-hotkey-stop');
      stopControl();
    });
  } catch (_) { /* shortcut may be taken by another app */ }
}

function stopControl() {
  if (!controlActive) return;
  controlActive = false;
  control.stop();
  try { globalShortcut.unregister('CommandOrControl+Shift+X'); } catch (_) {}
}

function registerIpc() {
  ipcMain.handle('get-platform', () => process.platform);
  ipcMain.on('call-state', (_e, v) => { inCall = !!v; });

  ipcMain.handle('ask-media-access', async () => {
    if (process.platform !== 'darwin') return { camera: true, microphone: true };
    const out = {};
    for (const kind of ['microphone', 'camera']) {
      try { out[kind] = await systemPreferences.askForMediaAccess(kind); } catch (_) { out[kind] = false; }
    }
    return out;
  });

  ipcMain.handle('get-sources', async () => {
    // Give up after a while if the system never answers (e.g. screen capture blocked).
    const sources = await Promise.race([
      desktopCapturer.getSources({
        types: ['screen', 'window'],
        thumbnailSize: { width: 320, height: 180 },
        fetchWindowIcons: false
      }),
      new Promise(r => setTimeout(() => r([]), 8000))
    ]).catch(() => []);
    sourceCache.clear();
    return sources
      .filter(s => !(s.name || '').startsWith('Audio Share'))
      .map(s => {
        sourceCache.set(s.id, s);
        return {
          id: s.id,
          name: s.name,
          type: s.id.startsWith('screen') ? 'screen' : 'window',
          displayId: s.display_id || '',
          thumbnail: s.thumbnail && !s.thumbnail.isEmpty() ? s.thumbnail.toDataURL() : ''
        };
      });
  });

  ipcMain.handle('prepare-share', (_e, share) => {
    pendingShare = share;
    return true;
  });

  ipcMain.handle('screen-access-status', () => {
    if (process.platform !== 'darwin') return 'granted';
    try { return systemPreferences.getMediaAccessStatus('screen'); } catch (_) { return 'unknown'; }
  });

  ipcMain.handle('control-check', () => {
    const lib = control.available();
    if (!lib.ok) return { ok: false, reason: 'missing-lib', detail: lib.error };
    if (process.platform === 'darwin') {
      // Passing true shows the macOS prompt that points to Accessibility settings.
      const trusted = systemPreferences.isTrustedAccessibilityClient(true);
      if (!trusted) return { ok: false, reason: 'mac-accessibility' };
    }
    return { ok: true };
  });

  ipcMain.handle('control-start', (_e, displayId) => { startControl(displayId); return true; });
  ipcMain.handle('control-stop', () => { stopControl(); return true; });
  ipcMain.on('control-event', (_e, ev) => { if (controlActive) control.handle(ev); });

  ipcMain.handle('open-privacy-settings', (_e, which) => {
    if (process.platform === 'darwin') {
      const pane = which === 'screen' ? 'Privacy_ScreenCapture' : 'Privacy_Accessibility';
      shell.openExternal(`x-apple.systempreferences:com.apple.preference.security?${pane}`);
    }
    return true;
  });

  // Clears macOS's remembered (possibly stale) screen-recording decision for this
  // app, then restarts so the next Share screen asks again.
  ipcMain.handle('reset-screen-permission', () => new Promise((resolve) => {
    if (process.platform !== 'darwin') return resolve(false);
    execFile('/usr/bin/tccutil', ['reset', 'ScreenCapture', 'com.audioshare.app'], () => {
      app.relaunch();
      app.exit(0);
      resolve(true);
    });
  }));

  ipcMain.handle('open-external', (_e, url) => {
    if (/^https?:\/\//i.test(url)) shell.openExternal(url);
    return true;
  });
}

// ---------------------------------------------------------------- DAW app capture
// A small native helper (native/mac or native/win) copies one app's sound and
// streams raw float32 stereo PCM to us; we forward it to the window.
function captureHelperPath() {
  const name = process.platform === 'win32' ? 'daw-capture.exe' : 'daw-capture';
  return app.isPackaged
    ? path.join(process.resourcesPath, 'native', name)
    : path.join(__dirname, 'native', 'bin', name);
}

let capChild = null;

function stopAppCapture() {
  const c = capChild;
  capChild = null;
  if (!c) return;
  try { c.stdin.end(); } catch (_) {}
  setTimeout(() => { try { c.kill(); } catch (_) {} }, 600);
}

function registerCaptureIpc() {
  ipcMain.handle('daw-apps', () => new Promise((resolve) => {
    const bin = captureHelperPath();
    if (!['darwin', 'win32'].includes(process.platform) || !fs.existsSync(bin)) {
      return resolve({ ok: false, reason: 'unsupported' });
    }
    execFile(bin, ['list'], { timeout: 8000, windowsHide: true }, (err, stdout, stderr) => {
      try {
        const j = JSON.parse(String(stdout).trim() || 'null');
        if (Array.isArray(j)) return resolve({ ok: true, apps: j });
        if (j && j.error) return resolve({ ok: false, reason: j.error });
      } catch (_) {}
      resolve({ ok: false, reason: 'failed', detail: String(stderr || (err && err.message) || '').slice(0, 300) });
    });
  }));

  ipcMain.handle('daw-capture-start', (e, pids) => new Promise((resolve) => {
    stopAppCapture();
    const wc = e.sender;
    const list = (Array.isArray(pids) ? pids : [pids]).map(n => String(parseInt(n, 10))).filter(n => n !== 'NaN');
    const args = process.platform === 'win32' ? ['capture', list[0]] : ['capture', ...list];
    let child;
    try {
      child = spawn(captureHelperPath(), args, { stdio: ['pipe', 'pipe', 'pipe'], windowsHide: true });
    } catch (err) {
      return resolve({ ok: false, detail: String(err.message || err) });
    }
    capChild = child;
    let settled = false;
    let errText = '';
    let leftover = null;
    const finish = (v) => { if (!settled) { settled = true; resolve(v); } };

    child.stderr.on('data', (d) => {
      errText = (errText + d).slice(-4000);
      const m = errText.match(/FORMAT (\{[^\n]*\})/);
      if (m) { try { finish({ ok: true, format: JSON.parse(m[1]) }); } catch (_) {} }
    });
    child.stdout.on('data', (buf) => {
      if (capChild !== child || wc.isDestroyed()) return;
      if (leftover) { buf = Buffer.concat([leftover, buf]); leftover = null; }
      const usable = buf.length - (buf.length % 8);     // whole stereo float frames only
      if (usable < buf.length) leftover = buf.subarray(usable);
      if (usable > 0) wc.send('daw-pcm', buf.subarray(0, usable));
    });
    child.on('error', (err) => finish({ ok: false, detail: String(err.message || err) }));
    child.on('exit', (code) => {
      const msg = (errText.match(/ERROR ([^\n]*)/) || [])[1] || (code ? 'stopped (' + code + ')' : '');
      finish({ ok: false, detail: msg || 'stopped' });
      if (capChild === child) {
        capChild = null;
        if (!wc.isDestroyed()) wc.send('daw-capture-ended', msg);
      }
    });
    setTimeout(() => {
      if (!settled) { finish({ ok: false, detail: 'timed out' }); if (capChild === child) stopAppCapture(); }
    }, 12000);
  }));

  ipcMain.handle('daw-capture-stop', () => { stopAppCapture(); return true; });
}

// ---------------------------------------------------------------- recordings
// The window streams the recorded video here in pieces; we write it straight to disk.
let recFile = null;   // { path, fd, bytes }

function recordingsFolder() {
  const base = process.platform === 'darwin' ? app.getPath('videos') || app.getPath('home') : app.getPath('videos');
  return path.join(base || app.getPath('documents'), 'Audio Share Recordings');
}

function registerRecordingIpc() {
  ipcMain.handle('rec-open', (_e, ext) => {
    try {
      if (recFile) { try { fs.closeSync(recFile.fd); } catch (_) {} recFile = null; }
      const dir = recordingsFolder();
      fs.mkdirSync(dir, { recursive: true });
      const d = new Date();
      const pad = (n) => String(n).padStart(2, '0');
      const name = `Audio Share ${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}.${pad(d.getMinutes())}.${pad(d.getSeconds())}.${ext === 'mp4' ? 'mp4' : 'webm'}`;
      const file = path.join(dir, name);
      recFile = { path: file, fd: fs.openSync(file, 'w'), bytes: 0 };
      return { ok: true, path: file };
    } catch (err) {
      return { ok: false, error: String(err.message || err) };
    }
  });
  ipcMain.handle('rec-write', (_e, bytes) => {
    if (!recFile || !bytes) return false;
    const buf = Buffer.from(bytes.buffer ? bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength) : bytes);
    fs.writeSync(recFile.fd, buf);
    recFile.bytes += buf.length;
    return true;
  });
  ipcMain.handle('rec-close', () => {
    if (!recFile) return { ok: false };
    const f = recFile; recFile = null;
    try { fs.closeSync(f.fd); } catch (_) {}
    return { ok: true, path: f.path, bytes: f.bytes };
  });
  ipcMain.handle('rec-show', (_e, p) => {
    if (typeof p === 'string' && p.startsWith(recordingsFolder())) shell.showItemInFolder(p);
    return true;
  });
}

function buildMenu() {
  // A minimal menu keeps copy/paste and other standard shortcuts working.
  const checkItem = { label: 'Check for Updates…', click: () => updater.check({ silent: false }) };
  const aboutItem = {
    label: 'About Audio Share',
    click: () => dialog.showMessageBox(win, { type: 'info', message: 'Audio Share', detail: 'Version ' + app.getVersion(), buttons: ['OK'] })
  };
  const template = [
    ...(process.platform === 'darwin' ? [{
      label: app.name,
      submenu: [aboutItem, checkItem, { type: 'separator' }, { role: 'hide' }, { role: 'hideOthers' }, { role: 'unhide' }, { type: 'separator' }, { role: 'quit' }]
    }] : []),
    {
      label: 'File',
      submenu: [checkItem, ...(process.platform === 'darwin' ? [] : [aboutItem]), { type: 'separator' }, process.platform === 'darwin' ? { role: 'close' } : { role: 'quit', label: 'Exit' }]
    },
    { role: 'editMenu' },
    {
      label: 'View',
      submenu: [{ role: 'togglefullscreen' }, { role: 'resetZoom' }, { role: 'zoomIn' }, { role: 'zoomOut' }, { type: 'separator' }, { role: 'toggleDevTools' }]
    },
    { role: 'windowMenu' }
  ];
  Menu.setApplicationMenu(Menu.buildFromTemplate(template));
}

app.whenReady().then(() => {
  setupSession();
  registerIpc();
  registerCaptureIpc();
  registerRecordingIpc();
  buildMenu();
  const first = createWindow();
  if (process.env.AUDIOSHARE_SELFTEST) require('./selftest')(first, createWindow);
  else if (app.isPackaged) setTimeout(() => updater.check({ silent: true }), 8000);
  app.on('activate', () => { if (BrowserWindow.getAllWindows().length === 0) createWindow(); });
});

app.on('will-quit', () => {
  if (recFile) { try { fs.closeSync(recFile.fd); } catch (_) {} recFile = null; }
  stopAppCapture();
  stopControl();
  globalShortcut.unregisterAll();
});

app.on('window-all-closed', () => app.quit());
