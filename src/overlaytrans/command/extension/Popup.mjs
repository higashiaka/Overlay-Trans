import { configureProvider, accountAction } from "./client.mjs";
import { parseCode } from "./pairing.mjs";
const $ = id => document.getElementById(id);
const keys = ["align","early","planModel","limit","pause","interim","rms","adaptive","dynamic","history","window","turns","chats",
  "budget","automatic","glossary","stream","timeout","log","model","device","from","to","translator","service","mode","chat","source","size","bottom","opacity","diagnostics"];
const { prefs = {}, sites = {}, auto } = await chrome.storage.local.get(["prefs","sites","auto"]);
// A local launcher may supply a one-time, explicitly selected review preset.
let { appliedReview } = await chrome.storage.local.get("appliedReview");
const [tab] = await chrome.tabs.query({active:true,currentWindow:true});
const origin = /^https?:/.test(tab?.url) ? new URL(tab.url).origin : "";
$("origin").textContent = origin;
$("siteMode").value = sites[origin] || "video";
$("auto").checked = auto !== false;
let autoPreference = auto;
$("auto").onchange = () => { autoPreference = $("auto").checked; };
for (const key of keys) if (key in prefs)
  $(key)[$(key).type === "checkbox" ? "checked" : "value"] = prefs[key];

if (!$("mode").value) $("mode").value = "hybrid";
let link, busy = false;
async function send(type, data = {}) {
  const reply = await chrome.runtime.sendMessage({type,...data});
  if (!reply?.ok) throw new Error(reply?.error || "확장 프로그램을 다시 열어 주세요.");
  return reply;
}
function update() {
  const provider = $("translator").value;
  const fixed = link && !link.providers.length;
  const cloud = !fixed && ["hybrid","llm"].includes(provider);
  for (const id of ["translator","from","to"]) $(id).disabled = !!fixed;
  for (const id of ["service","chat"]) $(id).parentElement.hidden = !cloud;
  const unavailable = !link?.align ? "지원하는 서버에 연결하세요." :
    $("from").value !== "ja" ? "일본어를 선택하세요." :
    provider === "hybrid" && $("mode").value === "quality" ? "초안 표시 후 보정에서 사용할 수 있습니다." : "";
  $("align").disabled = !!unavailable;
  const aligned = !unavailable && $("align").checked;
  $("early").disabled = !aligned || !["deepl","hybrid"].includes(provider);
  $("interim").disabled = aligned;
  $("alignInfo").textContent = unavailable || (aligned ?
    "1초 간격 · 최대 10초 · 동적 문맥 권장. 두 번 일치한 앞부분부터 표시합니다." :
    "일본어 인식 전용 실험 기능입니다. 추가 GPU 연산이 필요합니다.");
  $("planModel").disabled = !cloud || $("service").value !== "chatgpt" || !link?.plans?.length;
  $("plan").textContent = !cloud ? "LLM을 사용하는 번역 방식에서 설정할 수 있습니다." :
    link?.services.includes("chatgpt") ? (link.plans?.length ? "ChatGPT 연결됨 · 계정에서 제공한 모델만 표시합니다." :
      "ChatGPT 연결됨 · 모델 변경은 서버를 다시 시작하세요.") :
    "외부 API · ChatGPT 연결에서 로그인하세요.";
  for (const id of ["automatic","history","turns","window","chats","stream","timeout","budget"]) $(id).disabled = !cloud;
  $("to").disabled = !!fixed || provider === "stt";
  $("source").parentElement.hidden = provider === "stt";
  $("mode").parentElement.hidden = !fixed && provider !== "hybrid";
  $("hint").textContent = fixed ? "서버에 지정된 번역기와 언어를 사용합니다." :
    link && !link.providers.includes(provider) ? "사용할 수 없는 번역기입니다. 서버의 API 키 또는 모델을 확인하세요." :
    provider === "stt" ? "로컬 음성 인식으로 원문만 표시합니다. 번역하려면 외부 API 또는 ChatGPT를 연결하세요." :
    cloud && $("service").value === "chatgpt" ? "ChatGPT 구독 사용 중 · 사용량은 ChatGPT 설정에서 관리하세요." :
    "로컬에서 음성을 인식하고 텍스트를 외부로 전송합니다.";
}
function connected(info) {
  const linkBefore = link;
  link = info;
  $("api").hidden = !info.profile;
  if (!linkBefore && ["pending","failed","registered","ready"].includes(info.account))
    $("apiService").value = "chatgpt";
  $("auto").checked = !!info.auto;
  autoPreference = info.auto;
  apiState();
  $("planModel").replaceChildren(new Option("서버에서 선택한 모델",""));
  for (const slug of info.plans ?? []) $("planModel").add(new Option(slug, slug));
  if (info.plans?.includes(prefs.planModel)) $("planModel").value = prefs.planModel;
  for (const option of $("model").options) {
    option.disabled = !!info.models?.length && !info.models.includes(option.value);
    option.title = option.disabled ? "서버 모델 폴더에 파일이 없습니다." : "";
  }
  if ($("model").selectedOptions[0]?.disabled) $("model").value = "0";
  $("state").textContent = "v" + chrome.runtime.getManifest().version + " · " + info.port;
  $("connection").open = false;
  $("disable").hidden = !info.auto;
  if (info.review && info.review !== appliedReview &&
      info.providers.includes("hybrid") && info.services.includes("chatgpt")) {
    Object.assign(prefs, {from:"ja",to:"Korean",translator:"hybrid",service:"chatgpt",mode:"hybrid",chat:true});
    for (const id of ["from","to","translator","service","mode"]) $(id).value = prefs[id];
    $("chat").checked = true;
    prefs.planModel = $("planModel").value = "";
    prefs.model = $("model").value = "0";
    appliedReview = info.review;
    void chrome.storage.local.set({prefs,appliedReview});
  }
  for (const [id, names] of [["translator",info.providers],["service",info.services]]) {
    for (const option of $(id).options) option.disabled = !names.includes(option.value) &&
      !(id === "service" && option.value === "chatgpt" && info.profile);
    if (id === "translator" && names.includes("stt") &&
        (prefs[id] && !names.includes(prefs[id])))
      $(id).value = "stt";
    else if (names.includes(prefs[id])) $(id).value = prefs[id];
    else if (names.length && names[0] !== "none") $(id).value = names[0];
  }
  if (prefs.service && !info.services.includes(prefs.service) &&
      ["llm","hybrid"].includes(prefs.translator) && info.providers.includes("stt"))
    $("translator").value = "stt";
  update();
}
async function save() {
  for (const key of keys) {
    const field = $(key);
    if (!field.reportValidity()) throw new Error("입력 범위를 확인하세요.");
    prefs[key] = field.type === "checkbox" ? field.checked : field.type === "number" ? +field.value : field.value;
  }
  if (origin) sites[origin] = $("siteMode").value;
  await chrome.storage.local.set({prefs, sites});
}
function action(id, fn) {
  $(id).onclick = async () => {
    if (busy) return;
    busy = true;
    $("feedback").textContent = "";
    try { await fn(); } catch (error) { $("feedback").textContent = error.message; }
    finally { busy = false; void refresh(); }
  };
}
for (const item of $("service").options)
  if (item.value !== "chatgpt") $("apiService").add(new Option(item.text,item.value));

