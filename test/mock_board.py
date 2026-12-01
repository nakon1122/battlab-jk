# Mock BATTLAB recorder board for UI tests: serves web/recorder.html and fakes the /api/* endpoints
import json, math, struct, threading, time, sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
CELLS = 20

def rec_bytes(i, rate):
    t = i * rate / 1000.0
    p = 1100 + 2000 * abs(math.sin(t / 340.0)) + 200 * math.sin(t * .9)
    if int(t) % 420 > 385: p = -380 - 200 * abs(math.sin(t))
    v = 81.8 - t * .0012 + 0.0
    a = p / v
    soc = 82 - t * .0016
    b = struct.pack('<HhHhhhBB', int(v * 100), int(a * 10), int(soc * 10), int((28 + t * .002) * 10), int(29 * 10), int(38 * 10), 3 | (8 if i == 60 else 0), 0)
    for c in range(CELLS):
        b += struct.pack('<H', int((v / CELLS + (c - 10) * .0006 + (0.004 if c == 13 else 0)) * 1000))
    return b

def hdr(cells, rate, epoch, count, name, state=1):
    h = struct.pack('<IBBBBIIII', 0x31435242, 1, state, cells, 14 + 2 * cells, epoch, rate, count, count * rate // 1000)
    h += struct.pack('<ffff', 6820.0, 86.1, 76.2, 38.5)
    h += struct.pack('<ff', 18.2, 1436.0)
    h += struct.pack('<HBB', 18, 82, 78)
    nb = name.encode()[:75]
    h += nb + b'\0' * (76 - len(nb))
    assert len(h) == 128, len(h)
    return h

S = {'rec': False, 'id': 0, 'name': '', 'n': 0, 'rate': 1000, 't0': 0, 'linked': True, 'bg': True, 'cfgrate': 1000,
     'sessions': {1: dict(name='ชาร์จเต็ม 20→100%', n=2538, rate=1000, epoch=1764500000), 2: dict(name='ทดสอบมอเตอร์ไซค์ รอบ 1', n=900, rate=2000, epoch=1764580000)},
     'params': [82.0 for _ in range(15)], 'sw': [True, True, True], 'timeset': 0, 'writes': []}
LOCK = threading.Lock()

PN = [('Cell OVP','V',2.8,4.3,.01,4.2),('OVP recovery','V',2.7,4.25,.01,4.15),('Cell UVP','V',2.0,3.4,.01,3.0),('UVP recovery','V',2.1,3.6,.01,3.2),('Power off','V',2.0,3.3,.01,2.8),('Balance start','V',2.8,4.2,.01,3.9),('Balance trigger','V',.01,.1,.001,.01),('Max balance I','A',.1,5,.1,2.0),('Max charge I','A',1,200,1,40),('Max discharge I','A',1,300,1,150),('Charge OTP','C',40,80,1,55),('Discharge OTP','C',40,90,1,65),('Charge UTP','C',-20,20,1,0),('MOS OTP','C',50,110,1,85),('Capacity','Ah',10,1000,1,40)]

def live():
    return {'linked': S['linked'], 'live': S['linked'], 'model': 'JK_BD6A24S20P', 'board': 'Battlab recorder', 'fw': 'rec-1.0.0', 'rssi': -58}

class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def send(self, code, body, ct='application/json', extra=None):
        if isinstance(body, (dict, list)): body = json.dumps(body).encode()
        elif isinstance(body, str): body = body.encode()
        self.send_response(code); self.send_header('Content-Type', ct); self.send_header('Content-Length', str(len(body))); self.send_header('Cache-Control', 'no-store')
        for k, v in (extra or {}).items(): self.send_header(k, v)
        self.end_headers(); self.wfile.write(body)
    def body(self):
        n = int(self.headers.get('Content-Length') or 0)
        return json.loads(self.rfile.read(n) or b'{}') if n else {}
    def do_GET(self):
        u = urlparse(self.path); q = parse_qs(u.query); p = u.path
        with LOCK:
            if p == '/': return self.send(200, (ROOT / 'web/recorder.html').read_bytes(), 'text/html; charset=utf-8')
            if p == '/welcome': return self.send(200, (ROOT / 'web/welcome.html').read_bytes(), 'text/html; charset=utf-8')
            if p in ('/manifest.webmanifest',): return self.send(200, (ROOT / 'web/manifest.webmanifest').read_bytes(), 'application/manifest+json')
            if p in ('/icon-192.png', '/apple-touch-icon.png', '/favicon.ico'): return self.send(200, (ROOT / 'web/icon-192.png').read_bytes(), 'image/png')
            if p == '/api/rec/state':
                d = live(); d.update({'age': 300, 'v': 79.4, 'a': 38.4, 'w': 3050.0, 'soc': 78.0, 't1': 31.2, 't2': 29.8, 'mos': 38.5, 'chg': True, 'dsg': True, 'cap': 31, 'full': 40,
                    'cells': [3972 + (c - 10) * 2 + (6 if c == 13 else 0) for c in range(CELLS)], 't': int(time.time()) if S['timeset'] else 0, 'rec': S['rec'], 'fsok': True, 'stoppedFull': False,
                    'cfg': {'rate': S['cfgrate'], 'bg': S['bg']}, 'ap': S.get('ap', {'ssid': 'Battlab recorder', 'secured': False}), 'fs': {'total': 10223616, 'used': 2300000, 'free': 7900000, 'secs': 9 * 3600}, 'up': 1234})
                if S['rec']:
                    n = int((time.time() - S['t0']) * 1000 / S['rate']) + 1; S['n'] = n
                    d.update({'id': S['id'], 'name': S['name'], 'n': n, 'rate': S['rate'], 'cellsn': CELLS, 'elapsed': n * S['rate'] // 1000,
                              'acc': {'ah': 1.2, 'wh': 96.0, 'peakW': 6820.0, 'peakA': 86.1, 'minV': 76.2, 'maxD': 18}})
                return self.send(200, d)
            if p == '/api/rec/list':
                L = []
                for i, s in sorted(S['sessions'].items(), reverse=True):
                    L.append({'id': i, 'name': s['name'], 't': s['epoch'], 'rate': s['rate'], 'n': s['n'], 'dur': s['n'] * s['rate'] // 1000, 'cells': CELLS, 'size': 128 + s['n'] * 54, 'st': 1,
                              'ah': 18.2, 'wh': 1436.0, 'pw': 6820.0, 'pa': 86.1, 'minv': 76.2, 'maxt': 38.5, 'dmv': 18, 's0': 82, 's1': 78})
                if S['rec']:
                    L.insert(0, {'id': S['id'], 'name': S['name'], 't': int(S['t0']), 'rate': S['rate'], 'n': S['n'], 'dur': S['n'] * S['rate'] // 1000, 'cells': CELLS, 'size': 128 + S['n'] * 54, 'st': 3,
                                 'ah': 0, 'wh': 0, 'pw': 0, 'pa': 0, 'minv': 0, 'maxt': 0, 'dmv': 0, 's0': 82, 's1': 82})
                return self.send(200, {'sessions': L, 'bg': {'n': 600}})
            if p == '/api/rec/data':
                i = int(q['id'][0]); frm = int(q.get('from', ['0'])[0])
                if S['rec'] and i == S['id']: n = int((time.time() - S['t0']) * 1000 / S['rate']) + 1; rate = S['rate']; name = S['name']; ep = int(S['t0'])
                elif i in S['sessions']: s = S['sessions'][i]; n = s['n']; rate = s['rate']; name = s['name']; ep = s['epoch']
                else: return self.send(404, {'error': 'no session'})
                frm = min(frm, n)
                b = hdr(CELLS, rate, ep, n, name) + b''.join(rec_bytes(k, rate) for k in range(frm, n))
                return self.send(200, b, 'application/octet-stream', {'X-Total': str(n)})
            if p == '/api/rec/bg':
                out = b''
                for k in range(600):
                    out += struct.pack('<IHhHhHBB', 1764000000 + k * 60, int((80 - k * .004) * 100), int(-300 * math.sin(k / 30)) , int((70 + 25 * math.sin(k / 80)) * 10), 300, 12, 3, 0)
                return self.send(200, out, 'application/octet-stream')
            if p == '/api/bms/params':
                return self.send(200, {'family': 1, 'valid': True, 'last_write': '', 'params': [{'index': i, 'name': n[0], 'unit': n[1], 'min': n[2], 'max': n[3], 'step': n[4], 'value': S['params'][i] if False else n[5]} for i, n in enumerate(PN)], 'switches': S['sw']})
            if p == '/api/state':
                return self.send(200, {'state': 'LIVE', 'ble_connected': True, 'live': True, 'model': 'JK_BD6A24S20P', 'mac': 'C8:47:80:1A:3F:2A', 'protocol': 'JK02_32S', 'detected_protocol': 'JK02_32S', 'rssi': -58, 'good_frames': 120, 'checksum_errors': 0, 'scanning': False})
            if p == '/api/devices': return self.send(200, [{'name': 'TY', 'mac': '44:72:ac:99:3d:4e', 'type': 0, 'rssi': -65, 'candidate': False}, {'name': 'JK_BD6A24S20P', 'mac': 'C8:47:80:1A:3F:2A', 'type': 0, 'rssi': -58, 'candidate': True}, {'name': '88v 21Ah', 'mac': '20:22:09:27:6c:4c', 'type': 0, 'rssi': -76, 'candidate': True}])
            if p == '/api/jk_codes': return self.send(200, {'ok': True, 'bt': '1234', 'set': '5678'})
            if p == '/api/rec/csv': return self.send(200, 'a,b\n1,2\n', 'text/csv')
        return self.send(404, {'error': 'not found'})
    def do_POST(self):
        p = urlparse(self.path).path; b = self.body()
        with LOCK:
            if p == '/api/rec/start':
                if S['rec']: return self.send(409, {'error': 'busy'})
                S.update(rec=True, id=3, name=b.get('name') or 'Session auto', rate=b.get('rate', 1000), t0=time.time()); return self.send(200, {'ok': True, 'id': 3})
            if p == '/api/rec/stop':
                if S['rec']: S['sessions'][3] = dict(name=S['name'], n=S['n'], rate=S['rate'], epoch=int(S['t0']))
                S['rec'] = False; return self.send(200, {'ok': True})
            if p == '/api/rec/wifi':
                if S['rec']: return self.send(409, {'error': 'recording'})
                if b.get('reset'): S['ap'] = {'ssid': 'Battlab recorder', 'secured': False}; return self.send(200, {'ok': True, 'restart': True})
                n = (b.get('ssid') or '').strip(); pw = b.get('pass') or ''
                if not 1 <= len(n.encode()) <= 32: return self.send(400, {'error': 'ssid_len'})
                if pw and not 8 <= len(pw) <= 63: return self.send(400, {'error': 'pass_len'})
                S['ap'] = {'ssid': n, 'secured': bool(pw)}; return self.send(200, {'ok': True, 'restart': True})
            if p == '/api/rec/time': S['timeset'] = 1; return self.send(200, {'ok': True})
            if p == '/api/rec/cfg':
                if 'rate' in b: S['cfgrate'] = b['rate']
                if 'bg' in b: S['bg'] = b['bg']
                return self.send(200, {'ok': True})
            if p == '/api/rec/rename': S['sessions'][b['id']]['name'] = b['name']; return self.send(200, {'ok': True})
            if p == '/api/rec/delete': S['sessions'].pop(b['id'], None); return self.send(200, {'ok': True})
            if p == '/api/rec/mark': return self.send(200, {'ok': True})
            if p == '/api/bms/param':
                S['writes'].append(('param', b))
                if b['index'] == 0 and b['value'] > 4.25: return self.send(409, {'error': 'out of safe range'})
                PN[b['index']] = PN[b['index']][:5] + (b['value'],); return self.send(202, {'queued': True})
            if p == '/api/bms/switch': S['writes'].append(('sw', b)); S['sw'][b['which']] = b['on']; return self.send(202, {'queued': True})
            if p == '/api/connect' and b.get('protocol') not in ('AUTO','JK02_24S','JK02_32S','ANT','JBD','DALY'): return self.send(400, {'error': 'Invalid MAC, protocol or address type'})
            if p in ('/api/auto', '/api/scan', '/api/read', '/api/disconnect', '/api/connect', '/api/auth'): S['writes'].append((p, b)); return self.send(202, {'ok': True})
        return self.send(404, {'error': 'not found'})

if __name__ == '__main__':
    ThreadingHTTPServer(('127.0.0.1', int(sys.argv[1]) if len(sys.argv) > 1 else 8099), H).serve_forever()
