import { spawnSync, spawn } from "node:child_process";
import { createServer } from "node:http";
import { createServer as pipe } from "node:net";
import { once } from "node:events";
import { createInterface } from "node:readline/promises";
import { randomUUID, randomBytes, createHash } from "node:crypto";
import { join } from "node:path";
import { realpathSync, mkdirSync, existsSync, readFileSync, writeFileSync, renameSync } from "node:fs";
import { pathToFileURL } from "node:url";
import { ensure, signIn, refreshSession, revoke, request, resource } from "./OAuth.mjs";
import { classify, describe, eventFailure, failure, pauseSeconds, refreshFailure } from "./Failure.mjs";

export function protect(bytes, decrypt = false) {
  // DPAPI input and output travel through private pipes, never command-line arguments.
  const action = decrypt ? "Unprotect" : "Protect";
  const command = "$ErrorActionPreference='Stop'; Add-Type -AssemblyName System.Security;" +
    "$raw=[Convert]::FromBase64String([Console]::In.ReadToEnd());" +
    "$result=[Security.Cryptography.ProtectedData]::" + action + "($raw,$null,'CurrentUser');" +
    "[Console]::Write([Convert]::ToBase64String($result))";
  const run = spawnSync(process.env.SystemRoot + "\\System32\\WindowsPowerShell\\v1.0\\powershell.exe",
    ["-NoProfile","-NonInteractive","-Command",command],
    {input:bytes.toString("base64"), encoding:"utf8", windowsHide:true, timeout:10000});
  ensure(run.status === 0 && run.stdout, "Windows credential protection failed");
  return Buffer.from(run.stdout, "base64");
}

export async function completed(body, start = performance.now(), onText) {
  let ttft;
  let pending = "", total = 0, text = "";
  for await (const chunk of body.pipeThrough(new TextDecoderStream())) {
    total += chunk.length;
    ensure(total < 1048576);
    pending += chunk;
    const lines = pending.split("\n");
    pending = lines.pop();
    for (const line of lines) {
      if (!line.startsWith("data:")) continue;
      const data = line.slice(5).trim();
      if (data === "[DONE]") continue;
      const event = JSON.parse(data);
      if (event.type === "response.output_text.delta") {
        if (event.delta) ttft ??= Math.round(performance.now() - start);
        text += event.delta;
        if (text.length <= 8192) onText?.(text);
      }
      if (["response.failed","response.incomplete","error"].includes(event.type)) throw eventFailure(event);
      if (event.type === "response.completed") {
        const result = event.response;
        ensure(result.status === "completed");
        if (!result.output?.length && text) result.output = [{type:"message",role:"assistant",
          content:[{type:"output_text",text}]}];
        if (ttft !== undefined) result.ttft_ms = ttft;
        return result;
      }
    }
  }
  throw failure("incomplete");
}

