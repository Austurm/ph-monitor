"""Isolated debug UI and snapshot regression test. Run from the repository root."""
import json
from pathlib import Path
from playwright.sync_api import sync_playwright

with sync_playwright() as pw:
    browser = pw.chromium.launch(channel='chrome')
    page = browser.new_page(viewport={'width': 360, 'height': 780})
    errors = []
    page.on('pageerror', lambda error: errors.append(str(error)))
    url = 'https://fixture.test/'
    page.route('**/*', lambda route: route.fulfill(body=Path('index.html').read_bytes(),
               content_type='text/html') if route.request.url == url else route.abort())
    page.goto(url)
    page.evaluate('archiveReady')
    assert page.locator('#auditPanel').is_hidden()
    page.evaluate("location.hash='debug'")
    page.wait_for_selector('#auditPanel', timeout=3000)
    page.evaluate("""()=>{
      const t=Date.now();
      const n={firmware:'1.6.2',sample:1,token:'1:901',device:'aa11223344556677',boot:1,
        revision:5,segment:0,flags:256,verified:true,uptime:300,acquired:t,check:t-20000,
        v:2.5,ph:6.86,temp:25,calTemp:25,atc:true,v686:2.5,v400:3.05,v918:2.05,
        t,calAt:t-30000,calMask:7};
      handleLine('APKEY=SECRET_TEST_ONLY');handleLine('KEY=SECRET_TEST_ONLY');
      handleLine('MON=broken');receive(n);receive(n);
      receive({...n,sample:4,token:'4:901'});receive({...n,sample:2});
      receive({...n,acquired:t-50000});renderAudit();
    }""")
    assert page.evaluate("()=>{const p=$('auditPanel');return p.scrollWidth<=p.clientWidth+1}")
    with page.expect_download(timeout=4000) as download:
        page.click('#auditDownload')
    raw = download.value.path().read_text(encoding='utf8')
    assert not any(s in raw for s in ['SECRET_TEST_ONLY','aa11223344556677','1:901','"ph":','broken'])
    snap = json.loads(raw)
    assert snap['counts'] == dict(invalid=1, accepted=2, repeat=1, gap=2, replay=1, late=1)
    page.click('#auditReset')
    assert page.evaluate("!audit.events.length && !Object.keys(audit.counts).length && data.length===2")
    page.click('#btnDemo')
    page.wait_for_function("demoTimer && data.length>0", timeout=3000)
    page.evaluate("location.hash=''")
    page.wait_for_selector('#auditPanel', state='hidden', timeout=3000)
    assert page.locator('#btnDemo').is_hidden()
    assert page.evaluate("()=>{$('btnDemo').click();return !demoTimer && audit===null && data.length===2 && data[1].seq===4}")
    assert not errors, errors
    browser.close()
    print('PASS debug visibility, mobile width, counters, snapshot privacy and reset')
