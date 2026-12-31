// Optional Chromium integration with real MV3 permissions, native STT.
const { chromium } = require("playwright-core");
const { spawn } = require("node:child_process");
const { once } = require("node:events");
const { createInterface } = require("node:readline");
const assert = require("node:assert/strict");
const path = require("node:path");
const fs = require("node:fs");

(async () => {
  if (![5, 6].includes(process.argv.length)) throw new Error("Expected build directory, Whisper model and WAV");
  const [dir, model, wav, extension] = process.argv.slice(2).map(value => path.resolve(value));
  for (const input of [model, wav]) assert.ok(fs.statSync(input).isFile());
  const ext = extension ?? path.join(dir, "extension");
  const context = await chromium.launchPersistentContext("", {
    executablePath: chromium.executablePath(), headless: true, ignoreDefaultArgs: ["--mute-audio"],
    args: ["--disable-extensions-except=" + ext, "--load-extension=" + ext,
      "--enable-unsafe-extension-debugging", "--autoplay-policy=no-user-gesture-required"],
  });
  const chat = process.env.OVERLAYTRANS_TEST_CHAT === "1";
  const viewer = process.env.OVERLAYTRANS_TEST_VIEWER === "1";
  const restart = process.env.OVERLAYTRANS_TEST_RESTART === "1";
  const launch = () => chat ? spawn(path.join(dir,"subtitle_server_helper.exe"), ["hybrid"],
    {windowsHide:true,stdio:["ignore","pipe","ignore"]}) : spawn(path.join(dir, "overlaytrans.exe"), ["live", model, "0"],
    { windowsHide: true, stdio: ["ignore", "pipe", "ignore"] });
  let server = launch();
  try {
    const [line] = await once(createInterface({ input: server.stdout }), "line",
      { signal: AbortSignal.timeout(30000) });
    const [, port, token] = /port=(\d+) token=(\w+)/.exec(line);
    const worker = context.serviceWorkers()[0] ?? await context.waitForEvent("serviceworker", { timeout: 10000 });
    const id = new URL(worker.url()).hostname;
    const controls = await context.newPage();
    await controls.goto(new URL("popup.html", worker.url()).href);
    const page = await context.newPage();
    await page.route("**/*", route => route.fulfill({ contentType: "text/html", body: '<main id="movie_player" style="position:relative;width:640px"><video width="640" height="360"></video></main>' }));
    await page.goto(chat ? "https://www.youtube.com/watch?v=fixture" : "https://capture.test/");
    if (viewer) await page.evaluate(() => {
      setInterval(() => document.querySelector("main").textContent = String(performance.now()), 40);
    });
    await page.bringToFront();
    const browserSession = await context.browser().newBrowserCDPSession();
    const { targetInfos } = await browserSession.send("Target.getTargets", { filter: [{ type: "tab" }] });
    const targetInfo = targetInfos.find(info => info.url === page.url());
    assert.ok(targetInfo, "Chromium did not expose the capture tab");
    await browserSession.send("Extensions.triggerAction", { id, targetId: targetInfo.targetId });
    if (chat) {
      const result = await controls.evaluate(({port,token}) => chrome.runtime.sendMessage({
        type:"live.start",port,token,options:{chat:true,mode:"hybrid"}}), {port:Number(port),token});
      assert.ok(result.ok,result.error);
      await page.evaluate(() => {
        const frame = document.createElement("iframe");
        frame.id = "chatframe";
        frame.srcdoc = "<yt-live-chat-item-list-renderer><div id=items></div></yt-live-chat-item-list-renderer>";
        document.body.append(frame);
      });
      const waitStatus = async check => {
        for (let i = 0; i < 50; ++i) {
          const status = await controls.evaluate(() => chrome.runtime.sendMessage({type:"live.status"}));
          if (check(status)) return;
          await new Promise(resolve => setTimeout(resolve, 150));
        }
        throw new Error("Chat status timeout");
      };
      await waitStatus(s => s.collection?.root);
      await page.evaluate(() => {
        const root = document.querySelector("iframe").contentDocument.querySelector("#items");
        root.innerHTML = '<yt-live-chat-text-message-renderer id="t1"><span id="message">こんにちは</span></yt-live-chat-text-message-renderer>';
      });
      await waitStatus(s => s.metrics?.chat_received === 1);
    } else if (!viewer && !restart) {
      await controls.evaluate(code => {
        document.querySelector("#code").value = code;
        document.querySelector("#pair").click();
      },line);
      await controls.waitForFunction(() => document.querySelector("#translator").value === "stt", null, {timeout:5000});
      // Keep native registration isolated from the developer's real browser.
      await worker.evaluate(async link => {
        chrome.runtime.sendNativeMessage = async () => link;
        await chrome.storage.local.set({auto:true});
      }, {port:Number(port),token});
      await controls.evaluate(() => document.querySelector("#start").click());
      await controls.waitForFunction(() => !document.querySelector("#stop").hidden, null, {timeout:10000});
      assert.ok((await worker.evaluate(()=>chrome.tabCapture.getCapturedTabs())).some(t=>t.status==="active"));
      const previous = await worker.evaluate(async () => (await chrome.storage.local.get("resume")).resume);
      assert.ok(previous?.documentId);
      await worker.evaluate(() => chrome.offscreen.closeDocument());
      // Immediately reopen while the server still holds the interrupted session.
      await browserSession.send("Extensions.triggerAction", { id, targetId: targetInfo.targetId });
      let restored = false;
      for (let i=0; i<65; ++i) {
        await new Promise(resolve=>setTimeout(resolve,200));
        const status = await controls.evaluate(()=>chrome.runtime.sendMessage({type:"live.status"}));
        const {resume} = await worker.evaluate(()=>chrome.storage.local.get("resume"));
        const active = await worker.evaluate(async()=> (await chrome.tabCapture.getCapturedTabs()).some(t=>t.status==="active"));
        if (status.running && resume?.sessionId === status.sessionId && status.sessionId !== previous.sessionId && active) {
          restored = true;
          break;
        }
        if (i%10===0) console.log("resume",status.running,!!resume,active,status.error);
      }
      assert.ok(restored);
    } else {
    const result = await controls.evaluate(async ({ port, token, viewer, restart }) => {
      return chrome.runtime.sendMessage({ type: "live.start", port, token,
        options: { viewer, translator:"stt", from:"ja", to:"Korean", source: true, size: 29, bottom: 12, opacity: 70 } });
    }, { port: Number(port), token, viewer, restart });
    assert.ok(result.ok, result.error);
    }
    const tabs = await worker.evaluate(() => chrome.tabCapture.getCapturedTabs());
    assert.ok(tabs.some(tab => tab.status === "active"));
    if (restart) {
      const exited = once(server, "exit");
      server.kill();
      await exited;
      server = launch();
      const [next] = await once(createInterface({input: server.stdout}), "line",
        {signal: AbortSignal.timeout(15000)});
      await controls.evaluate(async code => {
        const {parseCode} = await import("./pairing.mjs");
        await chrome.storage.session.set({link: parseCode(code)});
      }, next);
      await controls.waitForFunction(async () =>
        (await chrome.runtime.sendMessage({type:"live.status"})).reconnecting, null, {timeout:5000});
      await controls.waitForFunction(async () => {
        const status = await chrome.runtime.sendMessage({type:"live.status"});
        return status.running && !status.reconnecting;
      }, null, {timeout:30000});
    }
    await page.evaluate(async data => {
      const audio = new AudioContext();
      const samples = await audio.decodeAudioData(Uint8Array.from(atob(data), c => c.charCodeAt(0)).buffer);
      const node = audio.createBufferSource();
      node.buffer = samples;
      node.connect(audio.destination);
      await audio.resume();
      window.started = performance.now();
      node.start();
      window.audio = audio;
    }, fs.readFileSync(wav).toString("base64"));
    if (viewer) {
      const watch = context.pages().find(p => p.url().endsWith("/viewer.html"));
      assert.ok(watch);
      watch.on("pageerror", e => console.log(e.message));
      await watch.waitForFunction(() => document.querySelector("video").currentTime > 0 &&
        /[\u3040-\u30ff\u4e00-\u9fff]/u.test(document.querySelector("#caption").textContent), null, {timeout: 18000}).catch(async error => {
        console.log(await watch.evaluate(() => {
          const v = document.querySelector("video");
          return [v.currentTime, v.paused, v.readyState, v.error?.message, document.body.innerText];
        }));
        console.log(await controls.evaluate(() => chrome.runtime.sendMessage({type:"live.status"})));
        throw error;
      });
      assert.equal(await page.locator("#overlaytrans-subtitle").count(), 0);
      assert.equal(await watch.locator("#delay").isEnabled(), true, "Expected buffered playback");
      await watch.click("#stop");
      console.log("Whisper and delayed viewer passed");
      return;
    }
    const overlay = page.locator("#overlaytrans-subtitle");
    await overlay.waitFor({ timeout: 20000 });
    const elapsed = await page.evaluate(() => performance.now() - window.started);
    const translation = overlay.locator(".translation");
    if (chat) {
      await page.waitForFunction(() => document.querySelector("#overlaytrans-subtitle")?.shadowRoot?.querySelector(".translation")?.textContent === "context", null, {timeout:10000}).catch(async e => {
        const m = await controls.evaluate(async () => (await chrome.runtime.sendMessage({type:"live.status"})).metrics);
        console.log(m?.chat_received, m?.chat_selected, m?.llm_ms.count, m?.delivered);
        throw e;
      });
      const status = await controls.evaluate(() => chrome.runtime.sendMessage({type:"live.status"}));
      assert.equal(status.metrics.chat_selected,1);
      await controls.evaluate(() => chrome.runtime.sendMessage({type:"live.stop"}));
      console.log("Delayed YouTube iframe -> MV3 -> native context -> overlay passed");
      return;
    }
    if (!viewer && !restart) {
      assert.match(await translation.innerText(), /[ぁ-んァ-ン一-龯]/u);
      assert.equal(await page.locator("#movie_player > #overlaytrans-subtitle").count(), 1);
      assert.equal(await overlay.locator(".source").count(), 0);
      await controls.evaluate(() => document.querySelector("#stop").click());
      await overlay.waitFor({state:"detached",timeout:5000});
      assert.equal(await worker.evaluate(async () => (await chrome.storage.local.get("resume")).resume),undefined);
      console.log("Popup pairing -> tab capture -> Whisper original inside player (ms)", Math.round(elapsed));
      return;
    }
    assert.ok((await translation.innerText()).length);
    assert.equal(await translation.evaluate(el => getComputedStyle(el).fontSize), "29px");
    assert.equal(await overlay.evaluate(el => el.style.bottom), "12%");
    // Fullscreen uses the top layer. The overlay must follow the player and come back.
    await page.evaluate(() => document.querySelector("main").requestFullscreen());
    await page.locator("main #overlaytrans-subtitle").waitFor({ timeout: 2000 });
    await page.evaluate(() => document.exitFullscreen());
    await page.locator("#movie_player > #overlaytrans-subtitle").waitFor({ timeout: 2000 });
    const stopped = await controls.evaluate(() => chrome.runtime.sendMessage({ type: "live.stop" }));
    assert.ok(stopped.ok, stopped.error);
    await overlay.waitFor({ state: "detached", timeout: 5000 });
    const status = await controls.evaluate(() => chrome.runtime.sendMessage({ type: "live.status" }));
    assert.equal(status.running, false);
    console.log("Tab capture -> Whisper -> Shadow DOM passed. First visible cue (ms):", Math.round(elapsed));
  } finally {
    server.kill();
    await context.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
