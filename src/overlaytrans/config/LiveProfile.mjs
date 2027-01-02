import {createCipheriv, createDecipheriv, randomBytes} from "node:crypto";
import {readdirSync, existsSync, mkdirSync, readFileSync, writeFileSync, renameSync, realpathSync} from "node:fs";
import {homedir} from "node:os";
import {join, dirname, resolve} from "node:path";
import {pathToFileURL} from "node:url";
import {createServer} from "node:http";
import {spawn} from "node:child_process";
import {once} from "node:events";

const fields = new Map([
  ["deepl", ["DEEPL_API_KEY"]],
  ["openai", ["OPENAI_API_KEY","OPENAI_TRANSLATION_MODEL"]],
  ["claude", ["ANTHROPIC_API_KEY","ANTHROPIC_TRANSLATION_MODEL"]],
  ["gemini", ["GEMINI_API_KEY","GEMINI_TRANSLATION_MODEL"]],
  ["openrouter", ["OPENROUTER_API_KEY","OPENROUTER_TRANSLATION_MODEL"]],
  ["omniroute", ["OMNIROUTE_API_KEY","OMNIROUTE_MODEL","OMNIROUTE_URL"]],
  ["compatible", ["OVERLAYTRANS_LLM_KEY","OVERLAYTRANS_LLM_MODEL","OVERLAYTRANS_LLM_URL"]]
]);

export function openProfile(home = homedir()) {
  const file = join(home,".config","overlaytrans","live.enc");
  const keyFile = join(home,".local","share","overlaytrans","live.key");
  for (const path of [file,keyFile]) mkdirSync(dirname(path), {recursive:true,mode:0o700});
  if (!existsSync(keyFile) && !existsSync(file))
    writeFileSync(keyFile,randomBytes(32),{flag:"wx",mode:0o600});
  const key = readFileSync(keyFile);
  let state = {providers:{}};
  if (existsSync(file)) {
    const bytes = readFileSync(file);
    if (bytes[0] !== 1) throw Error("Unsupported profile");
    const dec = createDecipheriv("aes-256-gcm",key,bytes.subarray(1,13));
    dec.setAuthTag(bytes.subarray(13,29));
    state = JSON.parse(Buffer.concat([dec.update(bytes.subarray(29)),dec.final()]));
  }
  function save(next) {
    const iv = randomBytes(12);
    const enc = createCipheriv("aes-256-gcm",key,iv);
    const body = Buffer.concat([enc.update(JSON.stringify(next)),enc.final()]);
    const temp = file+"."+randomBytes(8).toString("hex");
    writeFileSync(temp,Buffer.concat([Buffer.from([1]),iv,enc.getAuthTag(),body]),{mode:0o600,flag:"wx"});
    renameSync(temp,file);
    state = next;
  }
  return {
    launch:state.launch,
    environment() {
      const env = {};
      for (const [id,names] of fields) {
        const values = state.providers[id];
        if (values) names.forEach((name,i) => env[name]=values[i]);
      }
      return env;
    },
    update(id,data,launch) {
      const providers = {...state.providers};
      if (id !== "ready") {
        if (!fields.has(id) || data.length !== 3) throw Error("Invalid service");
        if (data.every(x=>!x)) delete providers[id];
        else providers[id] = data;
      }
      save({launch,providers});
    }
  };
}

// Account credentials remain inside the existing OAuth module. The child
// receives a short-lived, loopback-only bridge capability, never OAuth tokens.
export function planController(loadPlan, persist) {
  let state = "idle", task, release, approveReview;
  function begin(mode, preference) {
    if (state === "pending" || release) throw Error("Account busy");
    state = "pending";
    const started = Promise.withResolvers();
    task = (async () => {
      const {runPlan} = await loadPlan();
      await runPlan(["live","managed"], {
        mode, preference,
        ready({port,secret,model,allowed,approved,approve}) {
          if (!allowed.includes(model)) throw Error("Unavailable model");
          persist(true);
          approveReview = approve;
          state = [approved ? "ready" : "registered",port,secret,model,allowed.join(",")].join("\n");
          started.resolve(true);
          return new Promise(resolve=>{release=resolve;});
        }
      });
    })().catch(()=>{
      state = "failed";
      started.resolve(false);
    });
    return started.promise;
  }
  async function close() {
    if (release) { release(); release = approveReview = undefined; await task; }
  }
  function command(action) {
    if (action === "status") return state;
    if (state === "pending") throw Error("Account busy");
    if (action === "approve" && state.startsWith("registered\n")) {
      approveReview();
      state = state.replace(/^registered/, "ready");
    } else if (action === "logout") {
      state = "pending";
      void (async()=>{
        await close();
        persist(false);
        const {runPlan} = await loadPlan();
        await runPlan(["logout"]);
        state = "idle";
      })().catch(()=>{state="failed";});
    } else if (action === "connect" || action === "replace") {
      void begin(action);
    } else throw Error("Unknown account action");
    return state;
  }
  return {begin,command,close};
}

