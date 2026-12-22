export async function fetchSubtitle(port, token, request = fetch) {
  if (!Number.isInteger(port) || port < 1 || port > 65535) {
    throw new Error("포트는 1부터 65535까지 입력하세요.");
  }
  if (typeof token !== "string" || !/^[0-9a-f]{32}$/.test(token)) {
    throw new Error("앱이 표시한 연결 토큰을 입력하세요.");
  }
  let response;
  try {
    response = await request(`http://127.0.0.1:${port}/v1/subtitle`, {
      headers: { Authorization: `Bearer ${token}` },
      cache: "no-store",
      redirect: "error",
      signal: AbortSignal.timeout(5000),
    });
  } catch {
    throw new Error("앱에 연결할 수 없습니다. 앱 실행과 포트를 확인하세요.");
  }
  if (response.status === 401) throw new Error("연결 토큰을 확인하세요.");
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
    return { source: cue.source, translation: cue.translation, duration_ms: cue.duration_ms };
  } catch {
    throw new Error("앱의 자막 응답이 올바르지 않습니다.");
  }
}
