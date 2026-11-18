import {createContext,runInContext} from 'node:vm';
import {installStatusText} from './status-text.mjs';
export class Element{
  constructor(tag='div'){this.tagName=tag;this.children=[];this.className='';this.textContent='';this.dataset={};this.attributes={};this.style={setProperty:(name,value)=>{this.style[name]=value;}};this.classes=new Set();this.classList={toggle:(name,on)=>on?this.classes.add(name):this.classes.delete(name),add:name=>this.classes.add(name)};}
  setAttribute(name,value){this.attributes[name]=value;}
  append(...nodes){for(const node of nodes){node.parent=this;this.children.push(node);}}
  remove(){this.parent.children=this.parent.children.filter(node=>node!==this);}
  querySelector(selector){return collect(this).find(node=>node!==this&&(selector.startsWith('.')&&node.className.split(' ').includes(selector.slice(1))||selector.startsWith('#')&&node.id===selector.slice(1)))??null;}
}
export const collect=node=>[node,...node.children.flatMap(collect)];
export const value=(root,label)=>collect(root).find(node=>node.textContent===label)?.parent.querySelector('.cat-value')?.textContent;
export function pageHarness(source,id){
  const root=new Element('section');
  const context=createContext({window:{},document:{createElement:tag=>new Element(tag),getElementById:key=>key===id?root:null}});
  installStatusText(context);
  runInContext(source,context);return {root,context};
}
export function snapshot(){
  return {controller:{id:'ethercat',runtime:'esp32-p4',epoch:'A',ui_version:7,core_state:'RUN',events_pending:false},capabilities:{recover_available:true},busy:false,
    ethercat:{fresh:true,process_data_valid:true,operational:true,responding:6,working_counter:12,expected_working_counter:12,cycles:123,wc_incomplete_cycles:0,di:5,di_valid:true,do:2,
      slaves:[0x044c2c52,0x03fa3052,0x07d83052,0x1b813052,0x1b813052,0x1b813052].map((product_code,position)=>({position,vendor_id:2,product_code,al_state:8,revision:100+position,counter:1000+position,status:0,control:5,velocity:-123,encoder_status:0,encoder_control:0,set_counter:0,latch:0,nominal_supply_mV:48000,run_current_ma:4200,speed_range:1,feedback:'internal-counter'}))},
    core:{fresh:true,configured:true,mode:'hold',timing:{period_us:1000,core:1,task_priority:20,max_late_us:21,overruns:0,bus_last_us:100,control_last_us:200,total_last_us:350},
      axes:Object.fromEntries(['X','Y','Z'].map((axis,a)=>[axis,{count:-100-a,position_mm:a?0:-.125,referenced:true,target_mm:100+a,planned_velocity_mm_s:-3-a,control_velocity_mm_s:-2-a,following_error_mm:-.002,mm_per_rev:10,max_speed_mm_s:a===2?30:100,kv:5,path_kv_per_s:10,path_tracking_deadband_mm:0,path_settle_tolerance_mm:.002,configured_acceleration_mm_s2:20,configured_deceleration_mm_s2:30}]))}};
}
