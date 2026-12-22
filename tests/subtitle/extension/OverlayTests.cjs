const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const script = fs.readFileSync(path.join(__dirname, "../../../src/overlaytrans/subtitle/extension/Overlay.js"), "utf8");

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
  const context = vm.createContext({ document, chrome: { runtime: { onMessage: {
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
