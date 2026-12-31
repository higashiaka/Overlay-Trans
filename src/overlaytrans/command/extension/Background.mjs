import { checkLive, fetchSubtitle } from "./client.mjs";
import { pair, discover } from "./pairing.mjs";

const viewerUrl = chrome.runtime.getURL("viewer.html");
const offscreenUrl = chrome.runtime.getURL("offscreen.html");
let starting = false;

async function liveStatus(diagnostics = false) {
  const contexts = await chrome.runtime.getContexts({ documentUrls: [offscreenUrl, viewerUrl] });
  if (!contexts.length) return { running: false };
  const target = contexts.some(ctx => ctx.documentUrl === viewerUrl) ? "viewer" : "offscreen";
  const result = await chrome.runtime.sendMessage({ target, type: "live.status", diagnostics });
  return { ...result, target };
}

async function activePage() {
  const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
  if (!Number.isInteger(tab?.id) || !/^https?:/.test(tab.url ?? ""))
    throw new Error("일반 웹페이지에서 확장을 열어주세요.");
  return tab.id;
}

async function installOverlay(tabId) {
  const [frame] = await chrome.scripting.executeScript({ target: { tabId }, files: ["reading.js","overlay.js"] }) ?? [];
  return frame?.documentId;
}

// Extension reload destroys the offscreen document. Keep only the last active
// document identity and its non-secret options, never the URL or stream ID.
async function resumeLive() {
  const {resume, auto} = await chrome.storage.local.get(["resume","auto"]);
  if (!auto || !resume || starting || (await liveStatus()).sessionId) return {};
  const [tab] = await chrome.tabs.query({active:true,currentWindow:true});
  if (tab?.id !== resume.tabId || !/^https?:/.test(tab.url ?? "")) return {};
  const link = await discover();
  if (!link) return {};
  const opts = resume.options;
  if (!link.providers.includes(opts.translator) ||
      (["hybrid","llm"].includes(opts.translator) && !link.services.includes(opts.service))) return {};
  await startLive(link.port,link.token,opts,resume);
  return {resumed:true};
}

async function startLive(port, token, options = {}, resume, player) {
  if (starting) throw new Error("탭 오디오를 연결 중입니다.");
  starting = true;
  let viewer;
  try {
    const tabId = await activePage();
    const status = await liveStatus();
    if (status.sessionId) throw new Error("기존 실시간 자막을 먼저 중지하세요.");
    const available = await checkLive(port, token);
    if (options.translator && !available.providers.includes(options.translator))
      throw new Error("선택한 번역기를 사용할 수 없습니다. 다시 연결하세요.");
    if (available.providers.length && !options.translator) throw new Error("번역 방식을 선택하세요.");
    if (player && player.tab.id !== tabId) throw new Error("방송 탭이 변경되었습니다.");
    if (resume && tabId !== resume.tabId) throw new Error("방송 탭이 변경되었습니다.");
    const documentId = await installOverlay(tabId);
    if (player && player.documentId !== documentId) throw new Error("방송 페이지가 변경되었습니다.");
    if (resume && documentId !== resume.documentId) {
      await chrome.storage.local.remove("resume");
      throw new Error("새 페이지에서 실시간 시작을 눌러 주세요.");
    }
    if (options.viewer) {
      if (status.target === "offscreen") await chrome.offscreen.closeDocument();
      if (status.target !== "viewer") {
        viewer = await chrome.windows.create({ type: "popup", width: 1024, height: 720, url: viewerUrl });
        for (let n = 0; n < 40; ++n) {
          await new Promise(resolve => setTimeout(resolve, 50));
          const ready = await chrome.runtime.sendMessage({ target: "viewer", type: "live.status" }).catch(() => null);
          if (ready) break;
          if (n === 39) throw new Error("시청 창을 열지 못했습니다.");
        }
      }
    } else if (status.target !== "offscreen") {
      if (status.target === "viewer") throw new Error("기존 시청 창을 먼저 닫아 주세요.");
      await chrome.offscreen.createDocument({ url: "offscreen.html", reasons: ["USER_MEDIA"],
        justification: "Capture the selected tab for live translated captions." });
    }
    const sessionId = crypto.randomUUID();
    if (options.chat) {
      try { await chrome.scripting.executeScript({ target: { tabId }, files: ["chat.js"] }); }
      catch { options.chat = false; options.chatError = "채팅 스크립트 실행 실패 · 탭 권한 확인"; }
    }
    await chrome.tabs.sendMessage(tabId, { type: "overlaytrans.begin", sessionId, options });
    const streamId = player ? undefined : await chrome.tabCapture.getMediaStreamId({ targetTabId: tabId });
    const reply = await chrome.runtime.sendMessage({
      type: "live.start", target: options.viewer ? "viewer" : "offscreen",
      streamId, tabId, port, token, sessionId, options, resuming:!!resume, playerDocument:player?.documentId,
    });
    if (!reply?.ok) throw new Error(reply?.error ?? "탭 오디오를 연결하지 못했습니다.");
    const current = await liveStatus();
    if (current.running) {
      if (!player) await chrome.storage.local.remove("pausedPlayer");
      if (!player && documentId && !options.viewer && (await chrome.storage.local.get("auto")).auto)
        await chrome.storage.local.set({resume:{tabId,documentId,sessionId,options}});
      else await chrome.storage.local.remove("resume");
      if (current.chat) await chrome.tabs.sendMessage(tabId, { type: "chat.begin", sessionId }).catch(() => {});
      await chrome.action.setBadgeText({ text: "ON", tabId }).catch(() => {});
      return {sessionId};
    }
  } catch (error) {
    if (viewer) await chrome.windows.remove(viewer.id).catch(() => {});
    throw error;
  } finally { starting = false; }
}

