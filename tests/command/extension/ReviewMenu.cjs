const {chromium} = require("playwright-core");
const {spawn} = require("node:child_process");
const {once} = require("node:events");
const {createInterface} = require("node:readline");
const {resolve} = require("node:path");
const assert = require("node:assert/strict");

(async () => {
  const [exe, model, ext] = process.argv.slice(2).map(p => resolve(p));
  const server = spawn(exe, ["live", model, "0"], {windowsHide:true,stdio:["ignore","pipe","ignore"],
    env:{...process.env, DEEPL_API_KEY:"dummy:fx", OVERLAYTRANS_PLAN_SECRET:"a".repeat(64),
      OVERLAYTRANS_PLAN_PORT:"9999", OVERLAYTRANS_PLAN_MODEL:"test", OVERLAYTRANS_PLAN_MODELS:"test,second", OVERLAYTRANS_GLOSSARY:""}});
  let browser;
  try {
    const [line] = await once(createInterface({input:server.stdout}), "line",{signal:AbortSignal.timeout(30000)});
    assert.ok(/^port=\d+ token=\w+/.test(line));
    browser = await chromium.launchPersistentContext("",{headless:true, executablePath:chromium.executablePath(),
      args:["--disable-extensions-except="+ext,"--load-extension="+ext]});
    const worker = browser.serviceWorkers()[0] ?? await browser.waitForEvent("serviceworker",{timeout:10000});
    await worker.evaluate(() => chrome.storage.local.set({prefs:{translator:"deepl",service:"openai",chat:false}}));
    const page = await browser.newPage();
    await page.goto(new URL("popup.html",worker.url()).href);
    await page.fill("#code",line);
    await page.click("#pair");
    await page.waitForFunction(() => document.querySelector("#connection").open === false,null,{timeout:5000});
    assert.equal(await page.locator('#translator option[value="hybrid"]').isDisabled(),false);
    await page.selectOption("#translator","hybrid");
    assert.equal(await page.locator('#service option[value="chatgpt"]').isDisabled(),false);
    await page.selectOption("#service","chatgpt");
    await page.check("#chat");
    await page.evaluate(() => document.querySelector("#save").closest("details").open = true);
    await page.evaluate(() => {
      document.querySelector("#planModel").value = "second";
      document.querySelector("#dynamic").checked = true;
      document.querySelector("#align").click();
      document.querySelector("#early").click();
      document.querySelector("#interim").value = "0";
      document.querySelector("#history").value = "35";
    });
    await page.click("#save");
    await page.waitForFunction(() => document.querySelector("#feedback").textContent.length > 0);
    await page.reload();
    await page.waitForFunction(() => document.querySelector("#dynamic").checked, null, {timeout:5000});
    assert.equal(await page.inputValue("#interim"), "0");
    assert.equal(await page.isChecked("#align"), true);
    assert.equal(await page.isChecked("#early"), true);
    assert.equal(await page.inputValue("#history"), "35");
    await page.waitForFunction(() => document.querySelector("#planModel").value === "second", null, {timeout:5000});
    const result = await page.evaluate(async () => {
      const {link} = await chrome.storage.session.get("link");
      const {prefs} = await chrome.storage.local.get("prefs");
      const client = await import("./client.mjs");
      const caps = {};
      const id = await client.openLive(link.port,link.token,fetch,prefs.mode,caps,prefs);
      await client.closeLive(link.port,link.token,id);
      return [prefs.translator,prefs.service,prefs.chat,caps.context];
    });
    assert.deepEqual(result,["hybrid","chatgpt",true,true]);
    console.log("Verified selectable hybrid + ChatGPT, chat, context and native session start/stop");
  } finally {
    server.kill();
    await browser?.close();
  }
})().catch(error=>{console.error(error);process.exitCode=1});
