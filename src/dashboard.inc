static const char dashboard[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32-S3 Storage Hub</title>
<style>
:root{color-scheme:light dark;font:16px system-ui,sans-serif;--line:#83939755;--accent:#008b80}
body{max-width:940px;margin:auto;padding:28px 18px}header,section{padding:16px 0;border-bottom:1px solid var(--line)}
h1,h2{margin:.15em 0 .65em}h1{font-size:1.9rem}h2{font-size:1.2rem}
dl{display:grid;grid-template-columns:repeat(auto-fit,minmax(175px,1fr));gap:10px;margin:0}
dl div{border:1px solid var(--line);padding:12px;border-radius:8px}dd{margin:4px 0 0;font-weight:600}
.toolbar{display:flex;flex-wrap:wrap;align-items:center;gap:8px;margin:12px 0}
button,input{font:inherit;padding:.4rem .6rem}button{cursor:pointer;border:1px solid var(--line);border-radius:5px}
a{color:inherit;text-decoration-color:var(--accent)}:focus-visible{outline:2px solid var(--accent);outline-offset:3px}
table{border-collapse:collapse;width:100%;text-align:left}td,th{padding:8px;border-bottom:1px solid var(--line)}
td:first-child{overflow-wrap:anywhere}.actions{white-space:nowrap}.actions button{margin:2px}
#notice{min-height:1.5em}progress{min-width:130px}input[type=file]{max-width:100%}
@media(max-width:520px){td,th{padding:5px}.actions{white-space:normal}}
</style></head><body>
<header><h1>ESP32-S3 Storage Hub</h1><p id="state" aria-live="polite">Checking storage…</p></header>
<main>
<section><h2>System</h2><dl id="stats"></dl></section>
<section><h2>USB files</h2><div class="toolbar">
<button id="up" type="button">Parent folder</button><button id="refresh" type="button">Refresh</button>
<button id="mkdir" type="button">New folder</button><button id="eject" type="button">Eject USB</button>
</div><div class="toolbar"><label for="file">Upload file</label><input id="file" type="file">
<button id="upload" type="button">Upload</button><progress id="progress" hidden></progress></div>
<p id="path">/</p><p id="notice" role="status"></p>
<table><thead><tr><th scope="col">Name</th><th scope="col">Size</th><th scope="col">Actions</th></tr></thead><tbody id="rows"></tbody></table>
</section>
<section id="firmware" hidden><h2>Signed firmware update</h2>
<div class="toolbar"><label for="image">Application image</label><input id="image" type="file" accept=".bin">
<label for="signature">Base64 signature</label><input id="signature" type="text" maxlength="108" autocomplete="off">
<button id="stage" type="button">Stage image</button><button id="boot" type="button">Activate and reboot</button>
</div><p id="firmware-status" role="status"></p></section>
</main>
<script>
const $=id=>document.getElementById(id);
let current='/', mounted=false, readOnly=false, station=false, busy=false, listed=false, otaState='disabled';
const pathTo=name=>current==='/'?'/'+name:current+'/'+name;
const url=(name,args={})=>{const query=new URLSearchParams(args).toString();return '/api/'+name+(query?'?'+query:'');};
const mib=bytes=>(bytes/1048576).toFixed(1)+' MiB';
function controls(){
  for(const id of ['mkdir','eject','upload','file']) $(id).disabled=busy||!mounted||station||(readOnly&&id!=='eject');
  $('stage').disabled=busy||otaState==='ready_to_boot'; $('boot').disabled=busy||otaState!=='ready_to_boot';
  $('up').disabled=busy||current==='/'; $('refresh').disabled=busy;
  for(const button of $('rows').querySelectorAll('button')) button.disabled=busy;
}
async function call(name,args={},method='GET',body){
  const headers=method==='GET'?{}:{'X-Storage-Request':'1'};
  const response=await fetch(url(name,args),{method,headers,body,cache:'no-store'});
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
  current=folder; listed=true; $('path').textContent=current; $('rows').replaceChildren();
  for(const item of result.items){
    const path=pathTo(item.name), row=$('rows').insertRow();
    const name=row.insertCell(), size=row.insertCell(), actions=row.insertCell();
    actions.className='actions';
    size.textContent=item.directory?'Folder':item.size.toLocaleString()+' B';
    if(item.directory) name.append(button(item.name,()=>run(()=>list(path))));
    else{
      const link=document.createElement('a'); link.href=url('download',{path});
      link.download=item.name; link.textContent=item.name; name.append(link);
    }
    if(!readOnly&&!station) actions.append(button('Move',()=>{const destination=prompt('New absolute path',path);
      if(destination&&destination!==path) run(async()=>{await call('move',{path,destination},'POST');await list(current);});
    }),button('Delete',()=>{if(confirm('Delete '+path+' and any contents?'))
      run(async()=>{await call('delete',{path},'POST');await list(current);});
    }));
  }
  if(result.truncated) $('notice').textContent='Showing the first 256 entries.';
  else if(!result.items.length) $('notice').textContent='This folder is empty.';
}
async function status(){
  const s=await(await call('stats')).json();
  const transition=mounted!==s.mounted||readOnly!==s.readOnly;
  readOnly=s.readOnly; station=s.station;
  mounted=s.mounted; otaState=s.ota; $('firmware').hidden=station||otaState==='disabled';
  $('state').textContent=mounted?(readOnly?'NTFS - Read only - '+mib(s.capacity):station?'FAT - Read only':s.capacity?mib(s.free)+' free of '+mib(s.capacity):'USB mounted'):({
    waiting:'Waiting for USB storage',ejected:'Drive ejected',disconnected:'USB disconnected',
    device_not_ready:'USB adapter detected. Disk is not ready.',
    mount_failed:'Could not mount USB storage',fault:'USB host error',mounting:'Mounting USB storage'
  }[s.usbState]||'No USB volume mounted');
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
  if(transition&&mounted) await list('/');
}
async function run(action,showError=true){
  if(busy) return;
  busy=true;controls();
  if(showError) $('notice').textContent='';
  try{await action();}
  catch(error){$('notice').textContent=error.message; if(!showError) $('state').textContent='Could not refresh status';}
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
$('upload').addEventListener('click',()=>{const file=$('file').files[0];
  if(!file){$('notice').textContent='Choose a file first.';return;}
  run(async()=>{$('progress').hidden=false;
    try{await call('upload',{path:pathTo(file.name)},'PUT',file);$('file').value='';await list(current);}
    finally{$('progress').hidden=true;}
  });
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
setInterval(()=>{if(!document.hidden)run(status,false);},5000);
</script></body></html>)HTML";
