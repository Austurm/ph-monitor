"""Run from repo root. Requires Playwright, Chrome, PyMuPDF, Pillow and zxing-cpp."""
import base64
import csv
import io
import json
import time
from pathlib import Path

import pymupdf
import zxingcpp
from PIL import Image
from playwright.sync_api import sync_playwright

html = Path('index.html').read_bytes()
errors = []


def page(context):
    p = context.new_page()
    p.on('pageerror', lambda e: errors.append(str(e)))
    p.route('**/*', lambda r: r.fulfill(body=html, content_type='text/html')
            if r.request.url == 'https://fixture.test/' else r.abort())
    p.goto('https://fixture.test/')
    p.evaluate('archiveReady')
    return p


def download(p, frame, fmt):
    with p.expect_download(timeout=60000) as event:
        frame.locator('#dl').click()
        frame.locator('[data-f='+fmt+']').click()
    return event.value.path()


def report(p, all_rows=True):
    p.evaluate('()=>{void openReport(data,'+str(all_rows).lower()+')}')
    f = p.frames[-1]
    f.wait_for_selector('#rows tr', timeout=5000)
    return f


def close(p):
    p.get_by_text('Close report').click()


def run(b):
    c = b.new_context()
    p, q = page(c), page(c)
    e = p.evaluate
    e(r"""async()=>{
      window.n={firmware:'1.6',sample:1,token:'1:3',device:'a'.repeat(16),boot:1,revision:5,
        segment:0,flags:256,verified:true,uptime:300,acquired:Date.now(),check:Date.now()-20000,
        v:2.5,ph:6.86,temp:25,calTemp:25,atc:true,v686:2.5,v400:3.05,v918:2.05,
        t:Date.now(),calAt:Date.now(),calMask:7};
      window.commands=[];window.opens=0;
      selectedPort={open:async function(){
        opens++;this.readable=new ReadableStream({start(ctrl){window.send=s=>ctrl.enqueue(new TextEncoder().encode(s))}});
        this.writable=new WritableStream({write(x){commands.push(new TextDecoder().decode(x).trim())}})
      },close:async()=>{}};
      await openUSB();
      send('MON={bad}\nMON='+JSON.stringify(n).slice(0,23));send(JSON.stringify(n).slice(23)+'\r\n');
    }""")
    p.wait_for_function('data.length===1&&!unsaved.length', timeout=4000)
    assert e("fresh()&&rejectedCount===1&&commands.length===0")
    e("requestCredential()")
    e("handleLine('APKEY='+'b'.repeat(16))")
    assert e("commands[0]==='APKEY'&&!$('log').innerText.includes('b'.repeat(16))")
    p.locator('#credential button').nth(1).click()
    url = e("document.querySelector('#credential canvas').toDataURL()")
    qr = zxingcpp.read_barcode(Image.open(io.BytesIO(base64.b64decode(url.split(',')[1]))))
    assert qr and qr.text == 'WIFI:T:WPA;S:pH-Monitor;P:'+'b'*16+';;'
    e("Object.defineProperty(navigator,'clipboard',{value:{writeText:async v=>window.copied=v}})")
    p.locator('#credential button').first.click()
    assert e("copied==='b'.repeat(16)")
    e("closeCredential();receive({...n,ph:8});receive({...n,sample:0});receive({...n,sample:2,acquired:1700000000000})")
    assert e('data.length===1&&live.ph===6.86&&delayed.length===2')
    assert not e('validFrame({...n,temp:null})||validFrame({...n,temp:85})||validFrame({...n,temp:-127})')
    assert e('validFrame({...n,temp:null,atc:false,flags:8})')
    e("receive({...n,boot:2,sample:0,flags:257,check:null});receive(n)")
    assert e("data.length===2&&live.boot===2&&!!live.reason")
    q.evaluate("addReading({t:Date.now(),ph:8})")
    q.wait_for_function('!unsaved.length')
    p.wait_for_function('!unsaved.length')
    assert e("()=>new Promise(ok=>archiveDB.transaction('rows').objectStore('rows').count().onsuccess=e=>ok(e.target.result))")==3
    p.wait_for_function("opens===2",timeout=15000)
    assert e("!fresh()&&$('password').hidden")
    e("send('MON='+JSON.stringify({...n,boot:2,sample:2,acquired:Date.now()})+'\\n')")
    p.wait_for_function('fresh()',timeout=3000)
    e("""async()=>{
      const orig=showDialog;window.prompted=[];
      showDialog=async o=>{prompted.push(o.title);return 'fall'};
      boardState={...n,draftMid:2.5,draftAcid:2.05,v:3.05};
      lastV=3.05;recent=Array.from({length:6},(_,i)=>({time:i*2000,v:3.05}));
      await capture('v918');showDialog=orig;
    }""")
    assert e("prompted.includes('Polarity mismatch')&&!commands.some(c=>c.startsWith('CAPTURE'))")
    e("""async()=>{
      const orig=showDialog;prompted=[];
      showDialog=async o=>{prompted.push(o.title);return true};
      boardState={...boardState,captureReady:false};
      await capture('v686');showDialog=orig;
    }""")
    assert e("prompted.join()==='Let the probe settle'&&!commands.some(c=>c.startsWith('CAPTURE'))")
    e('stopUSB()')
    print('PASS serial framing, timeout, retry, QR decode, copy, temperature, two tabs, duplicate, reboot')
    p = page(b.new_context())
    e = p.evaluate
    e("localStorage.ph_data='[{';loadData()")
    assert e("Object.keys(localStorage).some(k=>k.startsWith('recovery:'))")
    e("archiveDB.close();addReading({t:Date.now(),ph:8})")
    assert e("unsaved.length===1&&!!$('browserWarning').textContent")
    e("location.hash='debug'")
    p.click('#btnDemo')
    p.wait_for_timeout(850)
    assert e("data.length>=1&&unsaved.length===1")
    e("location.hash=''")
    p.wait_for_function("!demoTimer")
    assert e("data.length===1&&data[0].ph===8")
    e("""async()=>{DEVICE=true;window.n={firmware:'1.5',sample:2,ph:7,v:2.5,temp:25,v686:2.5,v400:3.05,t:Date.now()};
      api=async()=>n;await pollNow();let resolve;
      api=()=>new Promise(r=>resolve=r);let a=pollNow();api=async()=>({...n,sample:10});await pollNow();resolve({...n,sample:9});await a;
      handleLine('APKEY='+'b'.repeat(16))}""")
    assert e("lastSampleId===10&&$('password').hidden&&!$('credential')")
    e("""async()=>{data=[];let resolve;api=()=>new Promise(r=>resolve=r);const a=pollHistory();
      api=async()=>[[1700000120000,9,2,25],[1700000060000,7,2,null],[1700000060000,7,2,null],[null,5,2,null],['bad']];
      await pollHistory();resolve([[1700000000000,6,2,25]]);await a}""")
    assert e("data[0].ph===9&&data[2].reason==='Duplicate'&&undated.length===1&&gapFor(data[1],data[0],3000)===-1")
    f=report(p)
    assert 'discontinuity' in f.locator('#context').inner_text()
    close(p)
    e("""async()=>{api=async()=>{throw Error()};await pollHistory();receive({...n,sample:11})}""")
    assert 'stale' in e("$('syncNote').innerText")
    e("""async()=>{edit=async()=>true;let a=$('btnClear').onclick();document.querySelector('.modal .ok').click();await a}""")
    assert e("!data.length")
    print('PASS archive failure, malformed save, demo, Wi-Fi race, clock reversal, clear and failed refresh')
    p=page(b.new_context())
    e=p.evaluate
    for w in (320,360,390,768,1366):
        p.set_viewport_size({'width':w,'height':750})
        assert e("$('scroller').scrollWidth<=$('scroller').clientWidth"),w
    e("data=[5.999,6,9,9.001,15,-1].map((ph,i)=>({ph,t:1700000000000+i*2000,atc:i===0,temp:i?24:null}));render()")
    assert '4 readings, 2 excluded' in e("$('chart').ariaLabel")
    f=report(p)
    f.evaluate("""()=>{for(const k of ['filter','sortKey']){
       document.querySelector('#'+k+' button').click();
       document.querySelector('#'+k+' [data-i="'+(k==='filter'?2:1)+'"]').click()}
       document.querySelector('#dir').click()}""")
    for fmt in ['csv','json','pdf']:
        path=download(p,f,fmt)
        if fmt=='json':
            j=json.loads(path.read_bytes())
            assert [r['ph'] for r in j['readings']]==[9.001,5.999] and j['report']['excluded']==2
        if fmt=='csv':
            rows=list(csv.DictReader(path.open(encoding='utf-8-sig')))
            assert [r['ph'] for r in rows]==['9.001','5.999']
        if fmt=='pdf':
            doc=pymupdf.open(stream=path.read_bytes(),filetype='pdf')
            assert doc[1].get_text().index('9.001')<doc[1].get_text().index('5.999')
    close(p)
    e("data=Array.from({length:201},(_,i)=>({ph:i?7:5.9,t:1700000000000+i*2000}))")
    f=report(p)
    assert '1/201' in f.locator('.stats').inner_text()
    close(p)
    e("data=Array.from({length:100},(_,i)=>({ph:7,t:1700000000000+i*2000+(i===99?3600000:0)}));zoomBy(.8,.5)")
    assert e('viewData().length===0')
    e('zoom=[0,1]')
    print('PASS layout, graph, boundaries, rare count, filtered sorting and downloads')
    e("""()=>{data=Array.from({length:20000},(_,i)=>({t:1700000000123+i*2000,ph:[5.999,6,9,9.001][i%4],
      v:i%2?2.53456:null,temp:i%2?25.25:null,atc:[true,false,null,null][i%4],stable:false}));render()}""")
    f=report(p)
    assert '7.500' in f.locator('.stats').inner_text()
    for fmt in ['csv','json','pdf']:
        t=time.time()
        path=download(p,f,fmt)
        print(fmt,path.stat().st_size,round(time.time()-t,2))
        if fmt=='csv':
            rows=list(csv.DictReader(path.open(encoding='utf-8-sig')))
        if fmt=='json':
            j=json.loads(path.read_bytes())
            assert len(rows)==len(j['readings'])==20000
            assert all(float(a['ph'])==r['ph'] and a['status']==r['status'] for a,r in zip(rows,j['readings']))
        if fmt=='pdf':
            doc=pymupdf.open(stream=path.read_bytes(),filetype='pdf')
            assert len(doc)==365 and not doc.is_repaired
            assert sum(pg.get_text().count('.123Z') for pg in doc)==20000
    close(p)
    # Exercise three days of actual ingestion and IndexedDB persistence.
    p=page(b.new_context())
    p.set_default_timeout(180000)
    e=p.evaluate
    e("""()=>{
      window.base=1700000000000;
      window.elapsed=0;Date.now=()=>base+elapsed;
      performance.now=()=>elapsed;
      render=()=>{};setConn=()=>{};
      window.ingest=async end=>{
        const n={firmware:'1.6',device:'d'.repeat(16),sample:0,token:'0:1',boot:1,revision:33,check:base,
          segment:0,uptime:0,flags:256,verified:true,ph:7,v:2.5,v686:2.5,v400:3.05,v918:2.05,
          calTemp:25,temp:25,atc:true,calAt:base,calMask:7};
        for(let i=elapsed/2000;i<end;i++){
          n.sample=i;n.t=n.acquired=Date.now();n.uptime=i*2;n.v=2.5+(i%2)*.001;
          n.token=i+':1';receive(n);elapsed+=2000;
          if(i%2000===1999)await new Promise(ok=>setTimeout(ok,0));
        }
        while(unsaved.length&&!trouble)await new Promise(ok=>setTimeout(ok,25));
        return [totalStored,data.length,unsaved.length,trouble];
      };
    }""")
    for end in [43200,129600]:
        stats=e('ingest('+str(end)+')')
        print('simulated frames, view, unsaved, error',stats)
        assert stats==[end,20000,0,'']
    assert e('data[0].seq===109600&&data.at(-1).seq===129599')
    e("""()=>{base-=60000;receive({...boardState,sample:129600,acquired:Date.now()})}""")
    assert e("clockSegment>0&&!!$('clockWarning').textContent")
    e("""()=>{data=[{...live,reason:'',flags:256,stable:true},{...live,seq:129601,reason:'Calibration',flags:258},
      {...live,seq:129602,reason:'Settling',flags:260},{...live,seq:129603,reason:'Unchecked',flags:257}] }""")
    f=report(p,False)
    assert '3 excluded' in f.locator('#context').inner_text()
    close(p)
    print('PASS clock jump and research exclusions')
    # Use the real automatic Wi-Fi initialization path, with only mock URLs.
    p=page(b.new_context())
    e=p.evaluate
    e("""async()=>{
      const t=Date.now(),device='a'.repeat(16);
      const frame={firmware:'1.6',sample:42,token:'42:4',device,boot:2,revision:9,segment:0,
        flags:256,verified:true,uptime:300,acquired:t,check:t-10000,v:2.5,ph:6.86,temp:25,
        calTemp:25,atc:true,v686:2.5,v400:3.05,v918:2.05,t,calAt:t,calMask:7};
      const r=[t,6.86,2.5,25,device,2,42,9,256,0,300,t-10000];
      window.fetch=async path=>Response.json(path.endsWith('history')?[r]:frame);
      await initDevice();
    }""")
    p.wait_for_function("wifiTimers.length===2",timeout=3000)
    e("wifiTimers.forEach(clearInterval)")
    assert e("DEVICE&&fresh()&&!data[0].reason&&viewData().length===1&&$('password').hidden")
    f=report(p,False)
    assert 'Board minute log' in f.locator('#context').inner_text()
    close(p)
    p.close()
    # The clock is wrong from the first reading, then history storage fails.
    p=page(b.new_context())
    e=p.evaluate
    e("""async()=>{
      const t=Date.now()-120000;
      window.frame={firmware:'1.6.5',sample:7,token:'7:4',device:'a'.repeat(16),boot:2,revision:9,segment:0,
        flags:256,verified:true,uptime:300,acquired:t,check:t-10000,v:2.5,ph:6.86,temp:25,
        calTemp:25,atc:true,v686:2.5,v400:3.05,v918:2.05,t,calAt:t,calMask:7,storage:true};
      window.fetch=async (path,o)=>{if(o?.method)window.posted=[path,o.headers['X-Monitor'],!!document.querySelector('.modal')];return Response.json(path.endsWith('history')?[]:frame)};
      await initDevice();wifiTimers.forEach(clearInterval);
    }""")
    assert e("!fresh()&&!$('setClock').hidden&&!!$('clockWarning').textContent")
    e("receive({...frame,sample:8,token:'8:4',t:Date.now(),acquired:Date.now()})")
    assert e("fresh()&&!$('clockWarning').textContent")
    e("""async()=>{
      await edit('/api/clear');window.asked=[];edit=async path=>{asked.push(path);return true};
      for(const storage of [true,false]){
        boardState={...boardState,storage};
        const done=$('btnClear').onclick();
        asked.push(document.querySelector('.modal .t').textContent);
        document.querySelector('.modal .ok').click();await done;
      }
    }""")
    assert e('asked')==['Delete all readings?','/api/clear','Repair board storage?','/api/clear?format=1']
    # Three quick clicks send one change. An open calibration blocks it.
    e("boardState={...boardState,comp:-1};asked=[];for(let i=0;i<3;i++)$('compUp').click()")
    assert e("$('comp').textContent")=='+0.2 V'
    p.wait_for_function('asked.length')
    assert e('asked')==['/api/cal?capture=comp2']
    e("receive({...frame,sample:9,token:'9:4',comp:2,draftMid:2.5,t:Date.now(),acquired:Date.now()});$('compDown').click()")
    assert e("document.querySelector('.modal .t').textContent")=='Calibration in progress'
    assert e('posted')==['/api/clear','1',False]
    print('PASS wrong board clock, storage repair and voltage compensation')
    p.close()
    c=b.new_context()
    p=page(c)
    e=p.evaluate
    e("""()=>{localStorage.ph_data=JSON.stringify([{ph:7,t:1700000000000}]);
      addReading({ph:8,t:1700000002000})}""")
    p.wait_for_function('!unsaved.length')
    q=page(c)
    assert q.evaluate("data.map(r=>r.ph)")==[7,8]
    assert e("clearBrowser()")
    q.wait_for_function('conflict',timeout=3000)
    q.evaluate("addReading({ph:6,t:1700000004000})")
    assert q.evaluate("unsaved.length===1")
    assert page(c).evaluate('data.map(r=>r.ph)')==[7]
    e("""()=>{const real=archiveDB.transaction.bind(archiveDB);
      archiveDB.transaction=(...args)=>{
        const tx=real(...args);queueMicrotask(()=>tx.abort());return tx
      };addReading({ph:8,t:Date.now()})}""")
    p.wait_for_function("!writing&&!!trouble",timeout=3000)
    assert e("unsaved.length===1")
    print('PASS automatic Wi-Fi, minute metadata, archive reload, legacy retention, stale writer, aborted transaction')
    assert not errors,errors


if __name__=='__main__':
    with sync_playwright() as pw:
        browser=pw.chromium.launch(channel='chrome')
        print(browser.version)
        run(browser)
        browser.close()
