"use strict";

const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const {spawnSync} = require("node:child_process");

const source = fs.readFileSync(process.argv[2], "utf8");
const generated = spawnSync(process.argv[3], [], {
  input: fs.readFileSync(process.argv[4], "utf8"), encoding: "utf8"
});
assert.equal(generated.status, 0, generated.stderr);
const fixtures = JSON.parse(generated.stdout);

// Minimal structural DOM for the actual native HTML. Layout is verified in
// firmware separately; these tests enforce which geometry the repair changes.
function element(tag, attributes = {}) {
  const node = {nodeType: 1, tagName: tag, attributes, childNodes: [],
    className: attributes.class || "", style: {}};
  for (const declaration of (attributes.style || "").split(";")) {
    const colon = declaration.indexOf(":");
    if (colon < 0) continue;
    const property = declaration.slice(0, colon).trim()
      .replace(/-([a-z])/g, (_, letter) => letter.toUpperCase());
    node.style[property] = declaration.slice(colon + 1).trim();
  }
  node.getElementsByClassName = function(name) {
    return descendants(this).filter(child => child.nodeType === 1 &&
      child.className.split(/\s+/).includes(name));
  };
  return node;
}
function descendants(node) {
  return node.childNodes.flatMap(child => [child, ...descendants(child)]);
}
function parse(html) {
  const root = element("div"), stack = [root];
  for (const token of html.match(/<[^>]*>|[^<]+/g) || []) {
    if (token.startsWith("</")) {
      assert.ok(stack.length > 1, "balanced native HTML");
      const closed = stack.pop();
      assert.equal(closed.tagName, token.slice(2, -1));
    } else if (token.startsWith("<")) {
      const tag = /^<([a-z0-9]+)/i.exec(token)[1];
      const attributes = Object.fromEntries(
        [...token.matchAll(/([\w-]+)="([^"]*)"/g)].map(m => [m[1], m[2]])
      );
      const node = element(tag, attributes);
      node.parentNode = stack.at(-1);
      node.parentNode.childNodes.push(node);
      if (!token.endsWith("/>")) stack.push(node);
    } else {
      stack.at(-1).childNodes.push({nodeType: 3, text: token,
        childNodes: [], parentNode: stack.at(-1)});
    }
  }
  assert.equal(stack.length, 1, "balanced native HTML");
  return root;
}
function structure(node) {
  const style = {...node.style};
  delete style.verticalAlign; // the only permitted repair
  return {tag: node.tagName, attributes: node.attributes, className: node.className,
    text: node.text, style, children: node.childNodes.map(structure)};
}
const gating = source.slice(source.indexOf("    function kindleMathLayout()"),
  source.indexOf("    function scaleIndex()"));
const repair = source.slice(source.indexOf("    function directSpans(node)"),
  source.indexOf("    function repairMathNearViewport()"));
const context = {window: {kindle: {}, location: {search: ""}}};
vm.createContext(context);
vm.runInContext(gating + repair, context);

