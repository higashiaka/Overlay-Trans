// Optional: provide playwright-core through NODE_PATH and a local Chromium executable.
const { chromium } = require("playwright-core");
const { spawn } = require("node:child_process");
const { once } = require("node:events");
const { createInterface } = require("node:readline");
const assert = require("node:assert/strict");
const path = require("node:path");

(async () => {
  const build = path.resolve(process.argv[2]);
  const ext = path.resolve(process.argv[3] ?? path.join(build, "extension"));
  const context = await chromium.launchPersistentContext("", {
    executablePath: chromium.executablePath(), headless: true,
    args: ["--disable-extensions-except=" + ext, "--load-extension=" + ext],
  });
  const server = spawn(path.join(build, "subtitle_server_helper.exe"), ["hybrid"], { windowsHide: true });
  try {
    const [line] = await once(createInterface({ input: server.stdout }), "line",
      { signal: AbortSignal.timeout(10000) });
    const [, port, token] = /port=(\d+) token=(\w+)/.exec(line);
    const worker = context.serviceWorkers()[0] ?? await context.waitForEvent("serviceworker", { timeout: 10000 });
    const popup = await context.newPage();
    await popup.goto(new URL("popup.html", worker.url()).href);
    await popup.waitForSelector("#start:enabled");
    for (const platform of ["twitch.tv", "youtube.com"]) {
      const page = await context.newPage();
      const twitch = platform.startsWith("twitch");
      // Intercept locally. No live sites, credentials or API requests are used.
      await page.route("**/*", route => route.fulfill({ contentType: "text/html",
        body: twitch ? '<div role="log"></div>' :
          '<iframe id="chatframe" srcdoc="<yt-live-chat-item-list-renderer><div id=items></div></yt-live-chat-item-list-renderer>"></iframe>' }));
      await page.goto("https://www." + platform + "/");
      await page.evaluate(() => {
        const player = document.createElement("div");
        player.id = "movie_player";
        player.style.cssText = "position:relative;width:640px;margin:80px";
        player.innerHTML = '<video style="display:block;width:100%;aspect-ratio:16/9"></video>';
        document.body.prepend(player);
        document.body.style.minHeight = "1800px";
        window.batches = [];
        window.listeners = [];
        window.chrome.runtime = { id: "test",
          onMessage: { addListener: fn => listeners.push(fn) },
          sendMessage: async m => { batches.push(m.batch); return {}; },
        };
      });
      for (const file of ["chat.js", "reading.js", "overlay.js"]) await page.addScriptTag({ path: path.join(ext, file) });
      await page.evaluate(() => {
        for (const type of ["overlaytrans.begin", "chat.begin"])
          for (const fn of listeners) fn({ type, sessionId: "local" }, {}, () => {});
      });
      await page.waitForFunction(() => batches.length, null, { timeout: 4000 });
      await page.evaluate(isTwitch => {
        const root = isTwitch ? document.querySelector('[role="log"]') :
          document.querySelector("iframe").contentDocument.querySelector("#items");
        root.innerHTML = isTwitch ?
          '<div class="chat-line__message"><span>author</span><span data-a-target="chat-line-message-body">こんにちは</span></div>' :
          '<yt-live-chat-text-message-renderer><span>author</span><span id="message">こんにちは</span></yt-live-chat-text-message-renderer>';
      }, twitch);
      await page.waitForFunction(() => batches.length > 1, null, { timeout: 4000 });
      const batch = await page.evaluate(() => batches.join("\n"));
      assert.ok(batch.includes("こんにちは") && !batch.includes("author"));
      const cues = await popup.evaluate(async ({ port, token, batch }) => {
        const api = await import("./client.mjs");
        const controller = new AbortController();
        const capabilities = {};
        const remoteId = await api.openLive(port, token, fetch, "hybrid", capabilities);
        if (!capabilities.context || !capabilities.sequence) throw new Error("Missing server capabilities");
        const session = { port, token, controller, remoteId };
        if (!await api.sendChat(session, batch)) throw new Error("Chat request rejected");
        const events = [];
        for (let i = 0; i < 30 && events.length < 2; i++) {
          const data = new Int16Array(1600).fill(i < 2 ? 5000 : 0);
          const event = await api.sendLiveAudio(port, token, remoteId, data.buffer, controller.signal, fetch, undefined, i + 1);
          if (event) events.push(event);
          await new Promise(resolve => setTimeout(resolve, 15));
        }
        await api.closeLive(port, token, remoteId);
        return events;
      }, { port: Number(port), token, batch });
      assert.deepEqual(cues.map(c => c.translation), ["draft", "context"]);
      await page.evaluate(events => {
        for (const cue of events) for (const fn of listeners)
          fn({ type: "overlaytrans.show", sessionId: "local", cue }, {}, () => {});
      }, cues);
      assert.equal(await page.locator("#overlaytrans-subtitle .translation").innerText(), "context");
      for (const width of [640, 480]) {
        await page.evaluate(w => {
          document.querySelector("#movie_player").style.width = w + "px";
          scrollTo(0, 640 - w);
        }, width);
        await page.waitForFunction(() => {
          const rect = document.querySelector("video").getBoundingClientRect();
          const cue = document.querySelector("#movie_player > #overlaytrans-subtitle")?.getBoundingClientRect();
          return cue && cue.left >= rect.left && cue.right <= rect.right && cue.top >= rect.top &&
            Math.abs(rect.bottom - cue.bottom - rect.height * .06) < 1;
        }, null, { timeout: 2000 });
      }
      await page.close();
      console.log(platform + " fixture and native hybrid HTTP passed");
    }
  } finally {
    server.kill();
    await context.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
