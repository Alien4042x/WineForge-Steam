import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import vm from 'node:vm';

const source = execFileSync(process.env.WINEFORGE_PANEL_TEST, ['--emit-local-platform'], {encoding: 'utf8'});
function fixture() {
  const local = {installed:true, is_invalid_os_type:true};
  const details = {unAppID:73, strCompatToolName:'wineforge-proton', vecPlatforms:['windows']};
  const map = new Map([[73, {details}]]);
  const context = {appDetailsStore:{m_mapAppData:map}};
  const app = vm.runInNewContext(source, context);
  Object.assign(app, {appid:73, local_per_client_data:local, selected_per_client_data:local, most_available_per_client_data:local});
  return {app, local, details, context, map};
}
test('local installed Windows title follows its selected tool without changing client data', () => {
  const {app, local, details} = fixture();
  assert.equal(app.is_invalid_os_type,false);
  assert.deepEqual(local,{installed:true,is_invalid_os_type:true});
  details.strCompatToolName='other';
  assert.equal(app.is_invalid_os_type,true);
  details.strCompatToolName='wineforge-proton';
  assert.equal(app.is_invalid_os_type,false);
});
for (const [label, change] of Object.entries({
  'uninstalled': f => f.local.installed=false,
  'unknown installation': f => delete f.local.installed,
  'missing local client': f => delete f.app.local_per_client_data,
  'remote client': f => f.app.selected_per_client_data={installed:true},
  'no selection data': f => delete f.app.selected_per_client_data,
  'missing details': f => f.map.clear(),
  'store not ready': f => delete f.context.appDetailsStore,
  'unreadable store': f => f.map.get=()=>{throw Error('offline');},
  'foreign tool': f => f.details.strCompatToolName='other',
  'opt out': f => f.details.strCompatToolName='',
  'mismatched title': f => f.details.unAppID=99,
  'zero ID': f => f.app.appid=0,
  'not a Steam app': f => f.app.appid=2147483648,
  'native version': f => f.details.vecPlatforms=['windows','osx'],
  'missing platform information': f => delete f.details.vecPlatforms,
  'other platform': f => f.details.vecPlatforms=['linux']
})) test('keep platform status for '+label, () => {
  const f=fixture(); change(f);
  assert.equal(f.app.is_invalid_os_type,true);
});
test('preserve valid, unknown and non-boolean platform values', () => {
  for (const original of [false,null,undefined,0,1,'true']) {
    const f=fixture(); f.local.is_invalid_os_type=original;
    assert.equal(f.app.is_invalid_os_type,original);
  }
});

function selection() {
  const f = fixture();
  f.details.strCompatToolName = '';
  f.context.appDetailsStore.GetAppDetails = id => f.map.get(id)?.details;
  const tool = {name: 'wineforge-proton', is_active: true, is_incompatible: false};
  const data = {selected_tool_identifier: tool.name, default_tool_identifier: tool.name,
    tools: [tool, {name: 'wineforge-proton.none', is_active: false, is_incompatible: false}]};
  const state = {data};
  const ui = f.context.WFSteamCompat;
  const calls = [];
  const send = choice => { calls.push(choice); return 'unchanged'; };
  const query = () => ui.observe([state,send],73);
  return {...f, ui, query, calls, state, data, tool};
}

test('active per-game tool works without the legacy tool name, including after details close', () => {
  const f = selection();
  assert.equal(f.app.is_invalid_os_type,true);
  assert.equal(f.ui.details(f.details),f.details);
  const [state,send] = f.query();
  assert.equal(state,f.state);
  assert.equal(f.app.is_invalid_os_type,false);
  f.map.clear();
  assert.equal(f.app.is_invalid_os_type,false);
  assert.equal(f.calls.length,0);
  assert.equal(send('other'),'unchanged');
  assert.deepEqual(f.calls,['other']);
  assert.equal(f.app.is_invalid_os_type,true);
});
test('a default is effective only when the tool is active', () => {
  const f=selection();
  f.data.selected_tool_identifier = '';
  f.query();
  assert.equal(f.app.is_invalid_os_type,false);
  f.tool.is_active = false;
  f.query();
  assert.equal(f.app.is_invalid_os_type,true);
});
test('active tool does not invent an OS or cross app boundaries', () => {
  const f=selection();
  f.ui.details({...f.details,unAppID:79});
  f.map.clear();
  f.query();
  assert.equal(f.app.is_invalid_os_type,true);
  f.ui.details(f.details);
  assert.equal(f.app.is_invalid_os_type,false);
  f.ui.details({...f.details,vecPlatforms:['windows','macos']});
  assert.equal(f.app.is_invalid_os_type,true);
});
for (const [label, change] of Object.entries({
  'opt out': f => f.data.selected_tool_identifier='wineforge-proton.none',
  'missing name': f => delete f.tool.name,
  'missing status': f => delete f.tool.is_active,
  'incompatible': f => f.tool.is_incompatible=true,
  'more than one active tool': f => f.data.tools[1].is_active=true,
  'conflicting name': f => f.details.strCompatToolName='other',
  'native': f => f.details.vecPlatforms=['windows','osx'],
  'unknown': f => delete f.details.vecPlatforms,
  'loading': f => f.state.isLoading=true,
  'stale': f => f.state.isFetching=true,
  'failed': f => f.state.isError=true,
  'no response': f => delete f.state.data,
  'empty list': f => f.data.tools=[],
  'remote': f => f.app.selected_per_client_data={installed:true},
  'streamed': f => f.app.most_available_per_client_data={is_invalid_os_type:true},
  'read error': f => f.context.appDetailsStore.GetAppDetails=()=>{throw Error('offline');}
})) test('restore original platform after '+label, () => {
  const f=selection();
  f.query();
  assert.equal(f.app.is_invalid_os_type,false);
  change(f);
  f.query();
  assert.equal(f.app.is_invalid_os_type,true);
  assert.equal(f.calls.length,0);
});