async function stopLive(tabId) {
  const status = await liveStatus();
  if (!status.sessionId || (tabId !== undefined && status.tabId !== tabId)) return;
  if (tabId === undefined) {
    const [doc] = await chrome.scripting.executeScript({target:{tabId:status.tabId},func:()=>true}).catch(()=>[]);
    if (doc?.documentId) await chrome.storage.local.set({pausedPlayer:doc.documentId});
  }
  await chrome.storage.local.remove("resume");
  const response = await chrome.runtime.sendMessage({
    target: status.target, type: "live.stop", sessionId: status.sessionId,
  });
  if (!response?.ok) throw new Error(response?.error ?? "탭 오디오를 중지하지 못했습니다.");
}

async function updateOverlay(message) {
  const { tabId, cue, sessionId } = message;
  if (message.type === "live.ended") {
    const {resume} = await chrome.storage.local.get("resume");
    if (resume?.sessionId === sessionId) await chrome.storage.local.remove("resume");
  }
  if (message.type === "live.warning" || message.type === "live.ended" || message.type === "live.reset") {
    const text = message.type === "live.warning" ? "!" : message.type === "live.reset" ? "ON" : "";
    await chrome.action.setBadgeText({ text, tabId }).catch(() => {});
    if (message.type === "live.warning") return;
  }
  if (message.type === "live.reset") {
    await chrome.tabs.sendMessage(tabId, { type: "overlaytrans.begin", sessionId, options: message.options });
    if (message.chat) await chrome.tabs.sendMessage(tabId, { type: "chat.begin", sessionId }).catch(() => {});
    return;
  }
  await chrome.tabs.sendMessage(tabId, cue
    ? { type: "overlaytrans.show", cue, sessionId, expiresIn: cue.expires_in_ms ?? 8000 }
    : { type: "overlaytrans.hide", sessionId }).catch(() => {});
}

