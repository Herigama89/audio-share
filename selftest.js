// Automated smoke test (used only by the GitHub build, never in the installed app).
// Two windows: Alice starts a room, Bob joins with the code, they exchange a chat
// message and a file. Prints SELFTEST lines and exits.
const { app } = require('electron');

const log = (...a) => console.log('SELFTEST', ...a);
const sleep = (ms) => new Promise(r => setTimeout(r, ms));

function watchConsole(w, who) {
  w.webContents.on('console-message', (...args) => {
    // Electron changed this event's signature over time; handle both.
    const e = args[0];
    const level = e && e.level !== undefined ? e.level : args[1];
    const message = e && e.message !== undefined ? e.message : args[2];
    log(`console[${who}][${level}]`, String(message).slice(0, 300));
  });
  w.webContents.on('preload-error', (_e, p, err) => log(`preload-error[${who}]`, p, err && err.message));
  w.webContents.on('did-fail-load', (_e, code, desc, url) => log(`did-fail-load[${who}]`, code, desc, url));
}

const js = (w, code) => w.webContents.executeJavaScript(code, true);

async function waitFor(w, expr, ms) {
  const end = Date.now() + ms;
  while (Date.now() < end) {
    try { if (await js(w, expr)) return true; } catch (_) {}
    await sleep(300);
  }
  return false;
}

