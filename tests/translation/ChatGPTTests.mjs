import test from "node:test";
import assert from "node:assert/strict";
import { generateKeyPairSync, sign } from "node:crypto";
import { once } from "node:events";
import { callback, credentials, identity, refreshSession, request } from "../../src/overlaytrans/translation/chatgpt/OAuth.mjs";
import { protect, completed, bridge } from "../../src/overlaytrans/translation/chatgpt/Plan.mjs";
import { classify, failure, refreshFailure } from "../../src/overlaytrans/translation/chatgpt/Failure.mjs";

async function bridged(t, send) {
  const log = t.mock.method(console, "error", () => {});
  const server = bridge("local","model",send);
  server.listen(0,"127.0.0.1");
  await once(server,"listening");
  t.after(() => server.close());
  const response = await fetch("http://127.0.0.1:"+server.address().port+"/v1/responses", {
    method:"POST", headers:{Authorization:"Bearer local"},
    body:JSON.stringify({instructions:"review",input:'{"segment_id":1}',stream_preview:true})});
  return {response, text:await response.text(), log:log.mock.calls.map(c => c.arguments.join(" ")).join("\n")};
}

const upstream = (status, body, headers) => async t => {
  t.mock.method(globalThis, "fetch", async () => new Response(JSON.stringify(body), {status, headers}));
  try { await request("https://example.test"); } catch (error) { return error; } finally { t.mock.restoreAll(); }
};
const event = data => async () => {
  try { await completed(new Response("data: "+JSON.stringify(data)+"\n\n").body); } catch (error) { return error; }
};
const secret = "private caption user@example.test";
for (const [name, make, reason, status, retry] of [
  ["plan limit", upstream(429,{error:{code:"subscription_sharing_usage_limit_exceeded",message:secret}}),"usage_limit",429,"300"],
  ["limit with a delay", upstream(429,{error:{code:"subscription_sharing_usage_limit_exceeded"}},{"Retry-After":"60"}),"usage_limit",429,"60"],
  ["bare 429", upstream(429,{}),"rate_limit",429,"5"],
  ["expired token", upstream(401,{detail:secret}),"auth",502],
  ["policy", upstream(403,{error:{code:"subscription_sharing_user_not_eligible"}}),"permission",502],
  ["missing model", upstream(404,{error:{code:"model_not_found"}}),"model",502],
  ["rejected model", upstream(400,{error:{code:"subscription_sharing_unsupported_capability",param:"model"}}),"model",502],
  ["rejected field", upstream(400,{error:{code:"subscription_sharing_unsupported_capability",param:"max_output_tokens",message:secret}}),"request",502],
  ["unchecked usage", upstream(503,{error:{code:"subscription_sharing_usage_unavailable"}}),"unavailable",502],
  ["failed event", event({type:"response.failed",response:{error:{code:"subscription_sharing_usage_limit_exceeded",message:secret}}}),"usage_limit",429,"300"],
  ["failed rate event", event({type:"response.failed",response:{error:{code:"rate_limit_exceeded"}}}),"rate_limit",429,"5"],
  ["incomplete event", event({type:"response.incomplete",response:{incomplete_details:{reason:"max_output_tokens"}}}),"incomplete",502],
  ["filtered event", event({type:"response.incomplete",response:{incomplete_details:{reason:"content_filter"}}}),"refused",502],
  ["flat error event", event({type:"error",code:"server_error",message:secret}),"unavailable",502],
  ["unknown error event", event({type:"error",message:secret}),"unavailable",502],
  ["closed stream", event({type:"response.created"}),"incomplete",502],
  ["consent", async () => failure("consent"),"consent",502],
  ["timeout", async () => new DOMException(secret,"TimeoutError"),"timeout",502],
  ["connection", async () => new TypeError("fetch failed",{cause:new Error(secret)}),"network",502],
  ["malformed JSON", async () => new SyntaxError(secret),"invalid_response",502]
]) test("bridge classifies " + name, async t => {
  const error = await make(t);
  assert.ok(error);
  const {response,text,log} = await bridged(t, async () => { throw error; });
  assert.equal(response.headers.get("X-OT-Failure"),reason);
  assert.equal(response.status,status);
  assert.equal(response.headers.get("Retry-After"),retry ?? null);
  assert.ok(log.includes("reason="+reason));
  assert.ok(!(log+text).includes("private") && !(log+text).includes("example"));
  if (name === "rejected field") assert.match(log,/status=400 code=subscription_sharing_unsupported_capability param=max_output_tokens$/);
});

