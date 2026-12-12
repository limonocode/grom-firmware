"""Compile the setup page, then run its real script in Node with no network or device."""

import json
import subprocess
import tempfile
from html.parser import HTMLParser
from pathlib import Path

HERE = Path(__file__).resolve().parent
CORE = HERE.parents[1] / "components/core"


class Page(HTMLParser):
    def __init__(self):
        super().__init__()
        self.tags = {}
        self.script = ""
        self.in_script = False

    def handle_starttag(self, tag, attrs):
        self.tags.setdefault(tag, []).append(dict(attrs))
        self.in_script = tag == "script"

    def handle_endtag(self, tag):
        if tag == "script":
            self.in_script = False

    def handle_data(self, data):
        if self.in_script:
            self.script += data


TEST = r"""
const assert = require('node:assert/strict');
const vm = require('node:vm');
const {tags:t, script} = JSON.parse(require('node:fs').readFileSync(0, 'utf8'));
assert.equal(t.html[0].lang, 'en');
assert.equal(t.form.length, 1);
assert.equal(t.form[0].id, 'f');
assert.equal(t.form[0].method, 'post');
assert.ok(t.p.some(p=>p.id==='result' && p.role==='status'));
assert.equal(t.script.length, 1);
assert.ok(!t.script[0].src && !t.link && !t.img);
assert.deepEqual([...t.select,...t.input].map(e=>e.name), ['slot','ssid','password','ota']);
assert.deepEqual(t.option.map(e=>e.value), ['', '1', '2']);
assert.ok('required' in t.select[0] && 'disabled' in t.select[0]);
assert.ok('disabled' in t.button[0] && !t.button[0].name);
assert.ok(t.input.every(i=>'required' in i));
assert.equal(t.input[0].maxlength,'32');
assert.equal(t.input[1].type,'password');
assert.equal(t.input[1].minlength,'8');
assert.equal(t.input[1].maxlength,'63');

const sample = {ssid:'\u2605 "Wi-Fi"', password:'p+&=/\\42"<test>'};
async function run(count, choose, retry=false) {
  const button = {disabled:true}, msg = {textContent:''};
  const slot = {disabled:true,value:'',options:t.option.map(o=>({...o,disabled:'disabled' in o}))};
  const elements = {slot};
  for (const {name} of t.input) elements[name] = {value:sample[name]};
  const url='https://board.example.org/xiaozhi/ota/';
  const ota=elements.ota;
  ota.disabled=true;
  ota.parentElement={hidden:true};
  ota.value=url;
  assert.ok(t.input[2].type==='url' && 'disabled' in t.input[2]);
  let resets=0, confirmCalls=0, allow=false;
  const form = {
    elements, querySelector:q=>q==='button'?button:null,
    reset(){ resets++; for(const e of Object.values(elements)) e.value=''; }
  };
  const requests = [];
  let serverOK = !retry;
  const env = {
    document:{querySelector:q=>({'#f':form, '#result':msg})[q]},
    confirm(text){ assert.match(text,/Replace/); confirmCalls++; return allow; },
    FormData: class {
      constructor(f){assert.equal(f,form)}
      *[Symbol.iterator]() {
        for(const [name,e] of Object.entries(elements)) if(!e.disabled) yield [name,e.value];
      }
    },
    fetch: async (url,opt={})=>{
      const method=opt.method||'GET';
      requests.push({url,method,...opt});
      if(method==='GET') {
        if(count===null) throw Error('mock offline');
        return {ok:true,json:async()=>count};
      }
      return {ok:serverOK,text:async()=>serverOK?'Submitted':'Error'};
    }
  };
  const submit = async()=>{
    let prevented=false;
    await form.onsubmit({preventDefault(){ prevented=true; }});
    assert.ok(prevented);
  };
  vm.runInNewContext(script,env,{timeout:1000});
  assert.ok(button.disabled && slot.disabled);
  await submit();
  await new Promise(resolve=>setImmediate(resolve));
  assert.deepEqual(requests,[{url:'/slots',method:'GET',cache:'no-store'}]);
  if(![0,1,2].includes(count)) {
    assert.ok(button.disabled && slot.disabled && msg.textContent);
    await submit();
    assert.equal(requests.length,1);
    return;
  }
  assert.ok(!button.disabled && !slot.disabled);
  assert.equal(ota.disabled, count!==0);
  assert.equal(ota.parentElement.hidden, count!==0);
  assert.deepEqual(slot.options.filter(o=>o.value&&!o.disabled).map(o=>o.value),count?['1','2']:['1']);
  assert.equal(slot.value,['1','2',''][count]);
  if(count===2) {
    await submit();
    assert.ok(!confirmCalls && requests.length===1 && !button.disabled);
  }
  if(choose) slot.value=choose;
  const selected=slot.value, replacing=+selected<=count;
  assert.ok(selected && !slot.options[+selected].disabled);
  if(replacing) {
    await submit();
    assert.ok(confirmCalls===1 && requests.length===1 && !button.disabled && !resets);
    allow=true;
  }
  function checkPost(){
    const req=requests.at(-1);
    assert.equal(req.method,'POST');
    assert.equal(req.url,'/');
    assert.equal(req.headers['Content-Type'],'application/json');
    assert.deepEqual(JSON.parse(req.body),{slot:selected,...sample,...(count?{}:{ota:url})});
  }
  if(retry) {
    await submit();
    checkPost();
    assert.ok(!button.disabled && !resets && msg.textContent==='Error');
    serverOK=true;
  }
  const pending=submit();
  assert.ok(button.disabled);
  await submit();
  await pending;
  checkPost();
  assert.equal(requests.length,retry?3:2);
  assert.equal(confirmCalls,replacing?(retry?3:2):0);
  assert.ok(resets===1 && !elements.password.value && msg.textContent==='Submitted');
}
(async()=>{
  await run(0);
  console.log('PASS 0 saved: only slot 1 available, selected automatically');
  await run(1);
  await run(1,'1',true);
  console.log('PASS 1 saved: defaults to 2, replacing 1 requires confirmation, HTTP error allows retry');
  await run(2,'1');
  await run(2,'2');
  console.log('PASS 2 saved: selection required, both replacements require confirmation, cancel sends nothing');
  for(const n of [null,3,'1',-1]) await run(n);
  console.log('PASS offline or invalid slot count blocks submission, pending requests cannot double-submit');
  console.log('PASS GET /slots and POST / preserve escapes and Unicode, include the endpoint only on initial setup');
})().catch(err=>{console.error(err); process.exitCode=1;});
"""

with tempfile.TemporaryDirectory() as directory:
    binary = Path(directory) / "portal"
    subprocess.run(
        [
            "cc",
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-I",
            CORE / "include",
            CORE / "ui.c",
            "-x",
            "c",
            "-",
            "-o",
            binary,
        ],
        input='#include <stdio.h>\n#include "ui.h"\nint main(void){return puts(gb_setup_page)<0;}\n',
        text=True,
        check=True,
    )
    html = subprocess.check_output([binary]).decode("utf-8")
page = Page()
page.feed(html)
page.close()
print("OFFLINE ONLY. Compiled English ui.c, Node VM, mock DOM and HTTP.", flush=True)
subprocess.run(
    ["node", "-e", TEST],
    input=json.dumps({"tags": page.tags, "script": page.script}),
    text=True,
    check=True,
)
