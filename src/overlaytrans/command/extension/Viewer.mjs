import "./reading.js";
const reading = new globalThis.OverlayTransReading();
let previousText, previousExpiry;
const $ = id => document.querySelector(id);
const video = $("video"), caption = $("#caption"), mode = $("#delay"), slider = $("#seconds");
let recorder, url, timer, expiry, current, showSource, delay = 0;
let latest, expiresAt;
const samples = [], pending = new Set();

function draw() {
  caption.textContent = current ? (previousText ? previousText + "\n" : "") + (showSource && !previousText && current.engine !== "original" ? current.source + "\n" : "") + current.translation : "";
}

export function reset() {
  pending.forEach(clearTimeout);
  pending.clear();
  clearTimeout(expiry);
  clearTimeout(previousExpiry);
  reading.reset();
  previousText = current = latest = undefined;
  samples.length = 0;
  draw();
}

function showPrevious(visible) {
  clearTimeout(previousExpiry);
  previousText = visible.previous;
  if (previousText) previousExpiry = setTimeout(()=>{previousText=undefined;draw();},visible.previousMs);
  draw();
}

function expire(visible) {
  clearTimeout(expiry);
  expiry = setTimeout(() => { current = null; draw(); }, Math.max(expiresAt - Date.now(), visible.minimumMs));
}

// The log keeps the best translation even when its line is no longer on screen.
function amend(cue) {
  if (!["deepl", "llm"].includes(cue.engine)) return;
  const row = [...$("article").children].find(row => row.dataset.segment === String(cue.segment_id));
  if (row) row.textContent = cue.source + "\n" + cue.translation;
  const visible = current && reading.amend(cue);
  if (!visible) return;
  showPrevious(visible);
  expire(visible);
}

export function render(cue) {
  if (Number.isFinite(cue.latency_ms)) {
    samples.push(cue.latency_ms / 1000);
    if (samples.length > 15) samples.shift();
  }
  const handle = setTimeout(() => {
    pending.delete(handle);
    if (latest?.segment_id > cue.segment_id) return amend(cue);
    if (latest?.segment_id === cue.segment_id && latest.revision >= cue.revision) return;
    const replace = latest?.segment_id === cue.segment_id;
    latest = current = cue;
    const visible = reading.present(cue);
    showPrevious(visible);
    expiresAt = Date.now() + (cue.expires_in_ms ?? 8000);
    expire(visible);
    const row = (replace && $("article").firstElementChild) || document.createElement("p");
    row.textContent = cue.source + "\n" + cue.translation;
    row.dataset.segment = cue.segment_id ?? "";
    const log = $("article");
    log.prepend(row);
    if (log.children.length > 200) log.lastChild.remove();
  }, Math.max(0, delay * 1000 - (cue.latency_ms ?? 0)));
  pending.add(handle);
}

export function attach(stream, options, stop, tabId) {
  showSource = options.source !== false;
  caption.style.fontSize = (options.size || 24) + "px";
  $("#source").onclick = () => { showSource = !showSource; draw(); };
  $("#clear").onclick = () => $("article").replaceChildren();
  $("#log").onclick = () => { $("aside").hidden = !$("aside").hidden; };
  $("#full").onclick = () => $("main").requestFullscreen();
  $("#original").onclick = async () => {
    const tab = await chrome.tabs.update(tabId, { active: true });
    await chrome.windows.update(tab.windowId, { focused: true });
  };
  $("#stop").onclick = stop;
  $("#resume").onclick = () => video.play();
  const mimeType = "video/webm;codecs=vp8,opus";
  const direct = () => {
    if (recorder?.state === "recording") recorder.stop();
    clearInterval(timer);
    video.autoplay = true;
    video.srcObject = stream;
    video.play().catch(() => { $("#resume").focus(); });
    delay = 0;
    $("output").textContent = "실시간";
    mode.value = "off";
    mode.disabled = slider.disabled = true;
  };
  if (!MediaRecorder.isTypeSupported(mimeType) || !MediaSource.isTypeSupported(mimeType)) return direct();
  const media = new MediaSource();
  video.src = url = URL.createObjectURL(media);
  video.autoplay = false;
  media.addEventListener("sourceopen", () => {
    const buffer = media.addSourceBuffer(mimeType);
    const queue = [];
    function pump() {
      if (buffer.updating || media.readyState !== "open") return;
      try {
        if (video.currentTime > 25 && buffer.buffered.length && buffer.buffered.start(0) < video.currentTime - 25)
          buffer.remove(0, video.currentTime - 15);
        else if (queue.length) buffer.appendBuffer(queue.shift());
      } catch { direct(); }
    }
    buffer.onupdateend = pump;
    buffer.onerror = direct;
    recorder = new MediaRecorder(stream, { mimeType, videoBitsPerSecond: 3500000, videoKeyFrameIntervalDuration: 1000 });
    recorder.onerror = direct;
    recorder.ondataavailable = async event => {
      if (queue.length > 40) return direct();
      if (event.data.size) queue.push(await event.data.arrayBuffer());
      pump();
    };
    recorder.start(250);
    let stalled = 0, previous = -1;
    timer = setInterval(() => {
      slider.disabled = mode.value !== "manual";
      const median = [...samples].sort((a,b) => a-b)[Math.floor(samples.length / 2)] ?? 2;
      delay = mode.value === "off" ? 0 : mode.value === "manual" ? +slider.value : Math.min(10, median + .25);
      $("output").textContent = delay.toFixed(2) + "초";
      // A static tab can starve the WebM muxer of video frames.
      stalled = previous === video.currentTime ? stalled + 1 : 0;
      previous = video.currentTime;
      if (stalled > (delay + 4) * 4) return direct();
      if (!video.buffered.length) return;
      const end = video.buffered.end(video.buffered.length - 1);
      const excess = end - video.currentTime - delay;
      if (excess < -.25) video.pause();
      if (excess > 1) video.currentTime = Math.max(0, end - delay - .2);
      if (video.paused && excess >= 0) video.play().catch(() => {});
    }, 250);
  }, { once: true });
}

export function dispose() {
  clearTimeout(previousExpiry);
  clearInterval(timer);
  clearTimeout(expiry);
  pending.forEach(clearTimeout);
  if (recorder?.state === "recording") recorder.stop();
  if (url) URL.revokeObjectURL(url);
  setTimeout(() => window.close(), 300);
}
