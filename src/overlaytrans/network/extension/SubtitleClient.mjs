function connection(port, token, path, signal) {
  if (!Number.isInteger(port) || port < 1 || port > 65535) {
    throw new Error("포트는 1부터 65535까지 입력하세요.");
  }
  if (typeof token !== "string" || !/^[0-9a-f]{32}$/.test(token)) {
    throw new Error("앱이 표시한 연결 토큰을 입력하세요.");
  }
  return {
    url: `http://127.0.0.1:${port}/v1/${path}`,
    options: {
      headers: { Authorization: `Bearer ${token}` },
      cache: "no-store",
      redirect: "error",
      signal,
    },
  };
}

async function connect(request, url, options) {
  let response;
  try {
    response = await request(url, options);
  } catch {
    throw new Error("앱에 연결할 수 없습니다. 앱 실행과 포트를 확인하세요.");
  }
  if (response.status === 401) throw new Error("연결 토큰을 확인하세요.");
  return response;
}

async function readCue(response, sessionId) {
  if (!response.ok) throw new Error("앱에서 자막을 가져오지 못했습니다.");
  try {
    const body = await response.text();
    if (body.length > 131072) throw new Error();
    const cue = JSON.parse(body);
    if (cue.version !== 1 || !Number.isInteger(cue.duration_ms) ||
        cue.duration_ms < 1 || cue.duration_ms > 30000 ||
        ![cue.source, cue.translation].every(text =>
          typeof text === "string" && text.trim().length > 0 && text.length <= 8192)) {
      throw new Error();
    }
    const result = { source: cue.source, translation: cue.translation, duration_ms: cue.duration_ms };
    if (!sessionId || cue.session_id === undefined) return result;
    const { segment_id, revision, status, start_ms, end_ms, expires_in_ms } = cue;
    if (cue.session_id !== sessionId || !["partial", "final"].includes(status) ||
        ![segment_id, revision, start_ms, end_ms, expires_in_ms].every(Number.isSafeInteger) ||
        segment_id < 1 || revision < 1 || start_ms < 0 || end_ms <= start_ms ||
        end_ms - start_ms > cue.duration_ms || expires_in_ms < 1 || expires_in_ms > 8000) {
      throw new Error();
    }
    return { ...result, segment_id, revision, status, start_ms, end_ms, expires_in_ms,
      engine: ["llm", "deepl", "original"].includes(cue.engine) ? cue.engine : "default",
      latency_ms: Number.isSafeInteger(cue.latency_ms) ? cue.latency_ms : undefined };
  } catch {
    throw new Error("앱의 자막 응답이 올바르지 않습니다.");
  }
}

export async function fetchSubtitle(port, token, request = fetch) {
  const { url, options } = connection(port, token, "subtitle", AbortSignal.timeout(5000));
  return readCue(await connect(request, url, options));
}

export async function checkLive(port, token, request = fetch) {
  const { url, options } = connection(port, token, "live", AbortSignal.timeout(5000));
  const response = await connect(request, url, options);
  if (response.status !== 204) throw new Error("앱을 실시간 자막 모드로 실행하세요.");
  const list = name => (response.headers.get(name) ?? "").split(",").filter(Boolean);
  return { providers: list("X-Overlay-Providers"), services: list("X-Overlay-Services"),
    align: response.headers.get("X-OT-Align") === "1",
    plans: list("X-OT-Plans"), models: list("X-OT-Models"),
    ...(response.headers.get("X-OT-Account") ? {account:response.headers.get("X-OT-Account")} : {}),
    ...(response.headers.get("X-OT-Review") ? {review:response.headers.get("X-OT-Review")} : {}),
    ...(response.headers.get("X-OT-Profile") === "1" ? {profile:true} : {}),
    native: response.headers.get("X-Overlay-Pair") === "1" };
}

export async function openLive(port, token, request = fetch, mode = "hybrid", capabilities = {}, selection = {}) {
  const { url, options } = connection(port, token, "live/start", AbortSignal.timeout(30000));
  options.headers["X-Overlay-Mode"] = mode;
  for (const key of ["align","early","limit","pause","interim","rms","adaptive","dynamic","history","window",
                     "turns","chats","budget","automatic","glossary","stream","timeout","log","model","device"]) {
    if (selection[key] !== undefined)
      options.headers["X-OT-" + key] = String(Number(selection[key]));
  }
  if (["hybrid","llm"].includes(selection.translator) && selection.service === "chatgpt" && selection.planModel)
    options.headers["X-OT-Plan"] = selection.planModel;
  if (selection.translator) {
    options.headers["X-Overlay-Translator"] = selection.translator;
    options.headers["X-Overlay-Source"] = selection.from;
    options.headers["X-Overlay-Target"] = selection.to;
    if (["llm", "hybrid"].includes(selection.translator))
      options.headers["X-Overlay-Service"] = selection.service;
  }
  const response = await connect(request, url, { ...options, method: "POST" });
  capabilities.sequence = response.headers.get("X-Overlay-Sequence") === "1";
  capabilities.context = response.headers.get("X-Overlay-Context") === "1";
  if (response.status === 422) throw new Error("선택한 번역기, 언어, 서버 API 키와 모델 설정을 확인하세요.");
  if (response.status === 409) throw Object.assign(new Error("기존 세션 또는 계정 연결을 처리 중입니다."),{status:409});
  const sessionId = response.ok ? await response.text() : "";
  if (!/^[0-9a-f]{32}$/.test(sessionId)) throw new Error("서버에서 오디오 연결을 시작하지 못했습니다.");
  return sessionId;
}

