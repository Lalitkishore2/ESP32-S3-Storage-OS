static const char dashboard[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32-S3 Storage Hub</title>
<style>
*{box-sizing:border-box} [hidden]{display:none!important}
:root{font:16px/1.5 system-ui,sans-serif;color:#153735;background:#eef4f2;--green:#08634d;--line:#dce7e3}
body{margin:0 auto;padding:30px 20px;max-width:1060px}
header,.toolbar,.row{display:flex;align-items:center;flex-wrap:wrap;gap:10px}
header,.row{justify-content:space-between}header{margin-bottom:24px}
.brand{font-weight:750;font-size:1.2rem;color:var(--green)}
section,details,form{border:1px solid var(--line);padding:24px;background:white;border-radius:18px;margin:16px 0;box-shadow:0 6px 30px #15373506}
form{max-width:410px;margin:8vh auto;padding:30px;box-shadow:0 10px 48px #15373510}
h1,h2,p{margin:0}h1{font-size:clamp(1.55rem,5vw,2rem);letter-spacing:-.04em;margin:12px 0 4px}
h2,summary{font-size:1.1rem;font-weight:650}summary,button{cursor:pointer}
p,dt,small,th{font-size:.92rem;color:#526c68}
form label{display:block;margin:18px 0 6px;font-weight:600;font-size:.9rem}
button,input{border:1px solid #b7ccc6;border-radius:9px;font:inherit;padding:9px 13px;background:white;color:var(--green);max-width:100%}
input{color:#153735;min-width:0}form input,form button[type=submit]{width:100%}
form .toolbar{margin:0;flex-wrap:nowrap}form button[type=submit]{margin:18px 0 10px}
button{font-weight:600;font-size:.94rem}button:hover{background:#eef8f3}
.primary{background:var(--green);color:white;border-color:var(--green)}.primary:hover{background:#064b3b}
button:disabled{opacity:.48;cursor:default}a{color:var(--green)}:focus-visible{outline:3px solid #509d89;outline-offset:3px}
#identity,#path,td,dd{overflow-wrap:anywhere}#path{font:1rem monospace;margin:18px 0}
#notice,#error{color:#a23424}#error{margin-top:8px}
#state{font-weight:600;color:#254a45;margin-top:5px}
#access{padding:5px 12px;background:#e5f5ee;color:#08634d;border-radius:20px;font-size:.85rem;font-weight:600}
#empty{text-align:center;padding:40px 8px;border:1px dashed #b7ccc6;border-radius:12px;margin-top:22px;background:#f8fbfa}
#empty svg{width:52px;color:#397b6c;margin-bottom:8px}
dl{display:grid;grid-template-columns:repeat(auto-fit,minmax(175px,1fr));gap:16px;margin:18px 0 0}
dl div{border-top:1px solid var(--line);padding-top:10px}dd{margin:3px 0 0;font-weight:600}
.toolbar{margin:12px 0}table{border-collapse:collapse;width:100%;text-align:left}td,th{padding:10px;border-bottom:1px solid var(--line)}
.actions button{margin:2px}#rows td:first-child button{overflow-wrap:anywhere}
@media(max-width:520px){body{padding:14px}section,details,form{padding:16px}td,th{padding:6px}header{margin-bottom:12px}.toolbar button{font-size:.87rem}}
#terminal{background:#103934;color:#dcfff3;border-radius:12px;white-space:pre-wrap;overflow-wrap:anywhere;padding:14px;max-height:220px;overflow:auto}
#projects summary{font-size:1rem}#projects p{margin:6px 0}#mode{font-weight:650;color:var(--green)}
#panel input[type=checkbox]{width:17px;height:17px;vertical-align:middle;margin-right:8px}
#batch{border-top:1px solid var(--line);padding-top:10px}#rows td{overflow-wrap:anywhere}
#rows td button{padding:6px}#rows td:last-child{max-width:180px}
@media(max-width:520px){#rows td:last-child{max-width:88px}#rows button{font-size:.8rem}}
</style></head><body>
<form id="login" hidden>
<div class="brand">▤ &nbsp; Storage OS</div><h1>Sign in</h1><p id="destination"></p>
<label for="user">Board login ID</label><input id="user" required maxlength="20" autocomplete="username" autocapitalize="none" spellcheck="false">
<label for="password">Dashboard password</label><div class="toolbar">
<input type="password" id="password" required maxlength="63" autocomplete="current-password">
<button type="button" id="show" aria-controls="password">Show</button></div>
<p id="error" role="alert"></p><button id="submit" class="primary" type="submit">Sign in</button>
<p>Use a trusted network. This HTTP connection is unencrypted.</p>
</form>
<main id="panel" hidden>
<header><div class="brand">▤ &nbsp; Storage OS</div><div class="toolbar"><span id="identity"></span>
<a id="otherDrive" href="http://storage.local/" target="_blank" rel="noopener noreferrer" hidden>Open another board ↗</a>
<button id="logout">Sign out</button></div></header>
<div class="row"><div><h1>USB storage</h1><p id="state" aria-live="polite">Checking storage…</p></div>
<span id="access"></span></div>
<section id="projects" hidden>
<div class="row"><h2>Projects</h2><span id="mode"></span></div>
<p id="running"></p>
<div class="toolbar"><button id="start" class="primary">Start integrated</button>
<button id="stop">Stop project</button><a id="live" target="_blank" rel="noopener">Live project ↗</a>
<button id="apps">USB projects</button><button id="standalone">Start standalone</button></div>
<p id="modeNote" role="status"></p>
<details id="console"><summary>Live console &amp; setup</summary>
<pre id="terminal"></pre>
<div class="toolbar" id="serialControls" hidden><input id="command" maxlength="120" placeholder="Send a line to Serial" aria-label="Terminal input" autocomplete="off"><button id="send">Send</button></div>
<p id="serialNote" role="status"></p>
<p id="projectHelp">Integrated mode keeps file access online. The built-in monitor samples BOOT on GPIO 0. Open /apps and run a .hub profile to change the pin or interval.</p>
<p>Standalone takes over the board. Install a trusted binary in slot 1 with the <a href="https://lalitkishore2.github.io/ESP32-S3-Storage-OS/" target="_blank" rel="noopener noreferrer">USB installer</a>. Use Programs to return to Storage OS.</p></details>
</section>
<details id="drive" hidden open><summary id="driveTitle">Drive details</summary><dl id="driveStats"></dl>
<p id="volumeWarning"></p></details>
<section><div class="row"><h2>Files</h2><button id="refresh" type="button">Refresh</button></div>
<p id="notice" role="status"></p>
<div id="empty"><svg viewBox="0 0 48 48" fill="none" stroke="currentColor" stroke-width="2" aria-hidden="true"><rect x="6" y="20" width="36" height="18" rx="5"/><path d="M6 24 12 11Q13 9 16 9H32Q35 9 36 11L42 24M13 29H24M33 29H36"/></svg>
<h2 id="emptyTitle"></h2><p id="hint"></p></div>
<div id="files" hidden>
<div class="toolbar"><button id="up" type="button">Parent folder</button>
<button id="mkdir" type="button">New folder</button><button id="eject" type="button">Eject USB</button>
<input type="search" id="filter" aria-label="Filter files" placeholder="Filter this folder"></div>
<div class="toolbar" id="uploads"><label for="file">Upload file</label><input id="file" type="file" multiple>
<button id="upload" type="button" class="primary">Upload</button><progress id="progress" hidden></progress></div>
<p id="permission"></p><p id="path">/</p>
<div class="toolbar" id="batch"><label><input type="checkbox" id="all">Select visible</label>
<button id="downloads">Download</button><button id="moves">Move</button><button id="deletes">Delete</button>
<span id="count"></span></div>
<table><thead><tr><th scope="col">Name</th><th scope="col">Size</th><th scope="col" id="actions">Actions</th></tr></thead><tbody id="rows"></tbody></table>
</div></section>
<details><summary>Board details &amp; performance</summary><dl id="stats"></dl></details>
<section id="firmware" hidden><h2>Signed firmware update</h2>
<div class="toolbar"><label for="image">Application image</label><input id="image" type="file" accept=".bin">
<label for="signature">Base64 signature</label><input id="signature" type="text" maxlength="108" autocomplete="off">
<button id="stage" type="button">Stage image</button><button id="boot" type="button">Activate and reboot</button>
</div><p id="firmware-status" role="status"></p></section>
</main>
<script>
const $=id=>document.getElementById(id);
let current='/', mounted=false, readOnly=false, station=false, busy=false, listed=false, otaState='disabled';
let writable=false, generation=0, mode='storage', approved=false, guest=false, transfer=false, leaving=false;
const chosen=()=>[...$('rows').querySelectorAll('tr:not([hidden]) input:checked')];
const pathTo=name=>current==='/'?'/'+name:current+'/'+name;
const url=(name,args={})=>{const query=new URLSearchParams(args).toString();return '/api/'+name+(query?'?'+query:'');};
const mib=bytes=>(bytes/1048576).toFixed(1)+' MiB';
const id=location.hash.slice(1);
if(/^[a-z0-9-]{1,20}$/.test(id)) $('user').value=id;
if(location.hash) history.replaceState(null,'',location.pathname);
$('destination').textContent=location.host;
function hidePassword(){
  $('password').type='password';$('show').textContent='Show';
}
$('show').onclick=()=>{
  if($('password').type==='text')hidePassword();
  else{$('password').type='text';$('show').textContent='Hide';}
};
function signedOut(message=''){
  $('panel').hidden=true;$('login').hidden=false;$('error').textContent=message;
  $('driveStats').replaceChildren();$('command').value='';$('serialNote').textContent='';$('terminal').textContent='';$('modeNote').textContent='';$('rows').replaceChildren();$('stats').replaceChildren();$('password').value='';
  $('file').value='';$('image').value='';$('signature').value='';
  mounted=listed=false;current='/';hidePassword();
  ($('user').value?$('password'):$('user')).focus();
}
$('login').onsubmit=async e=>{
  e.preventDefault();$('submit').disabled=true;$('error').textContent='';
  const bytes=new TextEncoder().encode($('user').value+':'+$('password').value);
  hidePassword();$('password').value='';
  try{
    const r=await fetch(url('login'),{method:'POST',headers:{'X-Storage-Request':'1',
      Authorization:'Basic '+btoa(String.fromCharCode(...bytes))}});
    if(!r.ok)throw Error(await r.text());
    await run(status);
  }catch(err){$('error').textContent=err.message;}
  finally{$('submit').disabled=false;}
};
$('logout').onclick=()=>run(async()=>{
  await call('logout',{},'POST');signedOut('Signed out.');
});
$('filter').oninput=()=>{
  const value=$('filter').value.toLowerCase();
  for(const row of $('rows').rows)row.hidden=!row.cells[0].textContent.toLowerCase().includes(value);
  controls();
};
function controls(){
  const idle=mode==='storage';
  $('start').disabled=busy||!idle;
  $('stop').disabled=busy||mode!=='integrated';
  $('apps').disabled=busy||!mounted;
  $('standalone').disabled=busy||mounted||!idle||!approved;
  $('live').hidden=mode!=='integrated';
  $('all').disabled=busy;
  const items=chosen();
  $('count').textContent=items.length+' selected';
  $('downloads').disabled=busy||!items.length||items.some(i=>i.dataset.folder==='true');
  $('moves').disabled=$('deletes').disabled=busy||!items.length||!writable;
  $('send').disabled=busy;$('logout').disabled=busy;
  for(const id of ['mkdir','eject','upload','file']) $(id).disabled=busy||!mounted||guest||(!writable&&id!=='eject');
  $('stage').disabled=busy||otaState==='ready_to_boot'; $('boot').disabled=busy||otaState!=='ready_to_boot';
  $('up').disabled=busy||current==='/'; $('refresh').disabled=busy;
  for(const button of $('rows').querySelectorAll('button')) button.disabled=busy;
}
async function call(name,args={},method='GET',body){
  const headers=method==='GET'?{}:{'X-Storage-Request':'1'};
  if(method!=='GET'&&station)headers['X-Storage-Generation']=String(generation);
  const response=await fetch(url(name,args),{method,headers,body,cache:'no-store'});
  if(response.status===401){signedOut();throw Error('Sign in to continue.');}
  if(!response.ok) throw Error(await response.text()||'Request failed');
  return response;
}
function button(label,action){
  const node=document.createElement('button'); node.textContent=label;
  node.addEventListener('click',()=>{if(!busy) action();}); return node;
}
async function list(folder){
  if(!mounted) return;
  const result=await (await call('list',{path:folder})).json();
  $('all').checked=false;
  if(current!==folder)$('filter').value='';
  current=folder; listed=true; $('path').textContent=current; $('rows').replaceChildren();
  for(const item of result.items){
    const path=pathTo(item.name), row=$('rows').insertRow();
    const name=row.insertCell(), size=row.insertCell(), actions=row.insertCell();
    const check=document.createElement('input');
    check.type='checkbox';check.dataset.folder=String(item.directory);check.value=item.name;
    check.setAttribute('aria-label','Select '+item.name);check.onchange=controls;name.append(check);
    actions.className='actions';actions.hidden=guest;
    if(!guest&&!item.directory){
      if(current==='/apps'&&/\.hub$/i.test(item.name)&&mode==='storage')
        actions.append(button('Run profile',()=>changeMode({action:'profile',name:item.name})));
      if(mode==='integrated')actions.append(button('Read in project',()=>changeMode({action:'read',path})));
    }
    size.textContent=item.directory?'Folder':item.size.toLocaleString()+' B';
    if(item.directory) name.append(button(item.name,()=>run(()=>list(path))));
    else{
      const link=document.createElement('a'); link.href=url('download',{path});
      link.download=item.name; link.textContent=item.name; name.append(link);
    }
    if(writable) actions.append(button('Move',()=>{const destination=prompt('New absolute path',path);
      if(destination&&destination!==path) run(async()=>{await call('move',{path,destination},'POST');await list(current);});
    }),button('Delete',()=>{if(confirm('Delete '+path+' and any contents?'))
      run(async()=>{await call('delete',{path},'POST');await list(current);});
    }));
  }
  $('filter').oninput();
  if(result.truncated) $('notice').textContent='Showing the first 256 entries.';
  else if(!result.items.length) $('notice').textContent='This folder is empty.';
}
async function projectInfo(){
  const p=await (await call('project')).json();
  mode=p.mode;approved=p.standalone;
  $('mode').textContent=mode==='storage'?'Storage mode':mode==='integrated'?'Integrated mode':mode+'…';
  $('serialControls').hidden=!p.sketch||!['integrated','starting'].includes(mode);
  $('apps').hidden=!!p.sketch;
  $('projectHelp').hidden=!!p.sketch;
  $('running').textContent=p.sketch?p.sketch+' · '+(p.name?'Core 1 · '+p.ticks+' loops':'Ready to start'):p.name?p.name+' · Core 1 · '+p.ticks+' samples':'Storage services online. No integrated project is running.';
  $('live').href='http://'+location.hostname+':8080/';
  $('terminal').textContent=p.log||'Waiting for project output.';
  $('terminal').scrollTop=$('terminal').scrollHeight;
  $('standalone').title=approved?'Stop the project and unplug storage first.':'Launch a trusted app once from the USB installer first.';
}
function changeMode(args){
  run(async()=>{
    $('modeNote').textContent='';
    try{
      await call('project',args,'POST');
      if(args.action==='standalone'){
        leaving=true;
        $('modeNote').textContent='Standalone selected. Use the project return action or USB installer to restore the dashboard.';
        return;
      }
      await new Promise(resolve=>setTimeout(resolve,200));await status();
      if(args.action==='read'){$('console').open=true;$('modeNote').textContent='Read requested. See the console for the checksum.';}
    }catch(e){$('modeNote').textContent=e.message;}
  });
}
$('start').onclick=()=>changeMode({action:'start'});
$('stop').onclick=()=>changeMode({action:'stop'});
$('apps').onclick=()=>run(()=>list('/apps'));
$('standalone').onclick=()=>{
  if(confirm('Start the USB-approved slot 1 image? Unplug all storage first. The dashboard will stop until you return to Storage OS.'))changeMode({action:'standalone'});
};
$('send').onclick=()=>run(async()=>{
  const line=$('command').value;
  if(!line)return;
  try{
    await call('project',{action:'input'},'POST',line);
    $('command').value='';$('serialNote').textContent='Line queued.';
  }catch(e){$('serialNote').textContent=e.message;}
});
$('command').onkeydown=e=>{if(e.key==='Enter')$('send').click();};
const capacity=bytes=>bytes>=1073741824?(bytes/1073741824).toFixed(2)+' GiB':mib(bytes);
function driveDetails(s){
  $('drive').hidden=!s.mounted;
  if(!s.mounted){$('driveStats').replaceChildren();return;}
  $('driveTitle').textContent=s.format+' · '+(s.model||'USB mass storage');
  const metrics=[['Manufacturer',s.manufacturer||'Not reported'],['USB VID : PID',s.usbId],
    ['Physical device',capacity(s.deviceBytes)],['Mounted volume',capacity(s.capacity)],
    ['Free space',s.readOnly&&!s.writeCapable?'Unknown':capacity(s.free)],['Sector size',s.sectorBytes+' B'],
    ['Cluster size',s.clusterBytes+' B'],['Start sector',s.startSector],
    ['Dashboard access',s.writable?'Read and write':'Read only']];
  if(s.usbDiagnostics)metrics.push(['USB startup',s.usbDiagnostics]);
  if(s.layout)metrics.push(['Partition map · type @ start + sectors',s.layout]);
  $('driveStats').replaceChildren(...metrics.map(([key,val])=>{
    const box=document.createElement('div'),k=document.createElement('dt'),v=document.createElement('dd');
    k.textContent=key;v.textContent=val;box.append(k,v);return box;
  }));
  const linux=/\b83 @ (\d+) \+ (\d+)/.exec(s.layout||'');
  $('volumeWarning').textContent=s.format==='NTFS workspace (exFAT)'?
    'Inside HUBSTORE.IMG. Eject and reconnect to browse the original NTFS files.':
    s.format==='NTFS'?'Ordinary NTFS files are read-only. Open a prepared workspace over COM in the installer.':
    linux&&Number(linux[1])!==s.startSector?
    'Linux partition · '+capacity(Number(linux[2])*512)+' · not mounted. Type 83 does not identify a filesystem. Inspect with LINUX SECTOR 0 over COM.':
    s.deviceBytes&&s.capacity<s.deviceBytes*.8?
    'Only part of this device is mounted. Check the volume before enabling writes.':'';
}
async function status(){
  const s=await(await call('stats')).json();
  const oldMode=mode;
  guest=!!s.guest;
  $('projects').hidden=guest;
  if(!guest)await projectInfo();
  const transition=mounted!==s.mounted||readOnly!==s.readOnly||generation!==s.generation||writable!==s.writable;
  generation=s.generation;writable=s.writable;
  readOnly=s.readOnly; station=s.station;
  mounted=s.mounted; otaState=s.ota; $('firmware').hidden=station||otaState==='disabled';
  driveDetails(s);
  $('state').textContent=mounted?s.format+' · '+(readOnly?capacity(s.capacity):capacity(s.free)+' free of '+capacity(s.capacity)):({
    waiting:'Waiting for USB storage',ejected:'Drive ejected',disconnected:'USB disconnected',
    device_not_ready:'USB adapter detected. Disk is not ready.',
    mount_failed:'Could not mount USB storage',fault:'USB host error',mounting:'Mounting USB storage'
  }[s.usbState]||'No USB volume mounted');
  $('panel').hidden=false;$('login').hidden=true;
  $('identity').textContent=(s.guest?'Guest':s.login)+' · '+s.ip;
  $('otherDrive').hidden=s.guest||!station;
  $('logout').hidden=s.guest;
  $('access').textContent=writable?'File management':'Read only';
  $('files').hidden=!mounted;$('empty').hidden=mounted;
  $('emptyTitle').textContent=$('state').textContent;
  $('hint').textContent=s.usbState==='ejected'?'Safe to unplug the drive.':
    (s.usbState==='device_not_ready'||s.usbState==='mount_failed')&&s.usbIssue?s.usbIssue:
    s.usbState==='device_not_ready'?'Check the enclosure and its power supply.':
    s.usbState==='mount_failed'?'Check the filesystem. Use FAT, or compatible NTFS, exFAT or ext4.':
    s.usbState==='mounting'?'Waiting for the drive to become ready.':
    'No USB storage detected. Use native USB for data and COM for power. For hard disks, use a separately powered enclosure.';
  if(!mounted&&s.usbDiagnostics)$('hint').textContent+=' · '+s.usbDiagnostics;
  $('actions').hidden=$('eject').hidden=guest;
  $('mkdir').hidden=$('uploads').hidden=$('moves').hidden=$('deletes').hidden=!writable;
  $('permission').textContent=mounted&&!guest&&!writable&&s.writeCapable?'To enable writes for this mount, send WRITE ON over COM at 115200 baud.':'';
  document.title=s.device+' | Storage Hub';
  const metrics=[['Login ID',s.login],['IP address',s.ip],['Local address',s.station?s.device+'.local':s.device],['Storage CPU',s.cpuMHz+' MHz'],['Flash',mib(s.flash)],['Free internal heap',s.heap.toLocaleString()+' B'],
    ['Largest heap block',s.largestHeap.toLocaleString()+' B'],['Free PSRAM',mib(s.freePsram)+' of '+mib(s.psram)],
    ['Largest PSRAM block',mib(s.largestPsram)],['Cached / dirty pages',s.pages+' / '+s.dirty],
    ['Cache hits / misses',s.hits+' / '+s.misses],['Boot slot',s.slot],['Firmware update',s.ota],['Uptime',s.uptime+' s'],
    ['Reset reason',s.resetReason]];
  $('stats').replaceChildren(...metrics.map(([label,value])=>{
    const d=document.createElement('div'), t=document.createElement('dt'), v=document.createElement('dd');
    t.textContent=label;v.textContent=value;d.append(t,v);return d;
  }));
  if(!mounted){current='/';listed=false;$('rows').replaceChildren();$('path').textContent='/';}
  if(transition){$('notice').textContent='';$('filter').value='';if(mounted) await list('/');}
  else if(mounted&&oldMode!==mode)await list(current);
}
async function run(action,showError=true){
  if(busy) return;
  busy=true;controls();
  if(showError) $('notice').textContent='';
  try{await action();}
  catch(error){
    if($('panel').hidden&&$('login').hidden)signedOut('Board unavailable. Reload to try again.');
    $('notice').textContent=error.message;
    if(!showError) $('state').textContent='Could not refresh status';
  }
  finally{busy=false;controls();}
}
$('refresh').addEventListener('click',()=>run(async()=>{await status();if(mounted&&!listed) await list('/');else if(mounted) await list(current);}));
$('up').addEventListener('click',()=>run(()=>list(current.slice(0,current.lastIndexOf('/'))||'/')));
$('mkdir').addEventListener('click',()=>{const name=prompt('Folder name');if(name)run(async()=>{
  await call('mkdir',{path:pathTo(name)},'POST');await list(current);
});});
$('eject').addEventListener('click',()=>run(async()=>{
  const response=await call('eject',{},'POST');await status();$('notice').textContent=await response.text();
}));
window.addEventListener('beforeunload',e=>{if(transfer){e.preventDefault();e.returnValue=true;}});
function batch(items,operation){
  if(!items.length)return;
  run(async()=>{
    transfer=true;
    const progress=$('progress');progress.hidden=false;progress.max=items.length;progress.value=0;
    let error;
    try{
      for(const item of items){
        $('notice').textContent='Processing '+(progress.value+1)+' of '+items.length;
        await operation(item);progress.value++;
      }
    }catch(e){error=e;}
    finally{transfer=false;progress.hidden=true;}
    if(!$('panel').hidden&&mounted)await list(current);
    $('notice').textContent=progress.value+' of '+items.length+' completed.'+(error?' '+error.message:'');
  });
}
$('upload').onclick=()=>{
  const files=[...$('file').files];
  if(!files.length){$('notice').textContent='Choose files first.';return;}
  $('file').value='';
  batch(files,file=>call('upload',{path:pathTo(file.name)},'PUT',file));
};
$('all').onchange=()=>{
  for(const box of $('rows').querySelectorAll('tr:not([hidden]) input'))box.checked=$('all').checked;
  controls();
};
$('deletes').onclick=()=>{
  const items=chosen();
  if(confirm('Permanently delete '+items.length+' selected entries and their contents?'))
    batch(items,i=>call('delete',{path:pathTo(i.value)},'POST'));
};
$('moves').onclick=()=>{
  const target=prompt('Existing destination folder, starting with /');
  if(target&&target.startsWith('/'))batch(chosen(),i=>call('move',{path:pathTo(i.value),destination:target.replace(/\/+$/,'')+'/'+i.value},'POST'));
};
$('downloads').onclick=()=>batch(chosen(),async i=>{
  const blob=await(await call('download',{path:pathTo(i.value)})).blob();
  const a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download=i.value;
  a.click();setTimeout(()=>URL.revokeObjectURL(a.href),30000);
});
$('stage').addEventListener('click',()=>run(async()=>{
  const image=$('image').files[0], signature=$('signature').value.trim();
  const statusText=$('firmware-status');
  if(!image||!signature){statusText.textContent='Choose an application image and enter its signature.';return;}
  statusText.textContent='Staging image…';
  try{
    const response=await fetch(url('firmware'),{method:'PUT',body:image,
      headers:{'X-Storage-Request':'1','X-Firmware-Signature':signature}});
    const message=await response.text();
    if(!response.ok) throw Error(message);
    statusText.textContent=message; otaState='ready_to_boot';
  }catch(error){statusText.textContent=error.message;}
}));
$('boot').addEventListener('click',()=>{
  if(!confirm('Eject USB and boot the staged firmware?')) return;
  run(async()=>{
    try{$('firmware-status').textContent=await (await call('firmware/boot',{},'POST')).text();}
    catch(error){$('firmware-status').textContent=error.message;}
  });
});
controls();
run(status,false);
setInterval(()=>{if(!document.hidden&&!$('panel').hidden&&!guest&&!leaving&&$('console').open)run(projectInfo,false);},1000);
setInterval(()=>{if(!document.hidden&&!$('panel').hidden&&!leaving)run(status,false);},4000);
</script></body></html>)HTML";