const sites = ["https://www.youtube.com/*","https://www.twitch.tv/*"];
async function playerRequest(type, sender, sessionId) {
  if (!sender.tab || !sender.documentId || sender.frameId !== 0 ||
      !sites.some(site=>sender.url?.startsWith(site.slice(0,-1)))) return {};
  const status = await liveStatus();
  if (type === "player.end") {
    if (status.playerDocument === sender.documentId && status.sessionId === sessionId)
      await stopLive(sender.tab.id);
    return {};
  }
  if (starting || status.sessionId || !sender.tab.active) return {};
  const {auto,prefs,pausedPlayer,sites:rules={}} = await chrome.storage.local.get(["auto","prefs","pausedPlayer","sites"]);
  if (!auto || !prefs?.translator || pausedPlayer === sender.documentId) return {};
  if (type === "player.probe") return {ok:true};
  const link = await discover();
  if (!link?.providers.includes(prefs.translator)) return {};
  const cloud = ["hybrid","llm"].includes(prefs.translator);
  if (cloud && (!link.services.includes(prefs.service) ||
      (prefs.service==="chatgpt" && link.account!=="ready"))) return {};
  const options = {...prefs, viewer:false, chat:cloud && !!prefs.chat,
    siteMode:rules[new URL(sender.url).origin] ?? "video"};
  options.align = !!(link.align && options.align && options.from==="ja" &&
    !(prefs.translator==="hybrid" && options.mode==="quality"));
  options.early = options.align && !!options.early && ["hybrid","deepl"].includes(prefs.translator);
  if (prefs.translator !== "hybrid")
    options.mode = prefs.translator==="deepl" && !options.align ? "quality" : "hybrid";
  return startLive(link.port,link.token,options,null,sender);
}

chrome.runtime.onMessage.addListener((message, sender, respond) => {
  if (["player.probe","player.start","player.end"].includes(message.type)) {
    playerRequest(message.type,sender,message.sessionId).then(respond,()=>respond({}));
    return true;
  }
  if (message.target === "offscreen" || message.target === "viewer") return;
  if (message.type === "chat.batch" && sender.tab && sender.frameId === 0) {
    liveStatus().then(status => {
      if (!status.chat || status.sessionId !== message.sessionId || status.tabId !== sender.tab.id)
        return { stop: true };
      return chrome.runtime.sendMessage({ target: status.target, type: "chat.batch",
        sessionId: message.sessionId, tabId: sender.tab.id, batch: message.batch, collection: message.collection });
    }).then(respond, () => respond({ stop: true }));
    return true;
  }
  if (sender.url === offscreenUrl || sender.url === viewerUrl) {
    if (message.type === "live.reconnect") {
      discover().then(respond, () => respond(null));
      return true;
    }
    if (!["live.cue", "live.ended", "live.warning", "live.reset"].includes(message.type)) return;
    updateOverlay(message).then(() => respond({ ok: true }), () => respond({ ok: false }));
    return true;
  }
  if (sender.url !== chrome.runtime.getURL("popup.html")) return;
  const { type, port, token } = message;
  if (!["show", "hide", "live.start", "live.stop", "live.status", "pair", "discover", "live.resume"].includes(type)) return;
  (async () => {
    if (type === "live.resume") return resumeLive();
    if (type === "pair") return pair({ port, token }, message.auto);
    if (type === "discover") {
      const link = await discover();
      if (!link) return { connected: false };
      const { token: secret, ...info } = link;
      return { connected: true, ...info };
    }
    if (type === "live.stop") return stopLive();
    if (type === "live.status") return liveStatus(true);
    const link = token || type === "hide" ? { port, token } : await discover();
    if (!link) throw new Error("서버를 먼저 연결하세요.");
    if (type === "live.start") return startLive(link.port, link.token, message.options);
    const tabId = await activePage();
    const cue = type === "show" ? await fetchSubtitle(link.port, link.token) : undefined;
    await installOverlay(tabId);
    await chrome.tabs.sendMessage(tabId, cue
      ? { type: "overlaytrans.show", cue }
      : { type: "overlaytrans.hide" });
  })().then(status => respond({ ok: true, ...status }),
    error => respond({ ok: false, error: error.message }));
  return true;
});

chrome.tabs.onRemoved?.addListener(tabId => { void stopLive(tabId).catch(() => {}); });
chrome.tabs.onUpdated?.addListener((tabId, change) => {
  if (change.status === "loading" || change.url) void stopLive(tabId).catch(() => {});
});

// Establish the server link on extension startup even when the popup is closed.
function restoreLink() {
  void discover().catch(() => {});
  void chrome.tabs.query({url:sites}).then(tabs=>Promise.allSettled(tabs.map(tab=>
    chrome.scripting.executeScript({target:{tabId:tab.id},files:["player-audio.js"]})))).catch(()=>{});
}
if (chrome.runtime.onInstalled) restoreLink();
chrome.runtime.onStartup?.addListener(restoreLink);
chrome.runtime.onInstalled?.addListener(restoreLink);