test("failure after a preview ends the stream with its reason", async t => {
  const {response,text} = await bridged(t, async (_, __, emit) => {
    emit('{"segment_id":1,"translation":"안녕');
    throw failure("usage_limit");
  });
  assert.equal(response.status,200);
  assert.deepEqual(JSON.parse(text.split("\n").at(-1)),{failure:"usage_limit"});
});

test("rejected refresh asks for a new sign-in but outages do not", async t => {
  for (const [make,reason] of [[upstream(400,{error:"invalid_grant"}),"auth"], [upstream(400,{}),"auth"],
    [upstream(403,{}),"auth"], [upstream(503,{}),"unavailable"], [async () => new Error("scope"),"auth"],
    [async () => new DOMException("slow","TimeoutError"),"timeout"]])
    assert.equal(classify(refreshFailure(await make(t))),reason);
});

test("preview checks segment and handles partial escapes", async t => {
  const server = bridge("local","model",async (_, __, emit) => {
    emit('{"segment_id":2,"translation":"wrong');
    emit('{"segment_id":1,"translation":"안녕\\');
    emit('{"segment_id":1,"translation":"안녕\\"해"}');
    return {status:"completed"};
  });
  server.listen(0,"127.0.0.1");
  await once(server,"listening");
  t.after(() => server.close());
  const res = await fetch("http://127.0.0.1:"+server.address().port+"/v1/responses", {
    method:"POST", headers:{Authorization:"Bearer local"},
    body:JSON.stringify({instructions:"review",input:'{"segment_id":1}',stream_preview:true})});
  assert.deepEqual((await res.text()).split("\n").map(line => JSON.parse(line)), [
    {segment_id:1,translation:"안녕"}, {segment_id:1,translation:'안녕"해'}, {status:"completed"}]);
});

test("registration binds state and issued client", () => {
  const params = new URLSearchParams("state=a&client_id=oaiapp_test&code=x");
  assert.equal(callback(params,"a").client,"oaiapp_test");
  assert.throws(() => callback(params,"other"));
  assert.throws(() => callback(params,"a",{client:"oaiapp_old"}));
  params.delete("client_id");
  assert.throws(() => callback(params,"a"));
  assert.equal(callback(params,"a",{client:"oaiapp_old"}).client,"oaiapp_old");
  params.set("error","access_denied");
  assert.throws(() => callback(params,"a"));
});

test("ID token requires valid signature, account and nonce", () => {
  const {privateKey,publicKey} = generateKeyPairSync("rsa",{modulusLength:2048});
  const keys = [{...publicKey.export({format:"jwk"}),kid:"a"}];
  const encode = data => Buffer.from(JSON.stringify(data)).toString("base64url");
  const payload = encode({alg:"RS256",kid:"a"}) + "." + encode({iss:"https://auth.openai.com",
    aud:"app",exp:Date.now()/1000+60,nonce:"n",sub:"user"});
  const jwt = payload + "." + sign("RSA-SHA256",Buffer.from(payload),privateKey).toString("base64url");
  assert.equal(identity(jwt,keys,"app","n").sub,"user");
  assert.throws(() => identity(jwt,keys,"app","n",{sub:"another"}));
  assert.throws(() => identity(jwt,keys,"app","x"));
  assert.throws(() => identity(jwt,keys,"other","n"));
  assert.throws(() => identity(payload+".AAAA",keys,"app","n"));
});

