(() => {
  if (globalThis.overlayChatInstalled) return;
  globalThis.overlayChatInstalled = true;
  const twitch = {
    root: () => document.querySelector('[data-test-selector="chat-scrollable-area__message-container"],.chat-scrollable-area__message-container,[role="log"]'),
    line: '.chat-line__message,.seventv-message,[data-a-target="chat-line-message"]',
    body: '[data-a-target="chat-line-message-body"],.seventv-chat-message-body',
    category: () => document.querySelector('[data-a-target="stream-game-link"]')?.textContent,
  };
  const youtube = {
    root: () => (document.querySelector("iframe#chatframe")?.contentDocument ?? document)
      .querySelector("yt-live-chat-item-list-renderer #items"),
    line: "yt-live-chat-text-message-renderer",
    body: "#message",
    category: () => document.querySelector("ytd-watch-metadata #owner #channel-name")?.textContent,
  };
  const adapter = /(^|\.)twitch\.tv$/.test(location.hostname) ? twitch :
    /(^|\.)youtube\.com$/.test(location.hostname) ? youtube : null;


  const clean = value => (value ?? "").replace(/[\u0000-\u001f]+/g, " ").trim();
  let timer, observer, session;
  function stop() {
    clearInterval(timer);
    observer?.disconnect();
    session = undefined;
  }
  function start(id) {
    stop();
    session = id;
    if (!adapter) {
      void chrome.runtime.sendMessage({type:"chat.batch", sessionId:id, batch:"",
        collection:{reason:"지원하지 않는 사이트 · Twitch와 YouTube만 지원"}});
      return;
    }
    const recent = [];
    let last, lastReport = 0;
    const seen = new WeakSet();
    const pending = [];
    let root, lastTitle, busy = false;
    function add(line) {
      if (seen.has(line) || pending.length >= 32) return;
      const body = line.querySelector(adapter.body);
      if (!body && adapter === twitch) {
        const fragments = [...line.querySelectorAll(".text-fragment")];
        if (fragments.length) return collect(line, fragments.map(f => f.textContent).join(""));
      }
      if (!body) return;
      const text = clean(body.textContent + " " +
        [...body.querySelectorAll("img[alt]")].slice(0, 4).map(img => img.alt).join(" "));
      collect(line, text);
    }
    function collect(line, value) {
      const text = clean(value);
      if (!text || text.length > 75 || text.includes("://")) return;
      seen.add(line);
      last = Date.now();
      recent.push(last);
      const messageId = clean(line.id || line.dataset.id || crypto.randomUUID()).slice(0, 80);
      pending.push({at:last, line:messageId + "\t" + text});
    }
    observer = new MutationObserver(records => {
      for (const record of records) for (const node of record.addedNodes) {
        if (node.nodeType !== 1) {
          const line = node.parentElement?.closest(adapter.line);
          if (line) add(line);
          continue;
        }
        const parent = node.closest(adapter.line);
        if (parent) add(parent);
        else node.querySelectorAll(adapter.line).forEach(add);
      }
    });
    timer = setInterval(async () => {
      if (busy) return;
      let next, reason;
      try {
        next = adapter.root();
        const frame = adapter === youtube && document.querySelector("iframe#chatframe");
        if (frame && !frame.contentDocument) reason = "채팅 iframe 접근 불가";
      } catch { reason = "채팅 DOM 접근 실패"; }
      if (next !== root) {
        observer.disconnect();
        root = next;
        if (root) observer.observe(root, { childList: true, subtree: true });
      }
      const title = clean([location.hostname, document.title, adapter.category()].filter(Boolean).join(" | ")).slice(0, 150);
      if (lastTitle !== title) {
        pending.unshift({line:"stream\t" + title});
        lastTitle = title;
      }
      const now = Date.now();
      if (!pending.length && now - lastReport < 2500) return;
      lastReport = now;
      while (recent.length && recent[0] < now - 10000) recent.shift();
      if (!reason && !root) reason = "채팅창 없음 또는 로딩 중";
      busy = true;
      try {
        const reply = await chrome.runtime.sendMessage({ type: "chat.batch", sessionId: id,
          collection:{root:!!root, recent:recent.length, last, reason},
          batch: pending.splice(0, 7).map(item => item.at ?
            "@" + Math.max(0,now - item.at) + ":" + item.line : item.line).join("\n") });
        if (reply?.stop && session === id) stop();
      } catch { /* Retry the next status update after service worker wakeup. */ }
      finally { busy = false; }
    }, 500);
  }

  chrome.runtime.onMessage.addListener(message => {
    if (message.type === "overlaytrans.begin") {
      stop();
    }
    if (message.type === "chat.begin") start(message.sessionId);
    if (message.type === "overlaytrans.hide" && message.sessionId === session) stop();
  });
})();
