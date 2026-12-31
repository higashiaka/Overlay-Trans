const {chromium} = require("playwright-core");
const {spawn,execFileSync} = require("node:child_process");
const {once} = require("node:events");
const {createInterface} = require("node:readline");
const {resolve,join,dirname} = require("node:path");
const {mkdtempSync,rmSync,copyFileSync,writeFileSync} = require("node:fs");
const {tmpdir} = require("node:os");
const assert = require("node:assert/strict");

(async()=>{
  const [exe,model,ext] = process.argv.slice(2).map(x=>resolve(x));
  const launcher = resolve(__dirname,"../../../src/overlaytrans/config/LiveProfile.mjs");
  const home = mkdtempSync(join(tmpdir(),"ot-api-"));
  const env = {...process.env,USERPROFILE:home,HOME:home,LOCALAPPDATA:home};
  // Real account lifecycle, storage, launcher and browser. Replace only OAuth/network.
  const plan = join(home,"Plan.mjs");
  for (const name of ["Plan.mjs","Failure.mjs"])
    copyFileSync(resolve(__dirname,"../../../src/overlaytrans/translation/chatgpt",name),join(home,name));
  writeFileSync(join(home,"OAuth.mjs"),`
    export const resource = "https://test.invalid";
    export function ensure(x) { if (!x) throw Error("check"); }
    export async function signIn(host,old) {
      ensure(host.startsWith("urn:uuid:") && !old);
      return {client:"fixture",sub:"user",refresh:"fake-refresh",access:"fake-access",expires:Date.now()+3600000};
    }
    export async function revoke(p) {ensure(p.refresh==="fake-refresh");}
    export function refreshSession() {throw Error("unexpected refresh");}
    export async function request(url,params) {
      ensure(url===resource+"/models" && params.headers.Authorization==="Bearer fake-access");
      return Response.json({models:[{slug:"test",visibility:"list"},{slug:"gpt-6-luna",visibility:"list"}]});
    }
  `);
  for (const key of Object.keys(env)) if (/API_KEY|^OVERLAYTRANS_(PLAN|LLM)|OMNIROUTE/.test(key)) delete env[key];
  let browser,child;
  function stop() {
    if (child?.exitCode === null) execFileSync("taskkill",["/pid",String(child.pid),"/t","/f"],{windowsHide:true});
    child = undefined;
  }
  async function start(page,first) {
    const args = [launcher,exe,plan,dirname(model),...(first?["api",model,"10"]:["resume"])];
    child = spawn(process.execPath,args,{env,windowsHide:true,stdio:["ignore","pipe","ignore"]});
    const lines = createInterface({input:child.stdout,signal:AbortSignal.timeout(15000)});
    let line;
    for await (const row of lines) if (row.startsWith("port=")) {line=row; break;}
    assert.ok(/^port=\d+ token=/.test(line));
    if (first) {
      await page.reload();
      await page.fill("#code",line);
      await page.uncheck("#auto");
      await page.click("#pair");
    } else {
      // Simulate only the OS host, without touching the user's native registration.
      await browser.serviceWorkers()[0].evaluate(async code=>{
        const [,port,token] = /^port=(\d+) token=(\w+)/.exec(code);
        chrome.runtime.sendNativeMessage = async (name,request)=>{
          if (name !== "com.overlaytrans.connection" || request?.type !== "connect")
            throw Error("Invalid native message");
          return {port:Number(port),token};
        };
        await chrome.storage.local.set({auto:true});
      },line);
      await page.reload();
    }
    await page.waitForSelector("#api",{timeout:5000});
    await page.click("#api summary");
    await page.selectOption("#apiService","openai");
  }
  try {
    browser = await chromium.launchPersistentContext("",{headless:true,executablePath:chromium.executablePath(),
      args:["--disable-extensions-except="+ext,"--load-extension="+ext]});
    const worker = browser.serviceWorkers()[0] ?? await browser.waitForEvent("serviceworker");
    await worker.evaluate(()=>chrome.storage.local.set({auto:false}));
    const page = await browser.newPage();
    page.setDefaultTimeout(8000);
    await page.goto(new URL("popup.html",worker.url()).href);
    await start(page,true);
    await page.fill("#apiKey","not-a-real-secret");
    await page.fill("#apiModel","test-model");
    await page.click("#apiSave");
    await page.waitForFunction(()=>document.querySelector("#apiResult").textContent.length>0,null,{timeout:4000})
      .catch(async()=>{throw Error(await page.textContent("#feedback"))});
    assert.equal(await page.inputValue("#translator"),"llm");
    assert.equal(await page.inputValue("#apiKey"),"");
    assert.ok(!JSON.stringify(await worker.evaluate(()=>chrome.storage.local.get())).includes("not-a-real-secret"));
    stop();
    await start(page,false);
    assert.ok(await page.isEnabled("#apiRemove"));
    await page.selectOption("#translator","llm");
    await page.selectOption("#service","openai");
    page.once("dialog",d=>d.accept());
    await page.click("#apiRemove");
    await page.waitForFunction(()=>document.querySelector("#apiRemove").disabled,null,{timeout:4000});
    assert.equal(await page.inputValue("#translator"),"stt");
    await page.selectOption("#apiService","chatgpt");
    assert.ok(!await page.isVisible("#apiKey"));
    await page.waitForFunction(()=>!document.querySelector("#apiRemove").disabled &&
      document.querySelector("#planModel").options.length===3,null,{timeout:12000});
    assert.equal(await page.inputValue("#service"),"chatgpt");
    const account = () => page.evaluate(async()=>{
      const {link} = await chrome.storage.session.get("link");
      const {checkLive} = await import("./client.mjs");
      return (await checkLive(link.port,link.token)).account;
    });
    assert.equal(await account(),"registered");
    page.once("dialog",d=>d.dismiss());
    await page.click("#start");
    assert.equal(await account(),"registered");
    await page.evaluate(async()=>{
      const {link} = await chrome.storage.session.get("link");
      const {accountAction} = await import("./client.mjs");
      await accountAction(link,"approve");
    });
    assert.equal(await account(),"ready");
    assert.ok(!JSON.stringify(await worker.evaluate(()=>chrome.storage.local.get())).includes("fake-refresh"));
    stop();
    await start(page,false);
    await page.selectOption("#apiService","chatgpt");
    assert.ok(await page.isEnabled("#apiRemove"));
    assert.equal(await page.locator("#planModel option").count(),3);
    assert.equal(await account(),"ready");
    page.once("dialog",d=>d.accept());
    await page.click("#apiRemove");
    await page.waitForFunction(()=>document.querySelector("#apiRemove").disabled &&
      document.querySelector("#planModel").options.length===1,null,{timeout:10000});
    stop();
    await start(page,false);
    assert.equal(await account(),"idle");
  } finally {
    stop();
    await browser?.close();
    rmSync(home,{recursive:true,force:true});
  }
})().catch(e=>{console.error(e.message);process.exitCode=1});
