import { test } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { once } from "node:events";
import { createInterface } from "node:readline";
import { fetchSubtitle } from "../../../src/overlaytrans/network/extension/SubtitleClient.mjs";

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
    const wrongToken = (match[2][0] === "0" ? "1" : "0") + match[2].slice(1);
    await assert.rejects(fetchSubtitle(Number(match[1]), wrongToken), /토큰/);
    child.kill();
    await once(child, "exit", { signal: AbortSignal.timeout(5000) });
    await assert.rejects(fetchSubtitle(Number(match[1]), match[2]), /연결/);
  } finally {
    lines.close();
    if (child.exitCode === null && child.signalCode === null) {
      child.kill();
      await once(child, "exit", { signal: AbortSignal.timeout(5000) });
    }
  }
});