module.exports = async function selftest(first, createWindow) {
  let failed = false;
  const check = (name, ok, extra) => { log(ok ? 'PASS' : 'FAIL', name, extra || ''); if (!ok) failed = true; };
  const timer = setTimeout(() => { log('FAIL', 'overall timeout'); app.exit(1); }, 240000);
  try {
    const a = first;
    watchConsole(a, 'alice');
    await new Promise(r => a.webContents.once('did-finish-load', r));
    await sleep(500);
    check('app script loaded', await js(a, 'typeof startRoom === "function"'));
    check('PeerJS loaded', await js(a, 'typeof window.Peer === "function"'), await js(a, 'typeof window.Peer + " / " + typeof window.peerjs'));
    log('lobby status at start:', await js(a, 'document.getElementById("lobbyStatus").textContent'));

    const wk = await js(a, 'selfTestWorklet().catch(e => ({ error: String(e && e.message || e) }))');
    check('DAW audio player works', wk && !wk.error && wk.peak > 0.2 && wk.tracks === 1, JSON.stringify(wk));
    check('one-click DAW button falls back to the picker without a helper', await js(a, 'loadDawApps().then(r => r.ok === false)'));

    const srv = process.env.AUDIOSHARE_PEER_SERVER ? JSON.stringify(JSON.parse(process.env.AUDIOSHARE_PEER_SERVER)) : 'null';
    if (srv !== 'null') await js(a, 'S.settings.peerServer = ' + srv);
    await js(a, 'document.getElementById("nameInput").value = "Alice"; document.getElementById("createBtn").click();');
    const entered = await waitFor(a, '!document.getElementById("room").classList.contains("hidden")', 30000);
    check('Alice created a room', entered, 'status: ' + await js(a, 'document.getElementById("lobbyStatus").textContent'));
    if (!entered) throw new Error('could not create room');
    const code = await js(a, 'document.getElementById("roomCodeText").textContent');
    log('room code', code);

    const b = createWindow();
    watchConsole(b, 'bob');
    await new Promise(r => b.webContents.once('did-finish-load', r));
    await sleep(500);
    if (srv !== 'null') await js(b, 'S.settings.peerServer = ' + srv);
    await js(b, `document.getElementById("nameInput").value = "Bob"; document.getElementById("codeInput").value = ${JSON.stringify(code)}; document.getElementById("joinBtn").click();`);
    const joined = await waitFor(b, '!document.getElementById("room").classList.contains("hidden")', 30000);
    check('Bob joined the room', joined, 'status: ' + await js(b, 'document.getElementById("lobbyStatus").textContent'));

    const both = await waitFor(a, 'document.getElementById("peopleCount").textContent.startsWith("2")', 20000);
    check('Alice sees 2 people', both);
    check('Bob sees Alice’s name', await waitFor(b, '[...S.peers.values()].every(p => p.name === "Alice") && document.getElementById("chatList").textContent.includes("Alice joined")', 10000),
      await js(b, 'JSON.stringify([...S.peers.values()].map(p => p.name)) + " | " + document.getElementById("chatList").textContent'));

    await js(b, 'document.getElementById("chatInput").value = "hello from bob"; document.getElementById("chatForm").requestSubmit();');
    check('chat delivered', await waitFor(a, 'document.getElementById("chatList").textContent.includes("hello from bob")', 10000));

    const camVideo = await waitFor(a, '(() => { const t = [...S.peers.values()][0]; return !!(t && t.streams.cam); })()', 20000);
    check('Bob’s camera/mic stream reached Alice', camVideo);

    await js(b, 'sendFiles([new File([new Uint8Array(100000).fill(7)], "test.bin")])');
    check('file delivered', await waitFor(a, 'document.getElementById("chatList").textContent.includes("received")', 20000));

    // ---- DAW audio from an audio input, and the "who's hearing it" report
    const shared = await js(b, 'startDawShare({ kind: "device", deviceId: "", pair: 0, label: "Test input" })');
    check('Bob shares DAW audio from an input', shared === true);
    check('Alice receives Bob’s DAW audio', await waitFor(a, '(() => { const p = [...S.peers.values()][0]; return !!(p && p.streams.daw); })()', 15000));
    check('Bob is told Alice hears the music', await waitFor(b, 'document.getElementById("dawHeard").textContent.includes("is hearing")', 20000),
      await js(b, 'document.getElementById("dawHeard").textContent'));
    const jb = await js(a, '(() => { const p = [...S.peers.values()][0]; const pc = p.in.daw && p.in.daw.peerConnection; return pc ? pc.getReceivers().filter(r => r.track && r.track.kind === "audio").map(r => r.jitterBufferTarget) : null; })()');
    check('music gets a bigger playback buffer', Array.isArray(jb) && jb.length && jb.every(v => v === 200), JSON.stringify(jb));
    await sleep(4000);
    const drop = await js(b, '[...S.peers.values()][0].dawHeard');
    check('music arrives without dropouts on a clean connection', drop && drop.drop < 1, JSON.stringify(drop));
    check('listener reports dropouts to the sharer', await waitFor(b, '(() => { const p = [...S.peers.values()][0]; return p && p.dawHeard && typeof p.dawHeard.drop === "number"; })()', 8000),
      await js(b, 'JSON.stringify([...S.peers.values()][0].dawHeard)'));
    const rt = await js(b, 'openDeviceStream("", 0, 48000).then(d => { const r = d.rate; d.raw.getTracks().forEach(t => t.stop()); if (d.ctx) d.ctx.close(); return r; }).catch(e => "err " + e.message)');
    check('the input’s real sample rate is detected', typeof rt === 'number' && rt > 0, String(rt));
    const warn = await js(b, `(() => { const keep = S.local.dawExtra; S.local.dawExtra = { rate: ${JSON.stringify(rt)} === 48000 ? 44100 : ${JSON.stringify(rt)} }; showRateInfo({ kind: 'device', rate: 48000 }); const t = document.getElementById('dawRateInfo').textContent; S.local.dawExtra = keep; return t; })()`);
    check('a sample-rate mismatch is explained', /can’t change that/.test(warn), warn);
    await js(b, 'document.getElementById("dawKbps").value = "192000"; document.getElementById("dawKbps").onchange()');
    await sleep(500);
    const br = await js(b, '(() => { const p = [...S.peers.values()][0]; const pc = p.out.daw.peerConnection; return pc.getSenders().filter(x => x.track && x.track.kind === "audio").map(x => x.getParameters().encodings[0].maxBitrate); })()');
    check('quality setting changes the live bitrate', JSON.stringify(br) === '[192000]', JSON.stringify(br));
    const pairMsg = await js(b, 'openDeviceStream("", 5).then(d => { d.raw.getTracks().forEach(t => t.stop()); return "opened"; }).catch(e => e.message)');
    check('asking for channels an input doesn’t have gives a clear message', /only has/.test(pairMsg), pairMsg);

    // ---- cancelling files
    await js(b, 'sendFiles([new File([new Uint8Array(40e6)], "big-one.bin")])');
    check('big file starts arriving', await waitFor(a, '[...document.querySelectorAll(".file-card")].some(c => c.textContent.includes("big-one") && c.textContent.includes("receiving"))', 10000));
    await js(a, '[...document.querySelectorAll(".file-card")].find(c => c.textContent.includes("big-one")).querySelector(".file-actions button").click()');
    check('receiver can cancel a file', await waitFor(a, 'document.getElementById("chatList").textContent.includes("You cancelled this")', 5000));
    check('sender sees it was cancelled', await waitFor(b, '[...document.querySelectorAll(".file-card")].some(c => c.textContent.includes("big-one") && c.textContent.includes("cancelled it"))', 15000),
      await js(b, '[...document.querySelectorAll(".file-card")].map(c => c.textContent).join(" | ")'));
    await js(b, 'sendFiles([new File([new Uint8Array(40e6)], "big-two.bin")])');
    await waitFor(a, 'document.getElementById("chatList").textContent.includes("big-two")', 10000);
    await js(b, '[...document.querySelectorAll(".file-card")].find(c => c.textContent.includes("big-two")).querySelector(".file-actions button").click()');
    check('sender can cancel a file', await waitFor(b, '[...document.querySelectorAll(".file-card")].some(c => c.textContent.includes("big-two") && /· cancelled/.test(c.textContent))', 15000));
    check('receiver is told the sender cancelled', await waitFor(a, 'document.getElementById("chatList").textContent.includes("Sending was cancelled")', 10000));

    // ---- recording (webcam only on the test machine; screen too if available)
    const recStart = await js(a, 'startRecording({ mode: "camera", mic: true, friends: true })');
    check('recording starts', recStart && recStart.ok, JSON.stringify(recStart));
    await sleep(3000);
    const recRes = await js(a, 'stopRecording()');
    let recBytes = 0;
    try { recBytes = require('fs').statSync(recRes.path).size; } catch (_) {}
    check('recording is saved to a file', recRes && recRes.ok && recBytes > 20000, JSON.stringify(recRes) + ' size=' + recBytes);
    if (recRes && recRes.path) try { require('fs').unlinkSync(recRes.path); } catch (_) {}
    const scr = await js(a, 'desktop.getSources().then(l => l.find(x => x.type === "screen") || null).catch(() => null)');
    if (scr) {
      const r2 = await js(a, `startRecording({ mode: "screen", source: ${JSON.stringify(scr)}, cam: true, corner: "br", size: 0.28, mic: true })`);
      await sleep(2500);
      const r2s = r2 && r2.ok ? await js(a, 'stopRecording()') : null;
      log(r2s && r2s.bytes > 20000 ? 'PASS' : 'INFO', 'screen + webcam recording', JSON.stringify(r2), JSON.stringify(r2s));
      if (r2s && r2s.path && !process.env.AUDIOSHARE_KEEP_REC) try { require("fs").unlinkSync(r2s.path); } catch (_) {}
    } else {
      log('INFO', 'no screen to record on this test machine');
    }
  } catch (err) {
    log('FAIL', 'exception', err && err.message);
    failed = true;
  }
  clearTimeout(timer);
  log(failed ? 'RESULT FAIL' : 'RESULT PASS');
  setTimeout(() => app.exit(failed ? 1 : 0), 500);
};
