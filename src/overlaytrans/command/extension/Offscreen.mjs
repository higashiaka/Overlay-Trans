import { closeLive, openLive, sendLiveAudio, sendChat, liveMetrics } from "./client.mjs";

const viewer = location.pathname.endsWith("/viewer.html") ? await import("./viewer.mjs") : null;
let active;
let lastError;

function publish(type, session, extra = {}) {
  return chrome.runtime.sendMessage({
    type, tabId: session.tabId, sessionId: session.id, ...extra,
  }).catch(() => {});
}

async function stop(session, error) {
  if (active !== session) return;
  const cleanup = (async () => {
    clearInterval(session.watchdog);
    session.controller.abort();
    viewer?.dispose();
    session.stream?.getTracks().forEach(track => track.stop());
    await Promise.allSettled([
      session.playback?.close(),
      session.capture?.close(),
      session.remote?.then(id => closeLive(session.port, session.token, id)),
    ]);
    await publish("live.ended", session);
  })();
  session.cleanup = cleanup;
  await cleanup;
  if (active === session) active = undefined;
  lastError = error;
}

async function connectSession(session) {
  const { port, token, options } = session;
  const capabilities = {};
  session.remote = openLive(port, token, fetch, options.mode, capabilities, options);
  session.remoteId = await session.remote;
  session.sequence = capabilities.sequence ? 0 : undefined;
  session.collection = undefined;
  session.chatError = options.chatError;
  session.chat = capabilities.context && options.chat === true;
}

async function reconnect(session, error) {
  session.retrying = true;
  session.frames.length = 0;
  session.chat = false;
  lastError = "연결 복구 중 · 중단된 구간은 건너뜁니다.";
  void publish("live.warning", session);
  const { signal } = session.controller;
  for (let attempt=0; attempt<19; attempt++) {
    const delay = Math.min(8000, 500 * 2 ** attempt);
    await new Promise(resolve => setTimeout(resolve, delay));
    if (signal.aborted) return;
    try {
      const link = await chrome.runtime.sendMessage({ type: "live.reconnect" });
      if (!link || signal.aborted) continue;
      const { translator, service } = session.options;
      if (translator ? !link.providers.includes(translator) :
          link.providers.length || session.token !== link.token) continue;
      if (["hybrid", "llm"].includes(translator) && !link.services.includes(service)) continue;
      if (session.token === link.token && session.remoteId)
        await closeLive(session.port, session.token, session.remoteId).catch(() => {});
      if (signal.aborted) return;
      session.port = link.port;
      session.token = link.token;
      session.remoteId = undefined;
      await connectSession(session);
      if (signal.aborted) return;
      viewer?.reset();
      await publish("live.reset", session, { options: session.options, chat: session.chat });
      session.retrying = false;
      lastError = undefined;
      return;
    } catch (failure) { error = failure; }
  }
  if (!signal.aborted) await stop(session, error.message);
}

if (viewer) addEventListener("pagehide", () => {
  if (active && !active.cleanup) {
    void publish("live.ended", active);
    void stop(active);
  }
});

async function upload(session, audio) {
  if (active !== session || session.controller.signal.aborted) return;
  if (session.retrying) return;
  if (session.frames.length >= 10) {
    // Let the in-flight request fail and trigger discovery instead of killing capture.
    session.frames.shift();
    lastError = "전송 지연으로 일부 음성이 누락됐습니다.";
    session.frames.push(audio);
    return;
  }
  session.frames.push(audio);
  if (session.uploading) return;
  session.uploading = true;
  try {
    while (!session.controller.signal.aborted && session.frames.length) {
      const cue = await sendLiveAudio(session.port, session.token, session.remoteId,
        session.frames.shift(), session.controller.signal, fetch, warning => {
          const range = /range_ms=(\d+)-(\d+)/.exec(warning);
          const reason = warning.startsWith("stt_failed") ? "음성 인식 실패" :
            warning.startsWith("deepl_failed") ? "DeepL 번역 실패" :
            warning.startsWith("llm_failed") ? "외부 LLM 번역 실패" : "자막 지연 또는 누락";
          lastError = reason + (range ? ` (${range[1]}~${range[2]}ms)` : "");
          void publish("live.warning", session);
        }, session.sequence === undefined ? undefined : ++session.sequence);
      if (cue && !session.controller.signal.aborted) {
        session.latency = cue.latency_ms;
        session.count++;
        if (viewer) viewer.render(cue);
        else await publish("live.cue", session, { cue });
      }
    }
  } catch (error) {
    if (!session.controller.signal.aborted) await reconnect(session, error);
  } finally {
    session.uploading = false;
  }
}

async function connectInitial(session,resuming) {
    // A reloaded extension cannot DELETE the previous server session.
    // Keep the new track open through its five-second inactivity timeout.
    for (let attempt = 0; ; attempt++) {
      try { await connectSession(session); break; }
      catch (error) {
        if (!resuming || error.status !== 409 || attempt >= 6) throw error;
        await new Promise(resolve=>setTimeout(resolve,1000));
        if (session.controller.signal.aborted) return;
      }
    }
}

