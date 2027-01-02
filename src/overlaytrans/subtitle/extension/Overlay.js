(() => {
  // Injection can happen repeatedly; install a single listener in the isolated world.
  if (globalThis.overlayTransSubtitleInstalled) return;
  globalThis.overlayTransSubtitleInstalled = true;
  let overlay;
  let expiry, previousExpiry;
  const reading = new globalThis.OverlayTransReading();
  let sessionId;
  let latest;
  let expiresAt;
  let preferences = {};
  const range = (value, low, high, fallback) =>
    Number.isFinite(value) && value >= low && value <= high ? value : fallback;
  let tracking;
  let pending;
  let followPlayer = true;
  const playerSelector = "#movie_player,.html5-video-player,[data-a-target='video-player'],[data-test-selector='video-player__video-container'],.video-player,.video-player__container";
  function locate() {
    const root = document.fullscreenElement ?? document;
    let selected, best = 0;
    for (const video of root.querySelectorAll?.("video") ?? []) {
      const rect = video.getBoundingClientRect();
      if (rect.width < 100 || rect.height < 60 || getComputedStyle(video).visibility === "hidden") continue;
      const player = video.closest(playerSelector);
      const visible = Math.max(0, Math.min(innerHeight, rect.bottom) - Math.max(0, rect.top));
      const score = rect.width * (visible || .01) * (player ? 10 : 1) * (video.paused ? 1 : 2);
      if (score > best) {
        best = score;
        selected = { video, player };
      }
    }
    return selected;
  }

  function mount() {
    if (!overlay) return;
    const root = document.fullscreenElement ?? document.documentElement;
    const media = followPlayer && locate();
    const bottom = range(preferences.bottom, 0, 75, media ? 6 : 12);
    if (!media) {
      overlay.style.removeProperty?.("--caption-limit");
      if (overlay.parentNode !== root) root.append(overlay);
      Object.assign(overlay.style, { position: "fixed", left: "10%", right: "10%",
        width: "auto", bottom: bottom + "%", maxHeight: "40vh", display: "block" });
      return;
    }

    const { video, player } = media;
    // Anchor to a positioned player ancestor without changing the site's layout.
    let host = player ?? video.parentElement;
    if (document.fullscreenElement && !root.contains(host)) host = root;
    host ??= root;
    if (overlay.parentNode !== host) host.append(overlay);
    const clip = video.getBoundingClientRect();
    // Keep the node inside the player even when its wrapper has no positioning.
    let anchor = host;
    while (anchor !== root && anchor && getComputedStyle(anchor).position === "static")
      anchor = anchor.parentElement;
    const fixed = !anchor || anchor === document.documentElement;
    const box = fixed ? { left: 0, bottom: innerHeight } : anchor.getBoundingClientRect();
    const scaleX = fixed ? 1 : box.width / (anchor.offsetWidth || box.width) || 1;
    const scaleY = fixed ? 1 : box.height / (anchor.offsetHeight || box.height) || 1;
    let w = clip.width, h = clip.height;
    if (video.videoWidth && video.videoHeight && getComputedStyle(video).objectFit === "contain") {
      const scale = Math.min(w / video.videoWidth, h / video.videoHeight);
      w = video.videoWidth * scale;
      h = video.videoHeight * scale;
    }
    overlay.style.setProperty("--caption-limit", Math.min(.45, 1 - bottom / 100) * h / scaleY + "px");
    const inset = (clip.height - h) / 2 + h * bottom / 100;
    Object.assign(overlay.style, {
      position: fixed ? "fixed" : "absolute", right: "auto",
      left: (clip.left - box.left + (clip.width - w) / 2 + w * .05) / scaleX + "px",
      width: w * .9 / scaleX + "px",
      bottom: (box.bottom - clip.bottom + inset) / scaleY + "px",
      maxHeight: Math.min(.45, 1 - bottom / 100) * h / scaleY + "px",
      display: clip.bottom <= 0 || clip.top >= innerHeight || clip.right <= 0 || clip.left >= innerWidth ? "none" : "block",
    });
  }

  function refresh() {
    if (!chrome.runtime?.id) { remove(); return; }
    if (!overlay || pending || !globalThis.requestAnimationFrame) return;
    pending = requestAnimationFrame(() => { pending = undefined; mount(); });
  }
  function remove() {
    clearTimeout(expiry);
    clearTimeout(previousExpiry);
    if (tracking) clearInterval(tracking);
    tracking = undefined;
    overlay?.remove();
    overlay = undefined;
  }
  function draw(cue, visible, live) {
    remove();
    overlay = document.createElement("div");
    overlay.id = "overlaytrans-subtitle";
    overlay.style.cssText = "all:initial;position:fixed;left:10%;right:10%;bottom:6%;z-index:2147483647;pointer-events:none;";
    const options = live ? preferences : {};
    followPlayer = options.siteMode !== "audio";
    overlay.style.overflow = "hidden";
    const shadow = overlay.attachShadow({ mode: "open" });
    const style = document.createElement("style");
    style.textContent = `
      section { font-family: Arial, sans-serif; text-align: center; color: white;
        background: rgba(10, 15, 24, .88); border-radius: 10px; padding: 14px 20px;
        box-shadow: 0 2px 12px #0008; overflow-wrap: anywhere;
        box-sizing: border-box; max-height: var(--caption-limit, 40vh); overflow: hidden;
        display: flex; flex-direction: column; justify-content: flex-end; pointer-events: none; }
      p { margin: 0; white-space: pre-wrap; }
      .source { font-size: 16px; line-height: 1.4; color: #d4dbe8; margin-bottom: 6px; }
      .translation { font-size: 24px; line-height: 1.45; font-weight: 600; }
    `;
    const section = document.createElement("section");
    section.setAttribute("role", "status");
    const source = document.createElement("p");
    source.className = "source";
    source.textContent = cue.source;
    const translation = document.createElement("p");
    translation.className = "translation";
    translation.textContent = cue.translation;
    section.style.backgroundColor = "rgba(10,15,24," + range(options.opacity, 0, 100, 88) / 100 + ")";
    translation.style.fontSize = range(options.size, 14, 60, 24) + "px";
    if (visible.previous) {
      const previous = document.createElement("p");
      previous.className = "previous";
      previous.textContent = visible.previous;
      previous.style.cssText = "color:#e1ebff;font-weight:600;line-height:1.35;margin-bottom:5px;font-size:" +
        Math.max(14,range(options.size,14,60,24)*.9) + "px";
      section.append(previous);
      previousExpiry = setTimeout(()=>{previous.remove();source.hidden=false;},visible.previousMs);
      source.hidden = true;
      if (cue.engine === "original") translation.style.fontSize = Math.max(14,range(options.size,14,60,24)*.8)+"px";
    }
    if (options.source !== false && cue.engine !== "original") section.append(source);
    section.append(translation);
    if (options.diagnostics && cue.latency_ms !== undefined) {
      const detail = document.createElement("small");
      detail.textContent = (cue.engine === "default" ? "" : cue.engine + " · ") + cue.latency_ms + " ms";
      section.append(detail);
    }
    shadow.append(style, section);
    mount();
    if (followPlayer && document.querySelectorAll) tracking = setInterval(refresh, 350);
    if (expiresAt) expiry = setTimeout(remove, Math.max(expiresAt - Date.now(), visible.minimumMs));
  }

  document.addEventListener?.("fullscreenchange", mount);
  document.addEventListener?.("scroll", refresh, true);
  globalThis.addEventListener?.("resize", refresh);
  chrome.runtime.onMessage.addListener((message, sender, respond) => {
    if (message.type === "overlaytrans.begin") {
      remove();
      latest = undefined;
      reading.reset();
      sessionId = message.sessionId;
      preferences = message.options ?? {};
      respond({ ok: true });
      return;
    }
    if (message.type !== "overlaytrans.show" && message.type !== "overlaytrans.hide") return;
    if (message.sessionId && message.sessionId !== sessionId) {
      respond({ ok: true });
      return;
    }
    if (message.type === "overlaytrans.hide" && message.sessionId) sessionId = undefined;
    if (message.sessionId && message.cue?.segment_id) {
      const next = message.cue;
      const late = overlay && latest && next.segment_id < latest.segment_id && reading.amend(next);
      if (late) {
        draw(latest, late, true);
        respond({ ok: true });
        return;
      }
      if (latest && (next.segment_id < latest.segment_id ||
          (next.segment_id === latest.segment_id &&
           (latest.status === "final" || next.revision <= latest.revision)))) {
        respond({ ok: true });
        return;
      }
      latest = next;
    }
    remove();
    if (message.type === "overlaytrans.hide") { reading.reset(); respond({ ok: true }); return; }
    const cue = message.cue;
    if (!cue || typeof cue.source !== "string" || typeof cue.translation !== "string") return;
    const visible = reading.present(cue);
    expiresAt = message.expiresIn ? Date.now() + message.expiresIn : undefined;
    draw(cue, visible, Boolean(message.sessionId));
    respond({ ok: true });
  });
})();