export function bridge(secret, defaultModel, send, allowed = [defaultModel]) {
  let busy = false;
  return createServer(async (req, res) => {
    if (req.method !== "POST" || req.url !== "/v1/responses" || req.headers.authorization !== "Bearer " + secret)
      return res.writeHead(403).end();
    if (busy) return res.writeHead(429, {"X-OT-Failure":"busy"}).end();
    busy = true;
    let sent = false;
    try {
      let raw = "";
      req.setEncoding("utf8");
      for await (const chunk of req) {
        raw += chunk;
        ensure(raw.length <= 131072);
      }
      const {instructions, input, stream_preview, timeout_ms = 3800, model:requested} = JSON.parse(raw);
      ensure(Number.isInteger(timeout_ms) && timeout_ms >= 500 && timeout_ms <= 7500);
      ensure(typeof input === "string" && typeof instructions === "string");
      const model = allowed.includes(requested) ? requested : defaultModel;
      const payload = {model, instructions, input:[{role:"user",content:input}], store:false, stream:true};
      if (["gpt-6-luna", "gpt-5.6-luna"].includes(model)) {
        payload.reasoning = {effort:"none"};
        payload.max_output_tokens = 256;
      }
      let preview;
      if (stream_preview === true) {
        const expected = JSON.parse(input).segment_id;
        let last = "", bytes = 0;
        preview = text => {
          const match = /^\s*\{\s*"segment_id"\s*:\s*(\d+)\s*,\s*"translation"\s*:\s*"((?:[^"\\\u0000-\u001f]|\\(?:["\\/bfnrt]|u[\da-fA-F]{4}))*)/.exec(text);
          if (!match || Number(match[1]) !== expected) return;
          const translation = JSON.parse('"' + match[2] + '"');
          if (!translation || translation === last || /[\ud800-\udbff]$/.test(translation)) return;
          const line = JSON.stringify({segment_id:expected,translation}) + "\n";
          bytes += Buffer.byteLength(line);
          if (bytes > 65536) return;
          last = translation;
          if (!res.headersSent) res.writeHead(200, {"Content-Type":"application/x-ndjson"});
          res.write(line);
        };
      }
      sent = true;
      const result = await send(payload, timeout_ms, preview);
      if (!res.headersSent) res.writeHead(200, {"Content-Type":"application/json"});
      res.end(JSON.stringify(result));
    } catch (error) {
      const reason = classify(error, sent ? "invalid_response" : "request");
      const pause = pauseSeconds(reason, error.retryAfter);
      console.error("ChatGPT review failed:", describe(reason, error));
      // A preview already committed the 200 status, so end the stream with the reason instead.
      if (res.headersSent) return res.end(JSON.stringify({failure:reason}));
      res.writeHead(pause ? 429 : 502, {"X-OT-Failure":reason, ...(pause ? {"Retry-After":String(pause)} : {})}).end();
    } finally { busy = false; }
  });
}

export async function runPlan(argv, managed) {
  const [action, exe, ...args] = argv;
  const interactive = !managed || managed.mode === "cli";
  const dir = join(process.env.LOCALAPPDATA, "OverlayTrans", "PlanLogin");
  const file = join(dir, "account.dpapi");
  const lock = pipe(socket => socket.destroy());
  lock.listen("\\\\.\\pipe\\OverlayTrans-Plan-" + createHash("sha256").update(dir).digest("hex"));
  await once(lock, "listening");
  const ui = createInterface({input:process.stdin, output:process.stdout});
  try {
    mkdirSync(dir, {recursive:true});
    const state = existsSync(file) ? JSON.parse(protect(readFileSync(file), true)) : {host:"urn:uuid:" + randomUUID()};
    function save(profile) {
      if (!profile?.refresh || state.profile?.sub !== profile.sub) { delete state.review; delete state.registered; }
      state.profile = profile;
      const temp = file + ".tmp";
      writeFileSync(temp, protect(Buffer.from(JSON.stringify(state))));
      renameSync(temp, file);
    }
    if (action === "models") ensure(state.profile?.refresh, "Sign in first");
    if (!existsSync(file) && action !== "logout") save();
    if (action === "logout") {
      const p = state.profile;
      if (p?.refresh) {
        await revoke(p);
        save({client:p.client, sub:p.sub, email:p.email});
      }
      console.log("Signed out of Overlay-Trans.");
      return;
    }
    const resume = action === "live" && (managed?.mode === "restore" || (!managed && process.env.OVERLAYTRANS_PLAN_RESUME === "1")) &&
      state.profile?.refresh && state.profile.sub && state.review?.sub === state.profile.sub && state.review.model;
    const registered = managed?.mode === "restore" && state.profile?.refresh && state.registered?.sub === state.profile.sub && state.registered?.model;
    if (managed?.mode === "restore") ensure(resume || registered,"Registration required");
    const preset = resume || registered || (action === "live" && (managed ? managed.preference : process.env.OVERLAYTRANS_PLAN_PREFERENCE));
    let choice = preset || action === "models" ? "" : "new";
    if (!interactive) choice = managed.mode === "replace" ? "n" : managed.mode === "connect" ? "r" : "";
    if (interactive && state.profile && !preset && action !== "models") {
      console.log("ChatGPT:", JSON.stringify(state.profile.email || "registered account"));
      choice = await ui.question("Enter to continue, R to sign in again, N to replace account: ");
      choice = choice.toLowerCase();
      ensure(["","r","n"].includes(choice), "Cancelled");
    }
    if (!state.profile?.refresh || choice) {
      const previous = state.profile;
      console.log("Continue with ChatGPT in your browser. Only approve Overlay-Trans if you intend to connect it.");
      const next = await signIn(state.host, choice === "n" ? undefined : previous);
      if (choice === "n" && previous?.refresh && next.client !== previous.client) await revoke(previous);
      save(next);
    }
    async function api(path, options) {
      if (state.profile.expires < Date.now() + 60000) {
        const next = await refreshSession(state.profile).catch(error => { throw refreshFailure(error); });
        save(next);
      }
      return request(resource + path, {...options, headers:{"Content-Type":"application/json",
        Authorization:"Bearer " + state.profile.access}});
    }
    ensure(action === "models" || action === "login" || (action === "live" && exe), "Invalid launcher arguments");
    const models = (await (await api("/models")).json()).models.filter(m => m.visibility === "list" && m.slug);
    ensure(models.length, "No ChatGPT models available");
    if (action === "login") {
      console.log("ChatGPT connected. Available models:", models.length);
      return;
    }
    models.forEach((m,i) => console.log(i, m.display_name || m.slug));
    if (action === "models") return;
    const index = preset ? String(models.findIndex(m => m.display_name === preset || m.slug === preset))
      : interactive ? await ui.question("Using ChatGPT plan. Model number: ")
      : String(Math.max(0,models.findIndex(m => m.slug === "gpt-6-luna")));
    ensure(/^\d+$/.test(index) && models[Number(index)], "Invalid model choice");
    const model = models[Number(index)].slug;
    const allowed = models.map(m => m.slug).filter(slug => /^[a-zA-Z0-9._-]{1,100}$/.test(slug)).slice(0,50);
    console.log("Selected model:", model);
    console.log("The paired extension can switch to another listed model for the next session.");
    console.log("Automatic review sends transcripts, DeepL drafts, recent translations and glossary to OpenAI.");
    console.log("If enabled, stream details and chat are included. Manage usage in ChatGPT Settings > Usage.");
    const approved = () => state.review?.sub === state.profile.sub && state.review?.model === model;
    function approve() {
      state.review = {sub:state.profile.sub,model};
      save(state.profile);
    }
    if (!interactive && !registered && !resume) {
      delete state.review;
      state.registered = {sub:state.profile.sub,model};
      save(state.profile);
    }
    if (interactive && (!resume || !approved())) {
      ensure(await ui.question("Type YES to allow live review on this and future launches with this account and model (logout to revoke): ") === "YES", "Cancelled");
      approve();
    }
    console.log("Using ChatGPT plan:", model);
    ui.close();
    const secret = randomBytes(32).toString("hex");
    const server = bridge(secret, model, async (payload, timeout, preview) => {
      if (!approved()) throw failure("consent");
      const start = performance.now();
      const response = await api("/responses", {method:"POST",body:JSON.stringify(payload),signal:AbortSignal.timeout(timeout)});
      return completed(response.body, start, preview);
    }, allowed);
    server.listen(0,"127.0.0.1");
    await once(server,"listening");
    try {
      if (managed) return await managed.ready({port:server.address().port,secret,model,allowed,approved:approved(),approve});
      const child = spawn(exe, args, {stdio:"inherit", env:{...process.env,
        OVERLAYTRANS_PLAN_PORT:String(server.address().port), OVERLAYTRANS_PLAN_SECRET:secret,
        OVERLAYTRANS_PLAN_MODEL:model, OVERLAYTRANS_PLAN_MODELS:allowed.join(",")}});
      const [code] = await once(child,"exit");
      process.exitCode = code ?? 1;
    } finally { server.close(); server.closeAllConnections(); }
  } finally { ui.close(); lock.close(); }
}

if (process.argv[1] && import.meta.url === pathToFileURL(realpathSync(process.argv[1])).href) {
  runPlan(process.argv.slice(2)).catch(error => {
    console.error(error.code === "EADDRINUSE" ? "Close the other ChatGPT session first." :
      error.constructor === Error && !error.code ? error.message : "ChatGPT connection failed. Check Node.js, network and account permissions.");
    process.exitCode = 1;
  });
}
