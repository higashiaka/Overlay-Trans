const { spawn, execFileSync } = require("node:child_process");
const { once } = require("node:events");
const { createInterface } = require("node:readline");
const assert = require("node:assert/strict");
const [exe, model] = process.argv.slice(2);
function discover() {
  const body = Buffer.from(JSON.stringify({type:"connect"}));
  const input = Buffer.alloc(4+body.length);
  input.writeUInt32LE(body.length);
  body.copy(input,4);
  const frame = execFileSync(exe, ["chrome-extension://" + "a".repeat(32) + "/"],
    { windowsHide:true, input, timeout:5000 });
  assert.equal(frame.readUInt32LE(), frame.length - 4);
  return JSON.parse(frame.subarray(4));
}

(async () => {
  assert.deepEqual(discover(), {});
  let previous;
  for (let i = 0; i < 2; i++) {
    const app = spawn(exe, ["live", model, "0"], { windowsHide:true, stdio:["ignore","pipe","ignore"] });
    try {
      const [line] = await once(createInterface({ input:app.stdout }), "line",
        {signal:AbortSignal.timeout(30000)});
      const link = discover();
      assert.ok(line === "port=" + link.port + " token=" + link.token);
      assert.ok(previous !== link.token);
      previous = link.token;
    } finally {
      const exited = once(app, "exit");
      app.kill();
      await exited;
    }
    assert.deepEqual(discover(), {});
  }
  console.log("Native port and token rotation passed");
})().catch(error => { console.error(error.message); process.exitCode = 1; });
