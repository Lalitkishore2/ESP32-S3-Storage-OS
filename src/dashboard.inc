static const char dashboard[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32-S3 Storage Hub</title>
<style>
*{box-sizing:border-box}
[hidden]{display:none!important}
:root{font:15px/1.5 "Segoe UI",system-ui,sans-serif;color:#172b39;background:#f3f6f8;--ink:#102a39;--accent:#006c60;--line:#dbe4e8;--muted:#506679;--pale:#e5f5ef;accent-color:var(--accent)}
body,h1,h2,h3,p,figure,dl,dd{margin:0}
body{overflow-wrap:anywhere}
a{color:var(--accent);text-underline-offset:3px}
button,input{font:inherit;color:inherit;min-width:0;max-width:100%;border-radius:9px;border:1px solid #c6d4dc;background:white;padding:9px 13px;min-height:40px}
button,summary{font-weight:600;cursor:pointer}
button{font-size:14px;box-shadow:0 1px 2px #112d4010}
button:hover:enabled{border-color:#679696;background:#f2faf8}
.primary,.primary:hover:enabled{color:white;background:var(--accent);border-color:var(--accent)}
.primary:hover:enabled{background:#00584e}
button:disabled,input:disabled{opacity:.52;cursor:default;box-shadow:none}
:focus-visible{outline:3px solid #26a891;outline-offset:3px}
input[type=checkbox]{width:17px;height:17px;min-height:0;vertical-align:middle;margin:0 8px 0 0;flex:none}
input::file-selector-button{border:0;border-radius:5px;background:#eaf0f4;color:var(--ink);font:600 13px system-ui;padding:7px 9px;margin-right:10px;cursor:pointer}
p,small,dt,th{color:var(--muted);font-size:14px}
h1,h2,h3{line-height:1.2;letter-spacing:-.035em}
h1{font-size:clamp(25px,4vw,33px);font-weight:700}
h2{font-size:20px}
header,.brand,.row,.toolbar{display:flex;align-items:center;gap:10px;flex-wrap:wrap}
header,.row{justify-content:space-between}
header{padding:18px 0 24px}
.brand{font-size:21px;font-weight:730;letter-spacing:-.055em;line-height:1.1;color:var(--ink)}
.mark{display:inline-block;width:34px;height:34px;border-radius:10px;background:var(--accent);position:relative;flex:none}
.mark:before,.mark:after{content:"";position:absolute;left:7px;top:9px;width:20px;height:6px;border-radius:2px;background:radial-gradient(circle at 16px 3px,#006c60 1px,transparent 1.4px),white}
.mark:after{top:18px;background-color:#87f4ce}
.card,section,details,form#login{background:white;border:1px solid var(--line);border-radius:16px;box-shadow:0 3px 10px #143b5105}
progress{accent-color:var(--accent);max-width:100%}
@media(max-width:560px){button,input{min-height:44px}input{font-size:16px}header{padding:12px 0 18px}.brand{font-size:19px}}
body{max-width:1240px;margin:auto;padding:8px 28px 42px}
#login{max-width:420px;margin:9vh auto;padding:34px}
#login h1{margin:32px 0 4px}
#login label{display:block;font-weight:600;margin:18px 0 6px}
#login input,#submit{width:100%}
#login .toolbar{flex-wrap:nowrap}
#show{flex:none;min-width:70px}
#submit{margin:20px 0 12px}
#login p:last-child{font-size:13px}
#error,#notice[data-error],#modeNote{color:#a22e24}
#identity,#otherDrive{font-size:14px}#identity{font-weight:600}
#panel{display:grid;grid-template-columns:minmax(0,1fr) minmax(310px,32%);gap:18px;align-items:start}
#panel>*{min-width:0}
header,.overview,#firmware,#board{grid-column:1/-1}
header{padding-bottom:4px}
.overview{padding:25px 28px;border-radius:18px;color:white;background:radial-gradient(ellipse at 105% 130%,#146760,transparent 56%),#102c3b;display:grid;grid-template-columns:1fr minmax(190px,30%);align-items:center;gap:20px}
.overview small{display:flex;align-items:center;gap:8px;color:#a5e7d9;text-transform:uppercase;font-size:11px;font-weight:700;letter-spacing:.15em;margin-bottom:8px}
.overview small:before{content:"";width:7px;height:7px;border-radius:50%;background:#56e6b9}
#state{color:#cedde5;margin-top:7px}
#access,#mode{font-weight:650;font-size:12px;padding:5px 10px;border-radius:7px;background:var(--pale);color:#066052}
#access{background:#ffffff1a;color:#efffff;border:1px solid #ffffff36}
#access[data-write]{background:#b1f8dc;color:#0c4637}
.usage{text-align:right}
#usage{display:block;width:100%;height:8px;border:0;margin-top:18px;border-radius:10px;overflow:hidden;background:#ffffff30}
#usage::-webkit-progress-bar{background:transparent}
#usage::-webkit-progress-value{background:#6be4bc;border-radius:8px}
#used{margin-top:7px;color:#e0f3f0;font-size:13px}
section,details{padding:22px}
aside{min-width:0;display:grid;gap:16px}
#projects h2,.library h2{font-size:20px}
#projects .toolbar{margin:16px 0 0}
#projects p{margin-top:9px}
#projects a{font-size:14px}
#console{border:0;border-top:1px solid var(--line);border-radius:0;padding:16px 0 0;margin:18px 0 0;box-shadow:none}
#console p{font-size:13px}#command{flex:1 1 125px}
#terminal{background:#102a39;color:#b8fadc;padding:14px;font:13px/1.65 Consolas,monospace;border-radius:10px;white-space:pre-wrap;overflow-wrap:anywhere;max-height:250px;overflow:auto}
#console,#projects,#drive{min-width:0}
summary{font-size:16px}summary::marker{color:var(--accent)}
dl{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(180px,100%),1fr));gap:12px 20px;margin-top:14px}
dl div{border-top:1px solid var(--line);padding-top:10px;min-width:0}
dd{font-weight:600;margin-top:3px}
#driveStats{display:block}#driveStats div{display:flex;align-items:baseline;justify-content:space-between;gap:16px;padding:8px 0}
#driveStats dt,#driveStats dd{font-size:13px}#driveStats dd{text-align:right;max-width:60%}
#volumeWarning{color:#914705}
#notice:not(:empty),#error:not(:empty){padding:10px 12px;background:#f1f6f8;border-radius:8px;margin-top:12px}
#empty{text-align:center;background:#f7fafb;border:1px dashed #ccdbe1;margin-top:18px;padding:54px 16px;border-radius:12px}
#empty svg{width:62px;color:#227668;margin-bottom:10px}
#hint{max-width:440px;margin:9px auto 0}
#files>.toolbar,#firmware .toolbar{margin:16px 0 10px;gap:8px}
#filter{flex:1 1 145px;width:100%}
#file{flex:1 1 172px;padding:5px;font-size:14px}
#uploads label{font-size:14px;font-weight:600}
#permission,#count{font-size:13px;color:var(--muted)}
#path{font:600 14px/1.5 Consolas,monospace;padding:10px 13px;background:#f0f5f7;border-radius:8px;margin:16px 0 0;color:var(--ink)}
#batch label{font-size:14px;margin-right:auto}
#batch button,#rows button{padding:6px 9px;min-height:33px}
#deletes:enabled,.actions button:last-child:not(:first-child){color:#a13129}
table{width:100%;border-collapse:collapse;table-layout:fixed;text-align:left}
td,th{padding:12px 5px;border-bottom:1px solid var(--line);overflow-wrap:anywhere}
td{font-size:14px}td:nth-child(2){color:var(--muted);font-size:13px}
th{font-size:12px;text-transform:uppercase;letter-spacing:.06em}
th:nth-child(2){width:19%}th:last-child{width:34%}
td:last-child,th:last-child{text-align:right}
#rows a{font-weight:600;text-decoration:none}#rows a:hover{text-decoration:underline}
#rows td:first-child button:before,#rows a:before{content:"";display:inline-block;width:17px;height:14px;margin-right:8px;vertical-align:-1px;background:#de9b2b;clip-path:polygon(0 0,40% 0,53% 19%,100% 19%,100% 100%,0 100%)}
#rows a:before{width:12px;height:15px;background:#6293af;clip-path:polygon(0 0,62% 0,62% 30%,100% 30%,100% 100%,0 100%)}
#jump{display:none}
#rows tr:hover,#rows tr:has(:checked){background:#f4faf8}
#rows td:first-child button{border:0;color:var(--accent);box-shadow:none;text-align:left;max-width:calc(100% - 26px)}
.actions button{margin:2px}
#noResults{padding:22px 5px;text-align:center}
@media(max-width:980px){#panel{grid-template-columns:minmax(0,1fr)}aside{grid-template-columns:repeat(auto-fit,minmax(min(315px,100%),1fr));align-items:start}}
@media(max-width:630px){body{padding:6px 12px 26px}#panel{gap:12px}header .toolbar{width:100%;gap:8px;justify-content:space-between}#otherDrive,#identity{font-size:13px}.overview{grid-template-columns:1fr;padding:20px}.usage{text-align:left}section,details,#login{padding:16px}#batch button,#rows button{min-height:40px}thead{display:none}tr{display:grid;grid-template-columns:minmax(0,1fr) auto;align-items:center;border-bottom:1px solid var(--line);padding:8px 0}td{border:0;padding:5px 0}.actions{grid-column:1/-1}.actions:empty{display:none}td:nth-child(2){max-width:90px}#uploads label{width:100%}#permission{font-size:13px}}
@media(max-width:980px){
 #jump{display:flex;gap:20px;align-items:center;font-size:14px;font-weight:600;padding:0 4px}
 #jump a{text-decoration:none}
 #jump a:last-child{margin-left:auto}
}
@media(max-width:630px){
 .overview{gap:10px;padding:16px}
 .usage{display:flex;align-items:center;gap:12px}
 #used{font-size:12px;white-space:nowrap;margin:0}
 #usage{margin:0;flex:1}
 #files>.toolbar:first-child{display:grid;grid-template-columns:1fr 1fr}
 #filter{grid-column:1/-1}
 #uploads label{display:none}
 #batch label{flex:1 0 55%}#count{order:-1}
}
/* Keep view preferences local to the browser. */
#batch:has(#downloads:disabled):has(#count:empty) button{display:none}
#library .row{gap:8px}
#library h2{margin-right:auto}
#library .row button{min-height:36px;padding:6px 12px}
#files.tiles thead{display:none}
#files.tiles #rows{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(205px,100%),1fr));gap:10px}
#files.tiles tr{display:flex;flex-direction:column;align-items:stretch;padding:12px;border:1px solid var(--line);border-radius:12px}
#files.tiles td{display:block;border:0;padding:4px}
#files.tiles .actions{margin-top:auto;text-align:left}
#files.tiles .actions:empty{display:none}
#files.tiles td:nth-child(2){max-width:none}
#files.tiles td:first-child button{padding-left:0}
:root:not(.light){color-scheme:dark;background:#12100e;color:#f5f5f4;--ink:#faf7f4;--accent:#ff995e;--line:#39332e;--muted:#c2bab3;--pale:#40281c}
:root:not(.light) :is(section,details,form#login){background:#1c1917;box-shadow:none}
:root:not(.light) :is(button,input){background:#26221f;border-color:#4a423c}
:root:not(.light) button:hover:enabled{background:#38302a;border-color:#c67446}
:root:not(.light) .primary{background:#f97b34;border-color:#f97b34;color:#221309}
:root:not(.light) .primary:hover:enabled{background:#ff995e}
:root:not(.light) .mark{background:#ea580c}
:root:not(.light) .mark:after{background-color:#ffd2af}
:root:not(.light) .overview{background:linear-gradient(110deg,#231e1a,#3b2519);border:1px solid #503423}
:root:not(.light) :is(.overview small,#mode,#empty svg,#volumeWarning){color:#ffb585}
:root:not(.light) :is(#state,#used){color:#e5dcd4}
:root:not(.light) #usage::-webkit-progress-value{background:#fb923c}
:root:not(.light) :is(#empty,#path,#notice:not(:empty),#error:not(:empty)){background:#28231f;border-color:#4a423c}
:root:not(.light) #rows tr:is(:hover,:has(:checked)){background:#35271e}
:root:not(.light) #rows td:first-child button{background:transparent}
:root:not(.light) :is(#deletes:enabled,.actions button:last-child:not(:first-child),#error,#notice[data-error],#modeNote){color:#ffa197}
:root:not(.light) input::file-selector-button{background:#403730}
:root:not(.light) #terminal{background:#100f0e}
</style></head><body>
<p id="connecting" role="status">Connecting to Storage OS…</p>
<form id="login" hidden>
<div class="brand"><span class="mark" aria-hidden="true"></span>Storage OS</div><h1>Sign in</h1><p id="destination"></p>
<label for="user">Board login ID</label><input id="user" required maxlength="20" autocomplete="username" autocapitalize="none" spellcheck="false">
<label for="password">Dashboard password</label><div class="toolbar">
<input type="password" id="password" required maxlength="63" autocomplete="current-password">
<button type="button" id="show" aria-controls="password">Show</button></div>
<p id="error" role="alert"></p><button id="submit" class="primary" type="submit">Sign in</button>
<p>Use a trusted network. This HTTP connection is unencrypted.</p>
</form>
<main id="panel" hidden>
<header><div class="brand"><span class="mark" aria-hidden="true"></span>Storage OS</div><div class="toolbar"><span id="identity"></span>
<a id="otherDrive" href="http://storage.local/" target="_blank" rel="noopener noreferrer" hidden>Open another board ↗</a>
<button id="theme" type="button">Light theme</button><button id="logout">Sign out</button></div></header>
<div class="overview"><div><small id="connection">ESP32-S3</small><h1>USB storage</h1><p id="state" aria-live="polite">Checking storage…</p></div>
<div class="usage"><span id="access"></span><progress id="usage" aria-label="Space used" max="100" hidden></progress><p id="used"></p></div></div>
<nav id="jump" aria-label="Dashboard sections"><a href="#library">Files</a><a id="jumpProject" href="#projects">Projects</a><a href="#board">Board details</a></nav>
<section id="library" class="library"><div class="row"><h2>Files</h2><button id="layout" type="button" hidden>Tile view</button><button id="refresh" type="button">Refresh</button></div>
<p id="notice" role="status"></p>
<div id="empty"><svg viewBox="0 0 48 48" fill="none" stroke="currentColor" stroke-width="2" aria-hidden="true"><rect x="6" y="20" width="36" height="18" rx="5"/><path d="M6 24 12 11Q13 9 16 9H32Q35 9 36 11L42 24M13 29H24M33 29H36"/></svg>
<h2 id="emptyTitle"></h2><p id="hint"></p></div>
<div id="files" hidden>
<div class="toolbar"><button id="up" type="button">Parent folder</button>
<button id="writeMode" type="button" hidden>Enable writes</button>
<button id="workspace" type="button" hidden>Open NTFS workspace</button>
<button id="mkdir" type="button">New folder</button><button id="eject" type="button">Eject USB</button>
<input type="search" id="filter" aria-label="Filter files" placeholder="Filter this folder"></div>
<div class="toolbar" id="uploads"><label for="file">Upload file</label><input id="file" type="file" multiple>
<button id="upload" type="button" class="primary">Upload</button><progress id="progress" hidden></progress></div>
<p id="permission"></p><p id="path">/</p>
<div class="toolbar" id="batch"><label><input type="checkbox" id="all">Select visible</label>
<button id="downloads">Download</button><button id="moves">Move</button><button id="deletes">Delete</button>
<span id="count"></span></div>
<table><thead><tr><th scope="col">Name</th><th scope="col">Size</th><th scope="col" id="actions">Actions</th></tr></thead><tbody id="rows"></tbody></table><p id="noResults" hidden>No matching files.</p>
</div></section>
<aside>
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
<details id="drive" hidden><summary id="driveTitle">Drive details</summary><dl id="driveStats"></dl>
<p id="volumeWarning"></p></details>
</aside>
<details id="board"><summary>Board details &amp; performance</summary><dl id="stats"></dl></details>
<section id="firmware" hidden><h2>Signed firmware update</h2>
<div class="toolbar"><label for="image">Application image</label><input id="image" type="file" accept=".bin">
<label for="signature">Base64 signature</label><input id="signature" type="text" maxlength="108" autocomplete="off">
<button id="stage" type="button">Stage image</button><button id="boot" type="button">Activate and reboot</button>
</div><p id="firmware-status" role="status"></p></section>
</main>
<script>
const $=id=>document.getElementById(id);
$('jump').onclick=e=>{
  const link=e.target.closest('a');
  if(!link)return;
  e.preventDefault();
  const target=$(link.hash.slice(1));
  if(target.tagName==='DETAILS')target.open=true;
  target.scrollIntoView();
};
let polling=null, nextStatus=0, lastMode='', lastDrive='';
function clearListing(folder='/'){
  $('workspace').hidden=true;
  current=folder; listed=false;
  $('path').textContent=folder;$('file').value='';$('filter').value='';
  $('all').checked=false;$('rows').replaceChildren();$('noResults').hidden=true;
}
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
  $('connecting').hidden=true;
  clearListing();lastDrive='';writable=false;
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
function preference(id,key,target,style,on,off){
  function apply(enabled){
    target.classList.toggle(style,enabled);
    $(id).textContent=enabled?off:on;
  }
  try{apply(localStorage.getItem(key)==='1')}catch{apply(false)}
  $(id).onclick=()=>{
    const enabled=!target.classList.contains(style);
    apply(enabled);
    try{localStorage.setItem(key,enabled?'1':'0')}catch{}
  };
}
preference('theme','hub.light',document.documentElement,'light','Light theme','Dark theme');
preference('layout','hub.tiles',$('files'),'tiles','Tile view','List view');
$('filter').oninput=()=>{
  const value=$('filter').value.toLowerCase();
  for(const row of $('rows').rows)row.hidden=!row.cells[0].textContent.toLowerCase().includes(value);
  $('noResults').hidden=!value||!!$('rows').querySelector('tr:not([hidden])');
  $('all').checked=false;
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
  $('layout').hidden=!mounted||!listed;
  $('count').textContent=items.length?items.length+' selected':'';
  $('downloads').disabled=busy||!items.length||items.some(i=>i.dataset.folder==='true');
  $('moves').disabled=$('deletes').disabled=busy||!items.length||!writable;
  $('send').disabled=busy;$('logout').disabled=busy;
  $('writeMode').disabled=busy||!mounted||guest;
  $('workspace').disabled=busy||!mounted||guest||!idle;
  for(const id of ['mkdir','eject','upload','file']) $(id).disabled=busy||!mounted||guest||((!writable||!listed)&&id!=='eject');
  $('stage').disabled=busy||otaState==='ready_to_boot'; $('boot').disabled=busy||otaState!=='ready_to_boot';
  $('up').disabled=busy||current==='/'; $('refresh').disabled=busy;
  $('rows').inert=busy;
}
async function call(name,args={},method='GET',body){
  const headers=method==='GET'?{}:{'X-Storage-Request':'1'};
  if(method!=='GET')headers['X-Storage-Generation']=String(generation);
  const signal=polling?.signal || (method==='GET'&&['stats','project','list'].includes(name)&&AbortSignal.timeout?AbortSignal.timeout(20000):undefined);
  const response=await fetch(url(name,args),{method,headers,body,cache:'no-store',signal});
  if(signal?.aborted)throw new Error('Request cancelled.');
  if(response.status===401){signedOut();throw Error('Sign in to continue.');}
  if(!response.ok) throw Error(await response.text()||'Request failed');
  return response;
}
function button(label,action){
  const node=document.createElement('button'); node.textContent=label;
  node.addEventListener('click',()=>{if(!busy) action();}); return node;
}
async function list(folder,signal){
  if(!mounted) return;
  const result=await (await call('list',{path:folder})).json();
  if(signal?.aborted)return;
  $('all').checked=false;
  if(current!==folder)$('filter').value='';
  current=folder; listed=true; $('path').textContent=current; $('rows').replaceChildren();
  $('workspace').hidden=!workspaceAllowed || folder!=='/' ||
    !result.items.some(item=>!item.directory && item.name==='HUBSTORE.IMG' && item.size===8396800);
  for(const item of result.items){
    const path=pathTo(item.name), row=$('rows').insertRow();
    const name=row.insertCell(), size=row.insertCell(), actions=row.insertCell();
    const check=document.createElement('input');
    check.type='checkbox';check.dataset.folder=String(item.directory);check.dataset.bytes=String(item.size);check.value=item.name;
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
async function projectInfo(signal){
  const p=await (await call('project')).json();
  if(signal?.aborted)return;
  mode=p.mode;approved=p.standalone;
  $('mode').textContent=mode==='storage'?'Storage mode':mode==='integrated'?'Integrated mode':mode+'…';
  $('serialControls').hidden=!p.sketch||!['integrated','starting'].includes(mode);
  $('apps').hidden=!!p.sketch;
  $('projectHelp').hidden=!!p.sketch;
  $('running').textContent=p.sketch?p.sketch+' · '+(p.name?'Core 1 · '+p.ticks+' loops':'Ready to start'):p.name?p.name+' · Core 1 · '+p.ticks+' samples':'Storage services online. No integrated project is running.';
  $('live').href='http://'+location.hostname+':8080/';
  const terminal=$('terminal'),output=p.log||'Waiting for project output.';
  if(terminal.textContent!==output){
    const follow=terminal.scrollHeight-terminal.scrollTop-terminal.clientHeight<32;
    terminal.textContent=output;
    if(follow)terminal.scrollTop=terminal.scrollHeight;
  }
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
    ['Free space',s.format==='NTFS'||(s.readOnly&&!s.writeCapable)?'Unknown':capacity(s.free)],['Sector size',s.sectorBytes+' B'],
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
    s.format==='NTFS'?(s.writeCapable?'Direct NTFS writes are experimental. Use backed-up media and eject before unplugging.':'Direct NTFS writes are unavailable for this drive.'):
    linux&&Number(linux[1])!==s.startSector?
    'Linux partition · '+capacity(Number(linux[2])*512)+' · not mounted. Type 83 does not identify a filesystem. Inspect with LINUX SECTOR 0 over COM.':
    s.deviceBytes&&s.capacity<s.deviceBytes*.8?
    'Only part of this device is mounted. Check the volume before enabling writes.':'';
}
let workspaceAllowed=false;
async function status(signal,refresh=false){
  const s=await(await call('stats')).json();
  if(signal?.aborted)return;
  guest=!!s.guest;
  $('projects').hidden=$('jumpProject').hidden=guest;
  const changedMedia=mounted!==s.mounted||generation!==s.generation;
  if(changedMedia||readOnly!==s.readOnly||writable!==s.writable){
    clearListing(changedMedia?'/':current);
    $('notice').textContent='';controls();
  }
  generation=s.generation;writable=s.writable;
  readOnly=s.readOnly; station=s.station;
  mounted=s.mounted; otaState=s.ota; $('firmware').hidden=station||otaState==='disabled';
  const key=[s.mounted,s.generation,s.format,s.free,s.capacity,s.writable,s.readOnly,s.usbId,s.layout].join('|');
  if(key!==lastDrive){driveDetails(s);lastDrive=key;}
  $('connection').textContent='ESP32-S3 · '+s.cpuMHz+' MHz';
  const known=mounted&&s.format!=='NTFS'&&s.capacity>0&&(!readOnly||s.writeCapable);
  $('usage').hidden=!known;
  const percent=known?Math.max(0,Math.min(100,100*(1-s.free/s.capacity))):0;
  $('usage').value=percent;
  $('used').textContent=known?percent.toFixed(1)+'% used':'';
  $('state').textContent=mounted?s.format+' · '+(readOnly||s.format==='NTFS'?capacity(s.capacity):capacity(s.free)+' free of '+capacity(s.capacity)):({
    waiting:'Waiting for USB storage',ejected:'Drive ejected',disconnected:'USB disconnected',
    device_not_ready:'USB adapter detected. Disk is not ready.',
    mount_failed:'Could not mount USB storage',fault:'USB host error',mounting:'Mounting USB storage'
  }[s.usbState]||'No USB volume mounted');
  $('connecting').hidden=true;$('panel').hidden=false;$('login').hidden=true;
  $('identity').textContent=(s.guest?'Guest':s.login)+' · '+s.ip;
  $('otherDrive').hidden=s.guest||!station;
  $('logout').hidden=s.guest;
  $('access').textContent=!mounted?'No volume':writable?'Read & write':'Read only';
  $('access').toggleAttribute('data-write',writable);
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
  $('writeMode').hidden=guest||!mounted||!s.writeCapable;
  $('writeMode').textContent=writable?'Make read-only':'Enable writes';
  workspaceAllowed=!guest&&mounted&&!writable&&s.format==='NTFS'&&!['152d:0578','0bc2:ab24'].includes(s.usbId);
  if(!workspaceAllowed)$('workspace').hidden=true;
  $('permission').textContent=mounted&&!guest&&s.writeCapable?
    (writable?'All signed-in users can edit this drive, even after you sign out. Lock or eject when finished.':'Enable writes to upload, move or delete files.'):'';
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
  if(!guest)await projectInfo(signal);
  if(signal?.aborted)return;
  if(mounted&&(refresh||!listed||lastMode!==mode))await list(current,signal);
  if(!signal?.aborted)lastMode=mode;
}
async function run(action,showError=true){
  if(busy) return;
  polling?.abort();polling=null;
  busy=true;controls();
  if(showError){$('notice').textContent='';$('notice').removeAttribute('data-error');}
  try{await action();}
  catch(error){
    if($('panel').hidden&&$('login').hidden)signedOut('Board unavailable. Reload to try again.');
    $('notice').dataset.error='';$('notice').textContent=error.message;
    if(!showError) $('state').textContent='Could not refresh status';
  }
  finally{busy=false;controls();}
}
$('refresh').addEventListener('click',()=>run(()=>status(undefined,true)));
function setAccess(action){
  if(action==='on'&&!confirm('Allow signed-in users to change files on this drive until disabled, ejected or restarted? Use a trusted network and backed-up media.'))return;
  if(action==='workspace'&&!confirm('Switch to the contents of HUBSTORE.IMG? Eject and reconnect to return to ordinary files.'))return;
  run(async()=>{
    await call('access',{action},'POST');
    await status();
    $('notice').textContent=writable?'Writes enabled.':'Read-only access.';
  });
}
$('writeMode').onclick=()=>setAccess(writable?'off':'on');
$('workspace').onclick=()=>setAccess('workspace');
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
$('downloads').onclick=()=>{
  const items=chosen();
  if(items.reduce((n,i)=>n+Number(i.dataset.bytes),0)>32*1024*1024){
    $('notice').textContent='Batch downloads are limited to 32 MiB. Use individual file links for larger downloads.';return;
  }
  batch(items,async i=>{
  const blob=await(await call('download',{path:pathTo(i.value)})).blob();
  const a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download=i.value;
  a.click();setTimeout(()=>URL.revokeObjectURL(a.href),5000);
  });
};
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
async function poll(){
  if(document.hidden||$('panel').hidden||busy||polling||leaving)return;
  const full=Date.now()>=nextStatus;
  if(!full&&(guest||!$('console').open))return;
  const task=polling=new AbortController();
  const timer=setTimeout(()=>task.abort(),12000);
  try{
    if(full){await status(task.signal);nextStatus=Date.now()+4000;}
    else await projectInfo(task.signal);
  }catch(e){
    if(polling===task)$('connection').textContent='Connection interrupted · retrying';
  }finally{
    clearTimeout(timer);
    if(polling===task){polling=null;controls();}
  }
}
nextStatus=Date.now()+4000;
setInterval(poll,1000);
document.addEventListener('visibilitychange',()=>{nextStatus=0;poll();});
</script></body></html>)HTML";
