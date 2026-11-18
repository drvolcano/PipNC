import {readFileSync} from 'node:fs';
import {runInContext} from 'node:vm';

const panel=readFileSync(new URL('../../../src/frontend/panel.js',import.meta.url),'utf8');
export function installStatusText(context){
  context.window??={};
  runInContext(panel.slice(0,panel.indexOf('const $ =')),context);
  return context.window.PipNcStatusText;
}
