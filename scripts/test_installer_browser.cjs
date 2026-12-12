// Browser integration test using a synthetic serial device and the built offline installer.
const {chromium}=require('playwright-core'), assert=require('node:assert/strict');
(async()=>{
const browser=await chromium.launch(process.env.BROWSER_PATH
  ? {executablePath:process.env.BROWSER_PATH}
  : {channel:process.platform==='win32'?'msedge':undefined});
try{
const page=await browser.newPage({viewport:{width:1200,height:900}});
page.on('pageerror',e=>{throw e});
let warning;
page.on('dialog',async d=>{warning=d.message();await d.accept()});
await page.addInitScript(()=>{
  window.sent=[];
  let ctl;
  const reply=s=>ctl.enqueue(new TextEncoder().encode('[NET] '+s+'\n'));
  const port={
   open:async()=>{
    port.readable=new ReadableStream({start(c){ctl=c}});
    port.writable=new WritableStream({write(chunk){
     const line=new TextDecoder().decode(chunk);
     if(line.includes('STATUS'))reply('connecting\n[HUB2] hub-123456789abc hub-123456789abc 192.168.10.10 admin');
     else if(line.startsWith('WRITE WORKSPACE')){window.sent.push(line);reply('ok\n[APP] Workspace opened read-only.')} else if(line.startsWith('WRITE ')){window.sent.push(line);reply('ok\n[APP] Writes '+(line.includes(' ON')?'enabled for this mount.':'disabled.'))}
     else {window.sent.push(line);reply('Settings saved. Restarting.');reply('identity\n[ACCESS] '+(line.startsWith('GUEST')?'guest':'private'));reply('connected\n[HUB2] hub-123456789abc storage-office 192.168.10.10 office')}
    }});
   },close:async()=>{},setSignals:async()=>{}
  };
  Object.defineProperty(navigator,'serial',{value:{requestPort:async()=>port}});
});
await page.goto(require('url').pathToFileURL('installer/dist/index.html').href,{waitUntil:'load'});
await page.waitForSelector('#version:not(:empty)',{timeout:6000});

assert(await page.isDisabled('#flash'));
await page.check('#consent');
assert(await page.isEnabled('#flash'));
await page.setInputFiles('#integrated',{name:'SerialEcho.integrated.bin',mimeType:'application/octet-stream',buffer:Buffer.alloc(100)});
assert.match(await page.innerText('#version'),/SerialEcho/);
assert(await page.isDisabled('#flash'));
await page.setInputFiles('#integrated',[]);
await page.check('#consent');
await page.check('#setup');
await page.fill('#user','-bad');
await page.click('#flash');
assert.match(await page.innerText('#message'),/valid login ID/);
await page.fill('#user','office');
await page.click('#programTab');
assert(await page.isVisible('#restore'));
await page.click('#wifiTab');
for(const id of ['key','keyAgain','admin','adminAgain']){
 const b='[aria-controls="'+id+'"]';
 await page.click(b);assert.equal(await page.getAttribute('#'+id,'type'),'text');
 await page.click(b);assert.equal(await page.getAttribute('#'+id,'type'),'password');
}
await page.fill('#ssid','Test');
await page.fill('#key','sample01');await page.click('#save');
assert.match(await page.innerText('#message'),/Wi-Fi passwords do not match/);
await page.fill('#keyAgain','sample01');
await page.fill('#admin','abc');await page.click('#save');
assert.match(await page.innerText('#message'),/Dashboard passwords do not match/);
await page.fill('#adminAgain','abc');
await page.click('#save');await page.waitForSelector('#open:visible',{timeout:6000});
assert.equal(await page.evaluate(()=>window.sent[0]),'USER\toffice\t0\tTest\tsample01\tabc\n');
await page.click('#save');assert.match(await page.innerText('#message'),/explicitly allow/);await page.check('#guestAccess');await page.click('#save');await page.waitForFunction(()=>window.sent.length===2,null,{timeout:6000});
assert.equal(await page.evaluate(()=>window.sent[1]),'GUEST\toffice\t0\tTest\t\t\n');
assert.match(warning,/login will be OFF/);
await page.waitForSelector('#open:visible');
assert.match(await page.innerText('#message'),/Login off/);
assert(!await page.isChecked('#guestAccess'));
await page.click('#programTab');
await page.click('#enableWrites');
await page.waitForFunction(()=>document.querySelector('#message').textContent.includes('Writes enabled'),null,{timeout:6000});
await page.click('#disableWrites');
await page.waitForFunction(()=>document.querySelector('#message').textContent.includes('writes disabled'),null,{timeout:6000});
assert.deepEqual(await page.evaluate(()=>window.sent.slice(2)),['WRITE ON\n','WRITE OFF\n']);
await page.click('#program summary');
await page.click('#openWorkspace');
await page.waitForFunction(()=>document.querySelector('#message').textContent.includes('Workspace opened'),null,{timeout:6000});
assert.equal(await page.evaluate(()=>window.sent.at(-1)), 'WRITE WORKSPACE\n');
console.log('PASS write controls and workspace');
await page.setViewportSize({width:390,height:844});
assert.equal(await page.evaluate(()=>document.body.scrollWidth),390);
console.log('PASS desktop and mobile, four show/hide controls, mismatch prevention, protected and open setup, explicit public warning',await page.innerText('#version'));
}finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1})