function apiState() {
  const id = $("apiService").value;
  const custom = ["compatible","omniroute"].includes(id);
  const configured = id === "deepl" ? link?.providers.includes(id) : link?.services.includes(id);
  const plan = id === "chatgpt";
  const waiting = link?.account === "pending";
  $("apiReplace").hidden = !plan || waiting || !!configured;
  $("apiKey").parentElement.hidden = plan;
  $("apiNotice").hidden = plan;
  $("apiSave").hidden = plan && (waiting || configured);
  $("apiSave").disabled = waiting || (plan && !!configured);
  $("apiSave").textContent = plan ? "다시 연결" : "저장";
  $("apiRemove").hidden = plan && !configured && link?.account !== "failed";
  $("apiRemove").textContent = plan ? "로그아웃" : "삭제";
  $("apiRemove").disabled = waiting || (!configured && !(plan && link?.account === "failed"));
  if (plan) {
    $("apiModel").parentElement.hidden = $("apiUrl").parentElement.hidden = true;
    $("apiInfo").textContent = !link?.account ? "최신 서버를 실행해야 ChatGPT를 연결할 수 있습니다." : waiting ? "계정 연결 처리 중 · 브라우저에서 승인을 마친 후 다시 열어 주세요." :
      configured ? "ChatGPT 연결됨 · LLM과 문맥에서 계정 모델을 선택하세요." :
      link?.account === "failed" ? "계정 처리 실패 · 로그인이나 연결 해제를 다시 시도하세요." :
      "API 키 없이 Overlay-Trans 에이전트를 등록하거나 기존 계정을 연결합니다. 번역 시 구독 사용량이 차감됩니다.";
    return;
  }
  $("apiModel").parentElement.hidden = id === "deepl";
  $("apiModel").placeholder = custom || id === "claude" ? "필수 모델 ID" : "비우면 기본 모델";
  $("apiUrl").parentElement.hidden = !custom;
  $("apiInfo").textContent = (configured ? "설정됨 · 저장하면 기존 값을 교체합니다." : "미설정") +
    (custom ? " HTTPS 또는 로컬 주소만 지원합니다. 로컬 서버는 키를 생략할 수 있습니다." : "");
}
$("apiService").onchange = () => {
  $("apiKey").value = $("apiModel").value = $("apiResult").textContent = "";
  $("apiUrl").value = $("apiService").value === "omniroute" ? "http://localhost:20128/v1" : "";
  apiState();
  if ($("apiService").value === "chatgpt" && !link?.services.includes("chatgpt") && link?.account !== "pending")
    $("apiSave").click();
};
for (const button of ["apiSave","apiRemove","apiReplace"]) action(button, async () => {
  const remove = button === "apiRemove";
  const id = $("apiService").value;
  $("apiResult").textContent = "";
  if (id === "chatgpt") {
    const replace = button === "apiReplace";
    if (remove && !confirm("ChatGPT 연결을 해제하고 로그인 토큰을 폐기할까요?")) return;
    if (replace && !confirm("새 계정으로 이전 등록을 교체할까요?")) return;
    const {link:current} = await chrome.storage.session.get("link");
    if (!current || current.port !== link?.port) throw new Error("서버 연결을 확인하세요.");
    await accountAction(current,remove ? "logout" : replace ? "replace" : "connect");
    link.account = "pending";
    apiState();
    return;
  }
  if (remove && !confirm("이 사용자의 선택한 서비스 설정을 삭제할까요?")) return;
  const values = remove ? ["","",""] : ["apiKey","apiModel","apiUrl"].map(k=>$(k).value.trim());
  if (!remove && !values.some(Boolean)) throw new Error("API 키 또는 로컬 연결 정보를 입력하세요.");
  const {link: current} = await chrome.storage.session.get("link");
  if (!current || current.port !== link?.port) throw new Error("서버 연결을 확인하세요.");
  await configureProvider(current,id,values);
  $("apiKey").value = "";
  const info = await send("discover");
  if (!info.connected) throw new Error("서버 연결을 확인하세요.");
  connected(info);
  if (remove && prefs.service === id && ["llm","hybrid"].includes(prefs.translator)) {
    $("translator").value = "stt";
    update();
  }
  if (!remove) {
    if (id !== "deepl") $("service").value = id;
    $("translator").value = prefs.translator === "hybrid" && info.providers.includes("hybrid")
      ? "hybrid" : id === "deepl" ? "deepl" : "llm";
    update();
  }
  prefs.translator = $("translator").value;
  prefs.service = $("service").value;
  await chrome.storage.local.set({prefs});
  $("apiResult").textContent = remove ? "삭제했습니다." : "저장했습니다. 실제 인증은 번역 요청 시 확인됩니다.";
});
$("translator").onchange = update;
$("service").onchange = () => {
  update();
  if ($("service").value === "chatgpt" && link?.profile && !link.services.includes("chatgpt")) {
    $("api").open = true;
    $("apiService").value = "chatgpt";
    $("apiService").onchange();
  }
};
for (const id of ["align","from","mode"]) $(id).onchange = update;
action("pair", async () => {
  connected(await send("pair", {...parseCode($("code").value), auto:autoPreference}));
  $("code").value = "";
});
action("disable", async () => {
  const {link: cached} = await chrome.storage.session.get("link");
  connected(await send("pair", {...cached,auto:false}));
  $("auto").checked = false;
  autoPreference = false;
});
action("save", async () => { await save(); $("feedback").textContent = "설정을 저장했습니다."; });
action("forget", async () => {
  delete sites[origin];
  await chrome.storage.local.set({sites});
  $("siteMode").value = "video";
});
for (const id of ["start","viewer"]) action(id, async () => {
  if (!link && $("code").value) {
    connected(await send("pair", {...parseCode($("code").value), auto:autoPreference}));
    $("code").value = "";
  }
  if (!link) throw new Error("먼저 앱 연결 코드를 입력하세요.");
  await save();
  const options = {...prefs, viewer:id === "viewer", siteMode:$("siteMode").value};
  if (!link.providers.length) options.translator = "";
  if (!["llm","hybrid"].includes(options.translator)) options.chat = false;
  options.align = !$("align").disabled && options.align;
  options.early = options.align && !$("early").disabled && options.early;
  if (options.translator === "deepl") options.mode = options.align ? "hybrid" : "quality";
  if (["llm","stt"].includes(options.translator)) options.mode = "hybrid";
  if (["hybrid","llm"].includes(options.translator) && options.service === "chatgpt" && link.account === "registered") {
    if (!confirm("ChatGPT 구독으로 자동 번역을 시작할까요? 인식 원문, 초안, 최근 대화와 용어집을 OpenAI에 전송합니다. 방송 정보와 채팅은 선택 시 포함합니다. 구독 사용량이 차감되며 다음 실행에도 이 계정의 동의를 유지합니다. 로그아웃하면 해제됩니다.")) return;
    const {link:current} = await chrome.storage.session.get("link");
    if (current?.port !== link.port) throw new Error("서버 연결을 확인하세요.");
    await accountAction(current,"approve");
    link.account = "ready";
  }
  $("feedback").textContent = "방송 연결 중…";
  await send("live.start", {options});
  $("feedback").textContent = "";
});
action("stop", () => send("live.stop"));
action("show", () => send("show", parseCode($("code").value)));
action("hide", () => send("hide"));
async function refresh() {
  if (busy) return;
  const status = await send("live.status").catch(() => ({}));
  $("stop").hidden = !status.running;
  $("viewer").hidden = $("start").hidden = !!status.running;
  $("stats").textContent = status.error || (status.running ? "자막 " + (status.count || 0) + "건 · " + (status.latency ?? "–") + " ms" : "");
  const m = status.metrics, chat = status.collection;
  $("metrics").textContent = m ? [m.device,
    "평균(ms) STT " + Math.round(m.stt_ms.mean) + " · DeepL " + Math.round(m.deepl_ms.mean) + " · LLM " + Math.round(m.llm_ms.mean),
    "초안 " + Math.round(m.draft_from_end_ms.mean) + " · 최종 " + Math.round(m.from_end_ms.mean) +
    " · 만료 " + m.expired + " · 누락 " + m.dropped,
    "대기 " + [m.audio_queue,m.translation_queue,m.llm_queue].join("/") + " · 보정 " + (m.llm_ms.count ? Math.round(m.refine_rate*100)+"%" : "–")].join(" · ") : "세션을 시작하면 표시됩니다.";
  $("chatInfo").textContent = status.chatError || (!status.chat ? "채팅 수집 꺼짐" :
    "채팅 켜짐 · " + (chat?.reason || (chat?.root ? "창 감지" : "창 찾는 중")) +
    " · 최근 10초 " + (chat?.recent || 0) + " · 서버 수신 " + (m?.chat_received || 0) +
    " · 최근 요청에 선택 " + (m?.chat_selected || 0) + " · 마지막 " +
    (chat?.last ? new Date(chat.last).toLocaleTimeString() : "수신 없음"));
  if (link && !status.reconnecting && status.running && link.account !== "pending") return;
  if (link && !status.reconnecting) {
    const {link: cached} = await chrome.storage.session.get("link");
    if (cached && cached.port === link.port) {
      const {checkLive} = await import("./client.mjs");
      const checked = await checkLive(cached.port,cached.token).catch(()=>null);
      if (checked) {
        if (checked.account !== link.account) {
          connected({...checked,port:cached.port,auto:link.auto});
          if (["registered","ready"].includes(checked.account)) {
            $("service").value = "chatgpt";
            $("translator").value = checked.providers.includes("hybrid") ? "hybrid" : "llm";
            update();
          }
        }
        return;
      }
    }
  }
  const info = await send("discover").catch(() => null);
  if (busy) return;
  if (info?.connected) {
    if (info.port !== link?.port) connected(info);
  } else {
    link = null;
    $("api").hidden = true;
    $("apiKey").value = "";
    $("state").textContent = "연결 대기";
    $("connection").open = true;
  }
}
update();
if (auto && origin) {
  busy = true;
  try { await send("live.resume"); }
  catch (error) { $("feedback").textContent = error.message; }
  finally { busy = false; }
}
void refresh();
setInterval(refresh, 2500);