let corrected = 0;
for (const fixture of fixtures) {
  const root = parse(fixture.html), before = structure(root);
  const nodes = descendants(root);
  const styles = nodes.map(node => ({...node.style}));
  const scripts = root.getElementsByClassName("msupsub");
  const tables = root.getElementsByClassName("vlist-t2");
  const expected = tables.map(table => {
    const rows = table.childNodes.filter(child => child.nodeType === 1 &&
      child.className === "vlist-r");
    const cells = rows.at(-1).childNodes.filter(child => child.nodeType === 1 &&
      child.className === "vlist");
    return [table, parseFloat(cells[0].style.height)];
  });
  context.repairKindleMath(root);
  assert.deepEqual(structure(root), before,
    `${fixture.name}: preserve heights, tops, widths, margins, sizing and glyphs`);
  const afterNodes = descendants(root);
  assert.equal(afterNodes.length, nodes.length);
  for (let i = 0; i < nodes.length; i++) {
    assert.equal(afterNodes[i], nodes[i],
      `${fixture.name}: preserve DOM node identity and order`);
    const ownDepth = expected.find(([table]) => table === nodes[i]);
    const expectedStyle = {...styles[i]};
    if (ownDepth) expectedStyle.verticalAlign = `-${ownDepth[1]}em`;
    assert.deepEqual({...nodes[i].style}, expectedStyle,
      `${fixture.name}: only the owning table's baseline may change`);
  }
  assert.deepEqual(root.getElementsByClassName("msupsub"), scripts);
  for (const [table, depth] of expected) {
    assert.ok(depth > 0 && Number.isFinite(depth), fixture.name);
    assert.equal(table.style.verticalAlign, `-${depth}em`,
      `${fixture.name}: use this table's own encoded depth`);
    corrected++;
  }
  for (const table of root.getElementsByClassName("vlist-t")) {
    if (!tables.includes(table)) {
      assert.equal(table.style.verticalAlign, undefined,
        `${fixture.name}: nested depth must not shift a one-row parent`);
    }
  }
  context.repairKindleMath(root);
  for (const [table, depth] of expected)
    assert.equal(table.style.verticalAlign, `-${depth}em`,
      `${fixture.name}: repeated repair cannot accumulate offsets`);

  const host = parse(fixture.html), hostBefore = structure(host);
  context.window.kindle = null;
  context.repairKindleMath(host);
  assert.deepEqual(structure(host), hostBefore);
  assert.ok(host.getElementsByClassName("vlist-t2").every(t =>
    t.style.verticalAlign === undefined), "ordinary host math stays native");
  context.window.kindle = {};
}
assert.equal(fixtures.length, 74, "existing math plus 16 grouped/ungrouped radical pairs");
function radicalStructure(node) {
  const attributes = {...node.attributes};
  // Native style/attribute order is unspecified; compare the parsed values.
  delete attributes.style;
  return {tag: node.tagName, attributes, style: {...node.style}, text: node.text,
    children: node.childNodes.map(radicalStructure)};
}
for (const fixture of fixtures.filter(item => item.name.endsWith("-ungrouped"))) {
  const grouped = fixtures.find(item =>
    item.name === fixture.name.replace(/-ungrouped$/, "-grouped"));
  const root = parse(fixture.html).getElementsByClassName("katex")[0];
  const control = parse(grouped.html).getElementsByClassName("katex")[0];
  assert.deepEqual(radicalStructure(root), radicalStructure(control),
    `${fixture.name}: ungrouped radicand has identical native layout to braces`);
  const radicals = root.getElementsByClassName("sqrt");
  assert.ok(radicals.length > 0);
  assert.equal(descendants(root).filter(node => node.style &&
    parseFloat(node.style.paddingLeft) > 0).length, radicals.length,
    `${fixture.name}: reserve horizontal space for every radical`);
}
assert.ok(corrected > 100, "exercise many independently encoded nested stacks");

const exponent = parse(fixtures.find(f => f.name === "nested-exponent").html);
const exponentScripts = exponent.getElementsByClassName("msupsub");
assert.equal(exponentScripts.length, 3, "s_k, outer exponent and inner f_k");
assert.equal(exponentScripts[1].childNodes[0].className, "vlist-t",
  "the outer exponent has no depth row");
assert.equal(exponentScripts[1].getElementsByClassName("vlist-t2").length, 1,
  "its descendant depth row belongs to f_k, not to e's exponent");

// Broken/absent depth data is ignored; a descendant cannot supply it.
for (const height of ["", "garbage", "NaNem", "Infinityem", "0em", "-1em"]) {
  const root = parse('<span class="vlist-t vlist-t2">' +
    '<span class="vlist-r"><span class="vlist" style="height:1em;"></span></span>' +
    '<span class="vlist-r"><span class="vlist" style="height:' + height +
    ';"></span></span></span>');
  context.repairKindleMath(root);
  assert.equal(root.childNodes[0].style.verticalAlign, undefined);
}
const missing = parse('<span class="vlist-t vlist-t2"><span class="vlist-r">' +
  '<span class="vlist"><span class="vlist-t vlist-t2">' +
  '<span class="vlist-r"><span class="vlist"></span></span>' +
  '<span class="vlist-r"><span class="vlist" style="height:0.3em;"></span></span>' +
  '</span></span></span></span>');
context.repairKindleMath(missing);
assert.equal(missing.childNodes[0].style.verticalAlign, undefined);
assert.equal(missing.getElementsByClassName("vlist-t2")[1].style.verticalAlign, "-0.3em");

context.window.kindle = null;
context.window.location.search = "?mesquite=1";
context.repairKindleMath(exponent);
assert.equal(exponentScripts[0].childNodes[0].style.verticalAlign, "-0.15em",
  "explicit Mesquite diagnostic mode retains the repair");
console.log(`Native math layout: ${fixtures.length} cases, ${corrected} depth rows passed`);
