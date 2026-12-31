const { chromium } = require("playwright-core");
const {spawn} = require("node:child_process");
const {once} = require("node:events");
const {createInterface} = require("node:readline");
const {resolve} = require("node:path");
const fs = require("node:fs");
const assert = require("node:assert/strict");

(async()=>{
  const [exe,model,wav,ext] = process.argv.slice(2).map(file=>resolve(file));
  const server=spawn(exe,["live",model,"0"],{windowsHide:true,stdio:["ignore","pipe","ignore"]});
  let browser;
  try {
    const [line] = await once(createInterface({input:server.stdout}),"line",{signal:AbortSignal.timeout(15000)});
    const [,port,token]=/^port=(\d+) token=(\w+)/.exec(line);
    browser=await chromium.launchPersistentContext("",{headless:true,executablePath:process.env.OT_BROWSER||chromium.executablePath(),
      ignoreDefaultArgs:["--mute-audio","--disable-extensions"],args:["--enable-unsafe-extension-debugging","--autoplay-policy=no-user-gesture-required"]});
    const install=await browser.browser().newBrowserCDPSession();
    await install.send("Extensions.loadUnpacked",{path:ext});
    let worker=browser.serviceWorkers()[0]??await browser.waitForEvent("serviceworker",{timeout:10000});
    const extensionId = new URL(worker.url()).hostname;
    const manage=await browser.newPage();
    await manage.goto("chrome://extensions");
    await manage.evaluate(()=>chrome.developerPrivate.updateProfileConfiguration({inDeveloperMode:true}));
    const initialize=()=>worker.evaluate(async link=>{
      chrome.runtime.sendNativeMessage=async()=>link;
      await chrome.storage.local.set({auto:true,prefs:{translator:"stt",from:"ja",to:"Korean",interim:0}});
    },{port:+port,token});
    await initialize();
    const page=await browser.newPage();
    page.on("pageerror",e=>console.log(e.message));
    page.on("console",m=>{if(m.type()==="error") console.log(m.text().slice(0,140));});
    const sample=fs.readFileSync(wav).toString("base64");
    await page.route("**/*",route=>route.fulfill({contentType:"text/html",body:
      '<main id="movie_player" style="position:relative;width:640px"><video width="640" height="360" autoplay loop></video></main>'+
      '<script>const blob=new Blob([Uint8Array.from(atob("'+sample+'"),c=>c.charCodeAt(0))],{type:"audio/wav"});document.querySelector("video").src=URL.createObjectURL(blob)</script>'}));
    for (const url of ["https://www.youtube.com/watch?v=fixture","https://www.twitch.tv/fixture"]) {
      await page.goto(url);
      await page.bringToFront();
      const check=async()=>{
        const node=page.locator("#overlaytrans-subtitle .translation");
        await node.waitFor({timeout:18000});
        assert.match(await node.innerText(),/[ぁ-んァ-ン一-龯]/u);
      };
      await check();
      console.log("Automatic captions",new URL(url).hostname);
      if (url.includes("youtube")) {
        const ready=browser.waitForEvent("serviceworker",{timeout:2000}).catch(()=>null);
        await worker.evaluate(()=>chrome.storage.session.set({beforeReload:true}));
        await manage.evaluate(id=>chrome.developerPrivate.reload(id,{failQuietly:true}),extensionId);
        worker=(await ready)??browser.serviceWorkers()[0];
        if (!worker) {
          const cdp=await browser.browser().newBrowserCDPSession();
          console.log("state",await manage.evaluate(async id=>{const info=await chrome.developerPrivate.getExtensionInfo(id);return [info.state,info.disableReasons,info.runtimeErrors.map(e=>e.message)]},extensionId));
          console.log("target types",(await cdp.send("Target.getTargets")).targetInfos.map(t=>t.type));
          worker=await browser.waitForEvent("serviceworker",{timeout:4500});
        }
        assert.ok(!(await worker.evaluate(async()=>(await chrome.storage.session.get("beforeReload")).beforeReload)));
        await initialize();
        await page.evaluate(()=>document.querySelector("#overlaytrans-subtitle")?.remove());
        await check();
        const fresh=await worker.evaluate(()=>chrome.runtime.sendMessage({target:"offscreen",type:"live.status"}));
        assert.ok(fresh?.running && fresh.count>0,"Expected new captions after extension reload");
        console.log("Automatic captions after extension reload");
      }
      const popup=browser.pages().find(p=>p!==page && p!==manage) ?? await browser.newPage();
      await page.bringToFront();
      await popup.goto(new URL("popup.html",worker.url()).href);
      await popup.waitForSelector("#stop",{timeout:5000}).catch(async e=>{console.log("status",await popup.evaluate(async()=>{const s=await chrome.runtime.sendMessage({type:"live.status"});return [s.running,s.error,document.querySelector("#feedback").textContent]}));throw e});
      await popup.evaluate(()=>document.querySelector("#stop").click());
      await popup.waitForFunction(()=>document.querySelector("#stop").hidden,null,{timeout:5000});
      await popup.goto("about:blank");
      await page.bringToFront();
      await page.waitForTimeout(3300);
      assert.equal(await page.locator("#overlaytrans-subtitle").count(),0);
      assert.ok(await worker.evaluate(async()=>Boolean((await chrome.storage.local.get("pausedPlayer")).pausedPlayer)));
    }
  } finally {server.kill();await browser?.close();}
})().catch(e=>{console.error(e.message);process.exitCode=1;});
