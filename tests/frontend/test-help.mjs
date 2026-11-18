import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext} from 'node:vm';
import {test} from 'node:test';

const source=readFileSync(new URL('../../src/frontend/pages/help/page.js',import.meta.url),'utf8');
const style=readFileSync(new URL('../../src/frontend/pages/help/style.css',import.meta.url),'utf8');
const topics=['Bewegungen','Koordinaten & Vorschub','Werkzeuge & Korrektur','Spindel & Kühlung','Programmablauf','Syntax'];
class Element{
  constructor(tag='div'){this.tag=tag;this.children=[];this.dataset={};this.attributes={};this.textContent='';const classes=new Set();this.classList={toggle:(key,value)=>value?classes.add(key):classes.delete(key)};}
  append(...nodes){this.children.push(...nodes);}
  replaceChildren(...nodes){this.children=[...nodes];}
  setAttribute(key,value){this.attributes[key]=value;}
  removeAttribute(key){delete this.attributes[key];}
  focus(){this.focused=true;}
  querySelectorAll(tag){return this.children.flatMap(node=>[...(node.tag===tag?[node]:[]),...node.querySelectorAll(tag)]);}
}
function harness(){
  const root=new Element('section'),network=[];
  const forbidden=(...args)=>{network.push(args);throw Error('HLP must remain read-only and local');};
  const context=createContext({window:{request:forbidden,command:forbidden},fetch:forbidden,WebSocket:forbidden,XMLHttpRequest:forbidden,
    document:{getElementById:id=>id==='help-view'?root:null,createElement:tag=>new Element(tag)}});
  runInContext(source,context);context.window.PipNcHelp.init();
  const layout=root.children[0],navigation=layout.children[0],detail=layout.children[1],backRow=detail.children[0],head=detail.children[1],body=detail.children[2];
  return {root,network,ui:context.window.PipNcHelp,layout,navigation,detail,head,title:head.children[0],back:backRow.children[0],body,buttons:navigation.querySelectorAll('button')};
}
const entries=h=>h.body.querySelectorAll('article').map(entry=>{
  const [heading,text,sample]=entry.children;
  return [heading.children[0].textContent,heading.children[1].textContent,text.textContent,sample?.children[0].textContent||''];
});
const select=(h,name)=>h.buttons.find(button=>button.textContent===name).onclick();
const find=(h,command)=>entries(h).find(entry=>entry[0]===command);

