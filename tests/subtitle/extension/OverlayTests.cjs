const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const script = ["Reading.js","Overlay.js"].map(file=>fs.readFileSync(path.join(__dirname, "../../../src/overlaytrans/subtitle/extension",file), "utf8")).join("\n");

class Element {
  constructor(tag) { this.tag = tag; this.children = []; this.style = {}; }
  append(...children) { this.children.push(...children); }
  attachShadow() { return this.shadowRoot = new Element("shadow"); }
  setAttribute(name, value) { this[name] = value; }
  remove() { this.removed = true; }
  set innerHTML(value) { throw new Error("Subtitle HTML must never be interpreted"); }
}

test("renders text literally, replaces one cue, hides, and installs once", () => {
  const listeners = [];
  const document = { createElement: tag => new Element(tag), documentElement: new Element("html") };
  const context = vm.createContext({ document, setTimeout, clearTimeout, chrome: { runtime: { onMessage: {
    addListener: listener => listeners.push(listener),
  } } } });
  vm.runInContext(script, context);
  vm.runInContext(script, context);
  assert.equal(listeners.length, 1);
  const send = message => {
    let acknowledged = false;
    listeners[0](message, {}, response => { acknowledged = response.ok; });
    assert.ok(acknowledged);
  };
  const cue = { source: '<img src=x onerror="alert(1)">', translation: "번역" };
  send({ type: "overlaytrans.show", cue });
  const first = document.documentElement.children[0];
  const section = first.shadowRoot.children[1];
  assert.equal(section.children[0].textContent, cue.source);
  assert.equal(section.children[1].textContent, cue.translation);
  send({ type: "overlaytrans.show", cue: { source: "new", translation: "새 자막" } });
  assert.ok(first.removed);
  const second = document.documentElement.children[1];
  send({ type: "overlaytrans.hide" });
  assert.ok(second.removed);
});

test("rejects previous sessions, duplicate revisions and late partials", () => {
  let receive;
  const document = { createElement: tag => new Element(tag), documentElement: new Element("html") };
  vm.runInNewContext(script, { document, setTimeout, clearTimeout, chrome: { runtime: {
    onMessage: { addListener: fn => { receive = fn; } },
  } } });
  const send = (sessionId, segment_id, revision, status) => receive({
    type: "overlaytrans.show", sessionId, cue: { segment_id, revision, status, source: "ja", translation: "ko" },
  }, {}, () => {});
  receive({ type: "overlaytrans.begin", sessionId: "new" }, {}, () => {});
  send("old", 9, 1, "final");
  send("new", 2, 1, "partial");
  send("new", 2, 1, "partial");
  send("new", 2, 2, "final");
  send("new", 2, 3, "partial");
  send("new", 1, 9, "final");
  assert.equal(document.documentElement.children.length, 2);
});

test("late translations keep their reading time across new speech, revisions and resets",()=>{
  let receive, now=1000, serial=0;
  const timers=new Map();
  const document={createElement:tag=>new Element(tag),documentElement:new Element("html")};
  vm.runInNewContext(script,{document,Date:{now:()=>now},
    setTimeout(fn,ms){timers.set(++serial,{fn,at:now+ms});return serial;},
    clearTimeout(id){timers.delete(id);},
    chrome:{runtime:{onMessage:{addListener:fn=>receive=fn}}}});
  const send=message=>receive({sessionId:"tab",...message},{},()=>{});
  const show=(segment_id,revision,engine,translation,expiresIn=300)=>send({
    type:"overlaytrans.show",expiresIn,cue:{segment_id,revision,engine,translation,source:"ja",status:"partial"}});
  const section=()=>document.documentElement.children.at(-1).shadowRoot.children[1];
  send({type:"overlaytrans.begin"});
  show(1,1,"deepl","초안");
  now+=200;
  show(1,2,"llm","마지막 번역");
  assert.equal(section().children.some(x=>x.className==="previous"),false);
  now+=100;
  show(2,1,"original","次");
  assert.equal(section().children[0].textContent,"마지막 번역");
  assert.equal(section().children.at(-1).textContent,"次");
  assert.equal(Math.min(...[...timers.values()].map(t=>t.at)),3700);
  now+=100;
  show(2,2,"deepl","다음 번역");
  assert.equal(section().children[0].textContent,"마지막 번역");
  assert.equal(section().children.at(-1).textContent,"다음 번역");
  now=3700;
  for(const timer of timers.values()) if(timer.at<=now)timer.fn();
  assert.ok(section().children[0].removed);
  assert.equal(section().children[1].hidden,false);
  send({type:"overlaytrans.begin"});
  show(3,1,"original","新");
  assert.equal(section().children.length,1);
  send({type:"overlaytrans.hide"});
  assert.equal(timers.size,0);
});