test("plan scope and rotating credentials", () => {
  const tokens = {access_token:"a", refresh_token:"b", expires_in:3600, token_type:"Bearer"};
  assert.throws(() => credentials(tokens));
  const first = credentials({...tokens,scope:"openid chatgpt.tokens.use.direct"});
  assert.equal(credentials({...tokens,refresh_token:"c"}, first).refresh,"c");
  assert.throws(() => credentials({...tokens,scope:"openid"},first));
});

test("refresh rotates the login without losing the selected account",async t => {
  t.mock.method(globalThis, "fetch", async (_,options) => {
    assert.equal(options.body.get("grant_type"),"refresh_token");
    assert.equal(options.body.get("refresh_token"),"old");
    return Response.json({access_token:"updated",refresh_token:"new",token_type:"Bearer",expires_in:120});
  });
  const next = await refreshSession({sub:"example",client:"client",refresh:"old",scope:"chatgpt.tokens.use.direct"});
  assert.equal(next.refresh,"new");
  assert.equal(next.sub,"example");
  assert.equal(next.access,"updated");
});

test("Windows user protected storage", {skip:process.platform !== "win32"}, () => {
  const data = Buffer.from("dummy account");
  const encrypted = protect(data);
  assert.ok(!encrypted.includes(data));
  assert.deepEqual(protect(encrypted,true),data);
});

test("stream requires completed event",async () => {
  const delta = 'data: {"type":"response.output_text.delta","delta":"ok"}\r\n\r\n';
  await assert.rejects(completed(new Response(delta).body));
  const done = 'data: {"type":"response.completed","response":{"status":"completed"}}\n\n';
  assert.equal((await completed(new Response(delta+done).body)).output[0].content[0].text,"ok");
});

test("only account-listed models can override the chosen default", async t => {
  let selected;
  const server = bridge("local","one",async payload => {
    selected = payload.model;
    return {status:"completed"};
  }, ["one","two"]);
  server.listen(0,"127.0.0.1");
  await once(server,"listening");
  t.after(() => server.close());
  for (const model of ["two","unlisted"]) {
    const response = await fetch("http://127.0.0.1:"+server.address().port+"/v1/responses",{
      method:"POST",headers:{Authorization:"Bearer local"},
      body:JSON.stringify({model,instructions:"review",input:"sample"})});
    assert.equal(response.status,200);
    assert.equal(selected,model === "two" ? "two" : "one");
  }
});

test("Luna uses measured settings and forwards rate limits",async t => {
  let calls = 0;
  const server = bridge("test","gpt-6-luna",async (payload, timeout) => {
    assert.equal(timeout,1200);
    assert.equal(payload.reasoning.effort,"none");
    assert.equal(payload.max_output_tokens,256);
    calls++;
    throw Object.assign(new Error(), {status:429});
  });
  server.listen(0,"127.0.0.1");
  await once(server,"listening");
  t.after(() => server.close());
  const response = await fetch("http://127.0.0.1:"+server.address().port+"/v1/responses",{
    method:"POST",headers:{Authorization:"Bearer test"},
    body:JSON.stringify({instructions:"review",input:"sample",timeout_ms:1200})});
  assert.equal(response.status,429);
  assert.equal(calls,1);
});

test("only authenticated caption requests use the selected model",async t => {
  let sent;
  const server = bridge("local","selected",async request => { sent=request; return {status:"completed"}; });
  server.listen(0,"127.0.0.1");
  await once(server,"listening");
  t.after(() => server.close());
  const url = "http://127.0.0.1:" + server.address().port + "/v1/responses";
  const options = {method:"POST",body:JSON.stringify({instructions:"review",input:"draft",store:true,model:"other"})};
  assert.equal((await fetch(url,options)).status,403);
  assert.equal(sent,undefined);
  const result = await fetch(url,{...options,headers:{Authorization:"Bearer local"}});
  assert.equal(result.status,200);
  assert.deepEqual(sent,{instructions:"review",input:[{role:"user",content:"draft"}],model:"selected",store:false,stream:true});
});