test('HLP has six thematic tabs and one topic with all its entries, no introduction',()=>{
  const h=harness();assert.equal(h.root.children.length,1);assert.deepEqual(h.buttons.map(button=>button.textContent),topics);
  assert.equal(h.navigation.attributes.role,'tablist');assert.equal(h.navigation.attributes['aria-orientation'],'vertical');
  assert.equal(h.layout.dataset.detailOpen,'false','mobile opens on the topic list');assert.equal(h.title.textContent,'Bewegungen');
  assert.deepEqual(entries(h).map(entry=>entry[0]),['G0','G1','G2 / G3','G17','G18 / G19','G61 / G64 P','I J K']);
  assert.match(h.head.className,/\bcard-head\b/);assert.equal(h.title.tag,'h2');assert.equal(h.detail.attributes.role,'tabpanel');
  assert.equal(h.buttons[0].attributes['aria-selected'],'true');assert.equal(h.buttons[0].tabIndex,0);
});
test('HLP contains only the 33 supported NC syntax references, without UI workflow or architecture articles',()=>{
  const h=harness(),all=[];
  for(const name of topics){select(h,name);all.push(...entries(h));}
  assert.equal(all.length,33);assert.equal(new Set(all.map(entry=>entry[0])).size,33,'no duplicate or lost command');
  all.sort((a,b)=>a[0]<b[0]?-1:a[0]>b[0]?1:0);
  assert.ok(all.every(entry=>/^(?:[GM]\d|[TDOFSNPL]$|X Y Z$|I J K$|O… M99$|\( … \) \/ ;$)/.test(entry[0])));
  assert.doesNotMatch(all.flat().join('\n'),/Laufzeitschätzung|Fahrzeit ca\.|GEN|CODE|Start\/Weiter|nativ ausgeführt|Vorschau-Start/);
});
test('topic selection and mobile Back retain one selected tab and restore its focus',()=>{
  const h=harness();select(h,'Programmablauf');const selected=h.buttons[4];
  assert.equal(h.layout.dataset.detailOpen,'true');assert.equal(h.title.textContent,'Programmablauf');
  assert.deepEqual(h.buttons.filter(button=>button.attributes['aria-selected']==='true'),[selected]);
  assert.deepEqual(h.buttons.filter(button=>button.attributes['aria-current']==='true'),[selected]);
  for(const button of h.buttons){assert.equal(button.type,'button');assert.equal(button.attributes.role,'tab');assert.equal(button.attributes['aria-controls'],h.detail.id);assert.equal(button.tabIndex,button===selected?0:-1);}
  assert.equal(h.detail.attributes['aria-labelledby'],selected.id);
  assert.match(find(h,'M0')[2],/ausdrücklichen Bestätigung.*STOP schaltet sie aus/);
  h.back.onclick();assert.equal(h.layout.dataset.detailOpen,'false');assert.equal(selected.focused,true);assert.equal(h.title.textContent,'Programmablauf');
});
test('vertical tab keyboard navigation changes only topic display and supports wrap/Home/End',()=>{
  const h=harness();let prevented=0;
  const key=(index,value)=>h.buttons[index].onkeydown({key:value,preventDefault(){prevented++;}});
  key(0,'ArrowUp');assert.equal(h.title.textContent,'Syntax');assert.equal(h.buttons[5].focused,true);
  key(5,'ArrowDown');assert.equal(h.title.textContent,'Bewegungen');key(0,'End');assert.equal(h.title.textContent,'Syntax');
  key(5,'Home');assert.equal(h.title.textContent,'Bewegungen');key(0,'Escape');assert.equal(prevented,4);assert.deepEqual(h.network,[]);
});
test('safety limitations stay grouped with tools, spindle, flow and feed without executable controls',()=>{
  const h=harness();select(h,'Werkzeuge & Korrektur');
  assert.match(find(h,'M6')[2],/Bis zur Einrichtung des Messtasters zurückgestellt/);
  assert.equal(find(h,'Grenzen der Korrektur'),undefined);assert.equal(find(h,'Kontur / Mittelpunkt'),undefined);
  select(h,'Spindel & Kühlung');assert.match(find(h,'S')[2],/regelt keine Drehzahl.*abgewiesen/);
  select(h,'Koordinaten & Vorschub');assert.equal(find(h,'1…100 %'),undefined);assert.match(find(h,'G94')[2],/mm\/min/);
  const all=[];for(const topic of topics){select(h,topic);all.push(...entries(h).flat());assert.equal(h.body.querySelectorAll('input').length,0);assert.equal(h.body.querySelectorAll('button').length,0);}
  assert.doesNotMatch(all.join('\n'),/Simulator|Simulation|10000|virtuelle Zeit/i);assert.deepEqual(h.network,[]);
});
test('examples use plain code blocks without repeating an example heading, init stays idempotent',()=>{
  const h=harness();
  for(const topic of topics){select(h,topic);for(const article of h.body.querySelectorAll('article')){
    assert.equal(article.querySelectorAll('h3').length,1,'one command/title heading, no extra example heading');
    if(article.children.length===3){assert.equal(article.children[2].tag,'pre');assert.equal(article.children[2].children[0].tag,'code');}
  }}
  const before=h.root.children.slice(),title=h.title.textContent;h.ui.init();assert.deepEqual(h.root.children,before);assert.equal(h.title.textContent,title);
  assert.deepEqual(h.network,[]);
});
test('HLP reuses shared bracket headers and preserves 12px inner content inset without new rounded cards',()=>{
  assert.match(style,/\.help-article\s*\{[^}]*padding:0 12px/);
  assert.match(style,/@media\(max-width:700px\)/);assert.match(style,/\.help-back-row\s*\{display:block/);
  assert.match(style,/overflow-wrap:anywhere/);assert.doesNotMatch(style,/border-radius/);
});
