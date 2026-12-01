import asyncio, subprocess, sys, time, os
from playwright.async_api import async_playwright
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT = 8099; URL = 'http://127.0.0.1:%d/' % PORT
OUT = os.environ.get('SHOTS', '')
fails = []
def ok(c, m):
    print(('PASS ' if c else 'FAIL ') + m)
    if not c: fails.append(m)
async def main():
    srv = subprocess.Popen([sys.executable, os.path.join(ROOT, 'test/mock_board.py'), str(PORT)])
    time.sleep(1)
    try:
        async with async_playwright() as p:
            b = await p.chromium.launch(executable_path=os.environ.get('CHROME', '/usr/bin/google-chrome'), args=['--no-sandbox'])
            ctx = await b.new_context(viewport={'width': 390, 'height': 844}, device_scale_factor=2, has_touch=True, is_mobile=True)
            pg = await ctx.new_page(); errs = []
            pg.on('pageerror', lambda e: errs.append('pageerror ' + str(e)))
            pg.on('console', lambda m: errs.append(m.text) if m.type == 'error' else None)
            pg.on('dialog', lambda d: asyncio.ensure_future(d.accept()))
            shot = lambda n: pg.screenshot(path=os.path.join(OUT, n + '.png')) if OUT else asyncio.sleep(0)
            await pg.goto(URL); await pg.wait_for_timeout(1800)
            ok('ต่อแล้ว' in await pg.inner_text('#bmsChip'), 'chip shows BMS connected')
            ok('พร้อมบันทึก' in await pg.inner_text('#p-live'), 'idle overview ready')
            ok(await pg.evaluate('!document.querySelector("#start").disabled'), 'START enabled with live BMS')
            await shot('01_overview_idle')
            # time sync reached the board
            await pg.wait_for_timeout(1500); ok(await pg.evaluate('ST.t>0'), 'phone clock was sent to the board')
            # ---- start recording
            await pg.fill('#sn', 'ทดสอบมอเตอร์ไซค์ รอบ 1')
            await pg.click('.rt[data-r="1000"]')
            await pg.wait_for_timeout(200)
            await pg.fill('#sn', 'ทดสอบมอเตอร์ไซค์ รอบ 1')
            await pg.click('#start'); await pg.wait_for_timeout(3500)
            t = await pg.inner_text('#p-live')
            ok('REC' in t and 'ทดสอบมอเตอร์ไซค์ รอบ 1' in t, 'recording view shows REC + name')
            ok(await pg.evaluate('!!document.querySelector("#stop")'), 'STOP button present')
            await shot('05_recording_live')
            await pg.click('#mark'); await pg.wait_for_timeout(300)
            # ---- live graph
            await pg.click('#seeG'); await pg.wait_for_timeout(2500)
            n0 = await pg.evaluate('D.n'); await pg.wait_for_timeout(3000); n1 = await pg.evaluate('D.n')
            ok(n1 > n0, 'live graph grows (%d -> %d)' % (n0, n1))
            ok(await pg.evaluate('G.follow'), 'live graph follows newest point')
            await pg.click('#p-graph #gfollow')
            # ---- stop
            await pg.click('#nav button[data-p="live"]'); await pg.wait_for_timeout(300)
            await pg.click('#stop'); await pg.wait_for_timeout(1500)
            ok('พร้อมบันทึก' in await pg.inner_text('#p-live'), 'STOP returns to idle')
            # ---- history + big session graph
            await pg.click('#nav button[data-p="hist"]'); await pg.wait_for_timeout(1200)
            cards = await pg.evaluate('document.querySelectorAll("#hl [data-id]").length')
            ok(cards == 3, 'history lists 3 sessions (got %d)' % cards)
            await shot('10_history')
            await pg.click('#hl [data-id="1"]'); await pg.wait_for_timeout(500)
            ok('ดาวน์โหลด CSV' in await pg.inner_text('#p-sum'), 'summary opens')
            await shot('11_summary')
            await pg.click('#sgraph'); await pg.wait_for_timeout(2500)
            N = await pg.evaluate('D.n'); ok(N == 2538, 'session 1 loaded %d points' % N)
            await pg.evaluate('document.querySelector("#gc").scrollIntoView({block:"center"})'); await pg.wait_for_timeout(300)
            await shot('06_graph_whole')
            cdp = await ctx.new_cdp_session(pg)
            box = await pg.evaluate('(()=>{const r=document.querySelector("#gc").getBoundingClientRect();return [r.x,r.y,r.width,r.height]})()')
            x0, y0, w, h = box
            st = lambda: pg.evaluate('({cur:G.cur,start:G.start,span:G.span})')
            async def touch(t, pts): await cdp.send('Input.dispatchTouchEvent', {'type': t, 'touchPoints': [{'x': x, 'y': y, 'id': i} for i, (x, y) in enumerate(pts)]})
            # pinch zoom in around centre
            cx, cy = x0 + w / 2, y0 + h / 2
            before = await st()
            await touch('touchStart', [(cx - 30, cy), (cx + 30, cy)])
            for k in range(1, 9): await touch('touchMove', [(cx - 30 - k * 10, cy), (cx + 30 + k * 10, cy)]); await pg.wait_for_timeout(30)
            await touch('touchEnd', []); await pg.wait_for_timeout(200)
            after = await st()
            ok(after['span'] < before['span'] * .45, 'pinch zoom in span %.0f -> %.0f' % (before['span'], after['span']))
            # zoom to ~15 samples, then single-finger scrub is point-by-point
            await pg.click('#zp button[data-s="15"]'); await pg.wait_for_timeout(300)
            s0 = await st(); ppx = w / s0['span']
            await touch('touchStart', [(x0 + 100, y0 + 100)]); a = await st()
            await touch('touchMove', [(x0 + 100 + ppx, y0 + 100)]); await pg.wait_for_timeout(60); b2 = await st()
            await touch('touchMove', [(x0 + 100 + 2 * ppx, y0 + 100)]); await pg.wait_for_timeout(60); c = await st()
            await touch('touchEnd', [])
            ok(b2['cur'] - a['cur'] == 1 and c['cur'] - b2['cur'] == 1, 'one-finger scrub moves exactly 1 sample per step (%s,%s,%s)' % (a['cur'], b2['cur'], c['cur']))
            await shot('08_graph_per_second')
            ro = await pg.inner_text('#gro'); ok('Δ เซลล์' in ro, 'readout shows values at cursor')
            # buttons
            cur = (await st())['cur']; await pg.click('#bp1'); await pg.wait_for_timeout(120)
            ok((await st())['cur'] == cur + 1, 'next-sample button')
            # double tap resets
            await touch('touchStart', [(x0 + 50, y0 + 50)]); await touch('touchEnd', []); await pg.wait_for_timeout(80)
            await touch('touchStart', [(x0 + 50, y0 + 50)]); await touch('touchEnd', []); await pg.wait_for_timeout(250)
            ok((await st())['span'] >= N - 3, 'double tap shows the whole session')
            # draws something non-empty
            nz = await pg.evaluate('(()=>{const c=document.querySelector("#gc"),x=c.getContext("2d");const d=x.getImageData(0,0,c.width,c.height).data;let n=0;for(let i=3;i<d.length;i+=4)if(d[i]>0)n++;return n})()')
            ok(nz > 3000, 'graph canvas has drawn pixels (%d)' % nz)
            # pin marker in session 3? skip. 2-min zoom shot
            await pg.click('#zp button[data-s="60"]'); await pg.wait_for_timeout(300); await shot('07_graph_zoom')
            # ---- cells
            await pg.click('#nav button[data-p="cells"]'); await pg.wait_for_timeout(500)
            ok(await pg.evaluate('document.querySelectorAll("#cellLive .cd").length>=2'), 'cells live view')
            hm = await pg.evaluate('(()=>{const c=document.querySelector("#hm"),x=c.getContext("2d");const d=x.getImageData(0,0,c.width,c.height).data;let n=0;for(let i=3;i<d.length;i+=4)if(d[i]>0)n++;return n})()')
            ok(hm > 5000, 'heatmap drawn (%d px)' % hm)
            await shot('09_cells')
            # ---- rename + delete
            await pg.click('#nav button[data-p="hist"]'); await pg.wait_for_timeout(800)
            await pg.click('#hl [data-id="2"]'); await pg.wait_for_timeout(400)
            await pg.fill('#rn', 'ชื่อใหม่ทดสอบ'); await pg.click('#rnb'); await pg.wait_for_timeout(400)
            ok('ชื่อใหม่ทดสอบ' in await pg.inner_text('#sname'), 'rename works')
            await pg.click('#sdel'); await pg.wait_for_timeout(800)
            ok(await pg.evaluate('document.querySelectorAll("#hl [data-id]").length') == 2, 'delete works')
            # ---- BMS settings
            await pg.click('#nav button[data-p="bms"]'); await pg.wait_for_timeout(900)
            ok(await pg.evaluate('document.querySelectorAll("#bmsBody .pr").length') == 15, '15 JK parameters listed')
            ok(await pg.evaluate('document.querySelectorAll("#bmsBody [data-sw]").length') == 3, '3 switches')
            await shot('12_bms_settings')
            await pg.click('#bmsBody .pr[data-i="2"]'); await pg.wait_for_timeout(300)
            v0 = await pg.inner_text('#pv'); await pg.click('#pp'); await pg.wait_for_timeout(100)
            v1 = await pg.inner_text('#pv'); ok(abs(float(v1) - float(v0) - .01) < 1e-6, 'stepper +step (%s -> %s)' % (v0, v1))
            await shot('12b_param_sheet')
            await pg.click('#pgo'); await pg.wait_for_timeout(3800)
            ok('เขียนสำเร็จ' in await pg.inner_text('#toast'), 'param write + readback confirmed')
            await pg.click('#bmsBody .pr[data-i="0"]'); await pg.wait_for_timeout(300)
            for _ in range(12): await pg.click('#pp')
            vmax = float(await pg.inner_text('#pv')); ok(vmax <= 4.3 + 1e-9, 'value never exceeds safe max (%s)' % vmax)
            await pg.click('#xc'); await pg.wait_for_timeout(200)
            await pg.click('#bmsBody [data-sw="2"]'); await pg.wait_for_timeout(3200)
            ok(not await pg.evaluate('document.querySelector("#bmsBody [data-sw=\\"2\\"]").classList.contains("on")'), 'balancer switch turned off after confirm')
            await pg.click('.seg button[data-t="conn"]'); await pg.wait_for_timeout(900)
            ok('Auto Connect BMS' in await pg.inner_text('#bmsBody'), 'connect page')
            await pg.click('#showCodes'); await pg.wait_for_timeout(400)
            ok('1234' in await pg.inner_text('#codes'), 'JK code recovery')
            await shot('13_connect')
            # ---- install popup (iOS / Android UA) & welcome
            for name, ua in [('02_install_iphone', 'Mozilla/5.0 (iPhone; CPU iPhone OS 17_0 like Mac OS X) AppleWebKit/605.1.15 Mobile/15E148 Safari/604.1'), ('03_install_android', 'Mozilla/5.0 (Linux; Android 14; Pixel 8) AppleWebKit/537.36 Chrome/120 Mobile Safari/537.36')]:
                c2 = await b.new_context(viewport={'width': 390, 'height': 844}, device_scale_factor=2, has_touch=True, is_mobile=True, user_agent=ua)
                p2 = await c2.new_page(); await p2.goto(URL); await p2.wait_for_timeout(2600)
                ok(await p2.evaluate('getComputedStyle(document.querySelector("#sheet")).display')=='flex', name + ' popup shown')
                if OUT: await p2.screenshot(path=os.path.join(OUT, name + '.png'))
                await p2.click('#instNever'); await p2.reload(); await p2.wait_for_timeout(2600)
                ok(await p2.evaluate('getComputedStyle(document.querySelector("#sheet")).display')=='none', name + ' "never" remembered')
                await c2.close()
            ok(await pg.evaluate('getComputedStyle(document.querySelector("#sheet")).display')=='none', 'no popup on desktop UA')
            await pg.goto(URL + 'welcome'); await pg.wait_for_timeout(800)
            ok('เปิดแดชบอร์ด' in await pg.inner_text('body'), 'welcome page')
            await shot('01_welcome')
            real = [e for e in errs if 'favicon' not in e]
            ok(not real, 'no console/page errors %s' % real[:3])
            await b.close()
    finally:
        srv.terminate()
    print('FAILS', len(fails)); sys.exit(1 if fails else 0)
asyncio.run(main())
