import { test } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { once } from "node:events";
import { createInterface } from "node:readline";
import { checkLive, closeLive, fetchSubtitle, openLive, sendLiveAudio, warningText } from "../../../src/overlaytrans/network/extension/SubtitleClient.mjs";

const token = "a".repeat(32);
const cue = { version: 1, source: "original", translation: "번역", duration_ms: 3000 };

test("fetches only the loopback endpoint with bearer authorization", async () => {
  const result = await fetchSubtitle(8765, token, async (url, options) => {
    assert.equal(url, "http://127.0.0.1:8765/v1/subtitle");
    assert.equal(options.headers.Authorization, `Bearer ${token}`);
    assert.equal(options.redirect, "error");
    assert.equal(options.cache, "no-store");
    assert.ok(options.signal);
    return new Response(JSON.stringify(cue));
  });
  assert.deepEqual(result, { source: cue.source, translation: cue.translation, duration_ms: 3000 });
});

test("rejects invalid connection parameters without a request", async () => {
  const request = () => { throw new Error("Unexpected request"); };
  for (const port of [0, 65536, 1.5, "8765", NaN]) {
    await assert.rejects(fetchSubtitle(port, token, request), /포트/);
  }
  for (const value of ["", "x".repeat(32), null]) {
    await assert.rejects(fetchSubtitle(8765, value, request), /토큰/);
  }
});

test("reports authentication and connection failures", async () => {
  await assert.rejects(fetchSubtitle(8765, token, async () => new Response("", { status: 401 })), /토큰/);
  await assert.rejects(fetchSubtitle(8765, token, async () => { throw new TypeError(); }), /연결/);
  await assert.rejects(fetchSubtitle(8765, token, async () => new Response("", { status: 500 })), /가져오지/);
});

test("rejects malformed, incompatible and oversized responses", async () => {
  for (const body of ["bad json", "x".repeat(131073), JSON.stringify({ ...cue, version: 2 }),
    JSON.stringify({ ...cue, source: " " }), JSON.stringify({ ...cue, translation: "x".repeat(8193) }),
    JSON.stringify({ ...cue, duration_ms: 0 }), JSON.stringify({ ...cue, duration_ms: 30001 }), "null"]) {
    await assert.rejects(fetchSubtitle(8765, token, async () => new Response(body)), /응답/);
  }
});

test("reads a cue from the native authenticated server", {
  skip: !process.env.OVERLAYTRANS_SERVER_HELPER,
}, async () => {
  const child = spawn(process.env.OVERLAYTRANS_SERVER_HELPER, [], { windowsHide: true });
  const lines = createInterface({ input: child.stdout });
  try {
    const [line] = await once(lines, "line", { signal: AbortSignal.timeout(10000) });
    const match = /^port=(\d+) token=([a-f0-9]{32})$/.exec(line);
    assert.ok(match);
    const result = await fetchSubtitle(Number(match[1]), match[2]);
    assert.equal(result.source, 'quote: "\\\n\t\x01');
    assert.equal(result.translation, "translation");
    assert.equal(result.duration_ms, 3000);
  } finally {
    lines.close();
    if (child.exitCode === null) {
      child.kill();
      await once(child, "exit", { signal: AbortSignal.timeout(5000) });
    }
  }
});

test("streams PCM frames using the pairing token and the server session", async () => {
  const session = "b".repeat(32);
  const pcm = new Uint8Array(3200).buffer;
  await checkLive(8765, token, async (url, options) => {
    assert.equal(url, "http://127.0.0.1:8765/v1/live");
    assert.equal(options.headers.Authorization, `Bearer ${token}`);
    return new Response(null, { status: 204 });
  });
  assert.equal(await openLive(8765, token, async (url, options) => {
    assert.match(url, /\/v1\/live\/start$/);
    assert.equal(options.method, "POST");
    return new Response(session);
  }), session);
  const controller = new AbortController();
  const result = await sendLiveAudio(8765, token, session, pcm, controller.signal, async (url, options) => {
    assert.match(url, /\/v1\/live$/);
    assert.equal(options.method, "POST");
    assert.equal(options.headers["Content-Type"], "application/octet-stream");
    assert.equal(options.headers["X-Overlay-Session"], session);
    assert.equal(options.body, pcm);
    return new Response(null, { status: 204 });
  });
  assert.equal(result, null);
  await closeLive(8765, token, session, async (url, options) => {
    assert.match(url, /\/v1\/live$/);
    assert.equal(options.method, "DELETE");
    assert.equal(options.headers["X-Overlay-Session"], session);
    return new Response(null, { status: 204 });
  });
});

test("explains why external review failed", () => {
  const warning = reason => warningText("llm_failed segment=2 range_ms=100-900 reason=" + reason);
  assert.match(warning("usage_limit"), /사용 한도 초과.*\(100~900ms\)/);
  assert.match(warning("consent"), /동의 필요/);
  for (const unknown of ["future", "constructor"])
    assert.equal(warning(unknown), "외부 LLM 번역 실패 (100~900ms)");
  assert.match(warningText("expired segment=3 range_ms=0-100 reason=slow_stt"), /방송보다 느림.*\(0~100ms\)/);
  assert.equal(warningText("expired segment=3 range_ms=0-100"), "자막 지연 또는 누락 (0~100ms)");
  assert.equal(warningText("deepl_failed segment=1 range_ms=0-100"), "DeepL 번역 실패 (0~100ms)");
});

test("validates live event identity, timing and overload warnings", async () => {
  const session = "b".repeat(32);
  const event = { ...cue, session_id: session, segment_id: 1, revision: 2,
    status: "final", start_ms: 100, end_ms: 200, expires_in_ms: 4000 };
  let warning;
  const send = data => sendLiveAudio(8765, token, session, new ArrayBuffer(3200),
    new AbortController().signal, async (_, options) => {
      assert.equal(options.headers["X-Overlay-Events"], "1");
      return new Response(JSON.stringify(data), { headers: { "X-Overlay-Warning": "overload" } });
    }, message => { warning = message; });
  assert.equal((await send(event)).segment_id, 1);
  assert.equal(warning, "overload");
  for (const invalid of [{ session_id: token }, { revision: 0 }, { expires_in_ms: 0 },
    { end_ms: 10 }, { status: "unknown" }]) {
    await assert.rejects(send({ ...event, ...invalid }), /응답/);
  }
});

test("retries a failed connection once with the same negotiated sequence", async () => {
  const attempts = [];
  const send = async (_, options) => {
    attempts.push(options.headers["X-Overlay-Sequence"]);
    if (attempts.length === 1) throw new TypeError();
    return new Response(null, { status: 204 });
  };
  await sendLiveAudio(8765, token, "b".repeat(32), new ArrayBuffer(3200),
    new AbortController().signal, send, undefined, 17);
  assert.deepEqual(attempts, ["17", "17"]);
});
