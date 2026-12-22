(() => {
  // Injection can happen repeatedly; install a single listener in the isolated world.
  if (globalThis.overlayTransSubtitleInstalled) return;
  globalThis.overlayTransSubtitleInstalled = true;
  let overlay;
  chrome.runtime.onMessage.addListener((message, sender, respond) => {
    if (message.type !== "overlaytrans.show" && message.type !== "overlaytrans.hide") return;
    overlay?.remove();
    overlay = undefined;
    if (message.type === "overlaytrans.hide") { respond({ ok: true }); return; }
    const cue = message.cue;
    if (!cue || typeof cue.source !== "string" || typeof cue.translation !== "string") return;
    overlay = document.createElement("div");
    overlay.id = "overlaytrans-subtitle";
    overlay.style.cssText = "all:initial;position:fixed;left:10%;right:10%;bottom:6%;z-index:2147483647;pointer-events:none;";
    const shadow = overlay.attachShadow({ mode: "open" });
    const style = document.createElement("style");
    style.textContent = `
      section { font-family: Arial, sans-serif; text-align: center; color: white;
        background: rgba(10, 15, 24, .88); border-radius: 10px; padding: 14px 20px;
        box-shadow: 0 2px 12px #0008; overflow-wrap: anywhere;
        max-height: 40vh; overflow: auto; pointer-events: auto; }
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
    section.append(source, translation);
    shadow.append(style, section);
    document.documentElement.append(overlay);
    respond({ ok: true });
  });
})();