export async function run([exe,plan,dir,mode,selected,history,glossary], home) {
  const store = openProfile(home);
  const previous = mode === "resume" && store.launch;
  let model = selected || previous?.model || resolve(dir,"ggml-large-v3-turbo-q5_0.bin");
  if (!selected && !previous && !existsSync(model) && existsSync(dir)) {
    const fallback = readdirSync(dir).find(name=>/^ggml-.*\.bin$/i.test(name) && !/silero|vad/i.test(name));
    if (fallback) model = resolve(dir,fallback);
  }
  if (!existsSync(model)) throw Error("model");
  const launch = {model,chat:mode === "chat" || mode === "review" || !!previous?.chat,
    history:history || previous?.history || "60",glossary:glossary || previous?.glossary || ""};
  const account = planController(()=>import(pathToFileURL(resolve(plan)).href),chat=>{
    const next = {...launch,chat};
    store.update("ready",[],next);
    launch.chat = chat;
  });
  if (launch.chat) {
    const ok = await account.begin(previous?.chat ? "restore" : "cli",mode === "review" ? "GPT-6-Luna" : "");
    if (!ok && !previous?.chat) throw Error("ChatGPT connection failed");
  }
  const secret = randomBytes(32).toString("hex");
  const server = createServer(async (req,res) => {
    if (req.method !== "POST" || req.url !== "/profile" || req.headers.authorization !== "Bearer "+secret)
      return res.writeHead(403).end();
    try {
      let body = "";
      for await (const bytes of req) {
        body += bytes.toString("ascii");
        if (body.length > 3200) throw Error();
      }
      const [id,...values] = body.split("\n");
      if (id === "chatgpt") return res.end(account.command(values[0]));
      store.update(id,values,launch);
      res.end("OK");
    } catch { res.writeHead(400).end(); }
  });
  server.listen(0,"127.0.0.1");
  await once(server,"listening");
  try {
    // CPU recognition of the recommended model is slower than real time. The server
    // returns to the CPU by itself when this device does not exist.
    const env = {OVERLAYTRANS_WHISPER_GPU:"0",...process.env,OVERLAYTRANS_PROFILE_SECRET:secret,
      OVERLAYTRANS_PROFILE_PORT:String(server.address().port),OVERLAYTRANS_HISTORY_MS:String(Number(launch.history)*1000),
      OVERLAYTRANS_GLOSSARY:launch.glossary,OVERLAYTRANS_PLAN_RESUME:previous?.chat ? "1" : "0",
      OVERLAYTRANS_PLAN_PREFERENCE:mode === "review" ? "GPT-6-Luna" : ""};
    // A shared machine may have developer credentials in the parent environment.
    // Only use this user's explicitly saved providers in the managed launcher.
    for (const names of fields.values()) for (const name of names) delete env[name];
    Object.assign(env,store.environment());
    for (const key of ["SECRET","PORT","MODEL","MODELS"]) delete env["OVERLAYTRANS_PLAN_"+key];
    env.OVERLAYTRANS_REVIEW_PRESET = mode === "review" ? randomBytes(16).toString("hex") : "";
    const args = ["live",model,"0"];
    const child = spawn(exe,args,{env,stdio:"inherit"});
    const [code] = await once(child,"exit");
    return code ?? 1;
  } finally { server.close(); server.closeAllConnections(); await account.close(); }
}

if (process.argv[1] && import.meta.url === pathToFileURL(realpathSync(process.argv[1])).href)
  run(process.argv.slice(2)).then(code=>process.exitCode=code).catch(error=>{
    console.error(error.message === "model" ? "Whisper model missing. Run Start-Live.ps1 -Configure." :
      "Cannot open the live profile or launch server. Check your user files and installation.");
    process.exitCode=1;
  });