async function start({ tabId, sessionId, streamId, port, token, options = {}, resuming = false, playerDocument }) {
  if (active) throw new Error("실시간 자막이 이미 실행 중입니다.");
  lastError = undefined;
  const session = {
    id: sessionId, tabId, playerDocument, port, token, controller: new AbortController(), frames: [], options, count: 0,
  };
  active = session;
  try {
    if (playerDocument) {
      await connectInitial(session,true);
      if (session.controller.signal.aborted) return;
      session.lastFrame = Date.now();
      session.watchdog = setInterval(()=>{
        if (Date.now()-session.lastFrame>6500) void stop(session);
      },2000);
      return;
    }
    const stream = await navigator.mediaDevices.getUserMedia({
      audio: { mandatory: { chromeMediaSource: "tab", chromeMediaSourceId: streamId } },
      video: viewer ? { mandatory: { chromeMediaSource: "tab", chromeMediaSourceId: streamId, maxFrameRate: 30 } } : false,
    });
    if (session.controller.signal.aborted) {
      stream.getTracks().forEach(track => track.stop());
      throw new Error("탭 오디오 캡처를 중지했습니다.");
    }
    session.stream = stream;
    stream.getAudioTracks().forEach(track => track.addEventListener("ended", () => {
      if (!session.cleanup) void stop(session);
    }, { once: true }));

    // Capturing a tab mutes its normal output. Play it back at the device's rate.
    if (viewer) viewer.attach(stream, options, () => stop(session), tabId);
    else {
      session.playback = new AudioContext();
      session.playback.createMediaStreamSource(stream).connect(session.playback.destination);
    }
    session.capture = new AudioContext({ sampleRate: 16000 });
    await session.capture.audioWorklet.addModule("pcm-capture.js");
    if (session.controller.signal.aborted) throw new Error("탭 오디오 캡처를 중지했습니다.");
    await connectInitial(session,resuming);
    if (session.controller.signal.aborted) throw new Error("탭 오디오 캡처를 중지했습니다.");
    const processor = new AudioWorkletNode(session.capture, "pcm-capture");
    processor.port.onmessage = event => { void upload(session, event.data); };
    session.capture.createMediaStreamSource(stream).connect(processor);
    processor.connect(session.capture.destination);
    await Promise.all([session.playback?.resume(), session.capture.resume()]);
  } catch (error) {
    await (session.cleanup ?? stop(session, error.message));
    throw error;
  }
}

chrome.runtime.onMessage.addListener((message, sender, respond) => {
  if (message.type === "player.frame" && sender.id===chrome.runtime.id && sender.tab) {
    if (!active?.playerDocument || active.playerDocument !== sender.documentId ||
        active.tabId !== sender.tab.id || active.id !== message.sessionId || message.pcm?.length!==4268) {
      respond({ok:false}); return;
    }
    const bytes = Uint8Array.from(atob(message.pcm), c=>c.charCodeAt(0));
    if (bytes.length!==3200) { respond({ok:false}); return; }
    active.lastFrame=Date.now();
    void upload(active,bytes.buffer);
    respond({ok:true});
    return;
  }
  if (sender.id !== chrome.runtime.id || sender.tab || message.target !== (viewer ? "viewer" : "offscreen")) return;
  if (message.type === "chat.batch") {
    if (!active?.chat || active.id !== message.sessionId || active.tabId !== message.tabId ||
        typeof message.batch !== "string" || message.batch.length > 3200) {
      respond({ stop: true });
      return;
    }
    const session = active;
    session.collection = message.collection;
    const batch = session.options.stream === false ?
      message.batch.split("\n").filter(line => !line.startsWith("stream\t")).join("\n") : message.batch;
    if (!batch) { respond({stop:false}); return; }
    sendChat(session, batch).catch(() => false).then(ok => {
      session.chatError = ok ? undefined : "채팅 전송 실패 · 서버 연결 확인";
      respond({ stop: active !== session });
    });
    return true;
  }
  if (message.type === "live.status") {
    const snapshot = { playerDocument:active?.playerDocument, collection: active?.collection, chatError: active?.chatError, running: !!active && !active.cleanup, tabId: active?.tabId,
      sessionId: active?.id, chat: !!active?.chat, latency: active?.latency, count: active?.count, reconnecting: active?.retrying, error: lastError };
    if (message.diagnostics && active?.remoteId) {
      liveMetrics(active).catch(() => undefined).then(metrics => respond({...snapshot,metrics}));
      return true;
    }
    respond(snapshot);
    return;
  }
  if (message.type !== "live.start" && message.type !== "live.stop") return;
  const operation = message.type === "live.start" ? start(message) :
    active && (!message.sessionId || active.id === message.sessionId)
      ? (active.cleanup ?? stop(active))
      : Promise.resolve();
  operation.then(() => respond({ ok: true }), error => respond({ ok: false, error: error.message }));
  return true;
});