export async function closeLive(port, token, sessionId, request = fetch) {
  const { url, options } = connection(port, token, "live", AbortSignal.timeout(2000));
  options.headers["X-Overlay-Session"] = sessionId;
  await request(url, { ...options, method: "DELETE" });
}

export async function sendLiveAudio(port, token, sessionId, audio, signal, request = fetch, onWarning = () => {}, sequence) {
  const { url, options } = connection(port, token, "live",
    AbortSignal.any([signal, AbortSignal.timeout(2000)]));
  options.method = "POST";
  options.headers["Content-Type"] = "application/octet-stream";
  options.headers["X-Overlay-Session"] = sessionId;
  options.headers["X-Overlay-Events"] = "1";
  options.body = audio;
  if (sequence !== undefined) options.headers["X-Overlay-Sequence"] = String(sequence);
  const send = async (endpoint, init) => {
    try {
      return await request(endpoint, init);
    } catch (error) {
      if (sequence === undefined || signal.aborted || !(error instanceof TypeError)) throw error;
      await new Promise(resolve => setTimeout(resolve, 100));
      return request(endpoint, init);
    }
  };
  const response = await connect(send, url, options);
  const warning = response.headers.get("X-Overlay-Warning");
  if (warning) onWarning(warning);
  if (response.status === 204) return null;
  if (response.status === 409) throw new Error("서버의 오디오 연결이 종료되었습니다.");
  return readCue(response, sessionId);
}

const llmFailures = {
  usage_limit: "사용 한도 초과 · 잠시 요청을 멈춥니다. 서비스의 사용량을 확인하세요",
  rate_limit: "요청이 너무 잦음 · 잠시 후 다시 시도합니다",
  auth: "인증 만료 또는 거부 · 다시 로그인하거나 API 키를 확인하세요",
  consent: "번역 전송 동의 필요 · ChatGPT 연결에서 동의하세요",
  permission: "사용 권한 없음 · 플랜과 워크스페이스 정책을 확인하세요",
  model: "선택한 모델을 사용할 수 없음 · 다른 모델을 고르세요",
  request: "서비스가 요청 형식을 거부함 · 서버 로그를 확인하세요",
  timeout: "응답 시간 초과",
  incomplete: "응답이 중간에 끊김",
  invalid_response: "응답 형식 오류",
  refused: "서비스가 번역을 거부함",
  unavailable: "서비스 일시 장애",
  network: "네트워크 연결 실패",
  busy: "이전 요청 처리 중",
};

export function warningText(warning) {
  const range = /range_ms=(\d+)-(\d+)/.exec(warning);
  const cause = /\breason=([a-z_]+)/.exec(warning)?.[1];
  const reason = warning.startsWith("stt_failed") ? "음성 인식 실패" :
    warning.startsWith("deepl_failed") ? "DeepL 번역 실패" :
    warning.startsWith("llm_failed") ? "외부 LLM 번역 실패" +
      (Object.hasOwn(llmFailures, cause ?? "") ? ": " + llmFailures[cause] : "") :
    cause === "slow_stt" ? "음성 인식이 방송보다 느림: 장치에서 Vulkan을 선택하거나 더 작은 음성 모델을 쓰세요" : "자막 지연 또는 누락";
  return reason + (range ? ` (${range[1]}~${range[2]}ms)` : "");
}

export async function liveMetrics(session) {
  const { url, options } = connection(session.port, session.token, "live/metrics",
    AbortSignal.any([session.controller.signal, AbortSignal.timeout(1200)]));
  options.headers["X-Overlay-Session"] = session.remoteId;
  const response = await connect(fetch, url, options);
  if (response.ok) return response.json();
}

export async function sendChat(session, batch) {
  const { url, options } = connection(session.port, session.token, "live/chat",
    AbortSignal.any([session.controller.signal, AbortSignal.timeout(1500)]));
  options.headers["X-Overlay-Session"] = session.remoteId;
  options.headers["Content-Type"] = "text/plain;charset=UTF-8";
  const response = await connect(fetch, url, { ...options, method: "POST", body: batch });
  return response.ok;
}

export async function registerLink(port, token, enable) {
  const { url, options } = connection(port, token, "live/pair", AbortSignal.timeout(3000));
  const response = await connect(fetch, url, { ...options, method: "POST", body: enable ? "enable" : "disable" });
  if (!response.ok) throw new Error("자동 연결 등록에 실패했습니다. 실행 중인 서버를 확인하세요.");
}

export async function configureProvider({port,token}, service, values) {
  const {url, options} = connection(port,token,"live/provider",AbortSignal.timeout(8000));
  options.headers["X-OT-Service"] = service;
  const response = await connect(fetch,url,{...options,method:"POST",body:values.join("\n")});
  if (response.status === 409) throw new Error("자막을 중지한 뒤 변경하세요.");
  if (!response.ok) throw new Error("저장 실패 · 키, 모델과 주소를 확인하세요.");
}

export async function accountAction(link, action, request = fetch) {
  if (!link?.port) throw new Error("먼저 로컬 서버에 연결하세요.");
  const {url,options} = connection(link.port,link.token,"live/account",AbortSignal.timeout(10000));
  const response = await connect(request,url,{...options,method:"POST",body:action});
  if (response.status === 404 || response.status === 422)
    throw new Error("실행 중인 서버가 ChatGPT 계정 연결을 지원하지 않습니다. 최신 Start-Live.cmd로 실행하세요.");
  if (response.status === 409) throw new Error("자막 또는 계정 연결이 진행 중입니다. 종료한 뒤 다시 시도하세요.");
  if (!response.ok) throw new Error("ChatGPT 계정 요청을 처리할 수 없습니다. 서버의 로그인 상태를 확인하세요.");
}
