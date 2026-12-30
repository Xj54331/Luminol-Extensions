# SPDX-License-Identifier: GPL-3.0-only
"""ARM native-only path. Inject AP and delayed readiness with no real hardware."""
import hashlib, asyncio
from pathlib import Path
from arm_radio import Camera,f
from arm_wifi import RadioCamera
from arm_panel import advertisement
class Probe(Camera):
    """Fault injection stays at the boundary of simulated service calls."""
    fail_scan = refuse_qr = False
    lost_scan = False

    def dispatch(self, name, off, a, b, c, d):
        if name == 'BT3 ' and off == 28 and self.fail_scan:
            assert self.ready and not self.scanning
            return -1
        if name == 'BT3 ' and off == 32 and self.lost_scan:
            # Best-effort cleanup after the radio dropped an active scan.
            assert not self.scanning
            return -1
        if name == 'LSQ1' and off == 8 and a and self.refuse_qr:
            self.qr_events.append(1)
            return -1
        if name == 'FS3 ' and off in (16, 20):
            raise AssertionError('file open/read before trust and consent')
        return super().dispatch(name, off, a, b, c, d)

    def safe(self):
        if self.fs:
            assert not self.fs.handles and not self.fs.opened
            assert not self.fs.bytes_read and not self.fs.reads
        assert not self.ap_calls and not self.kv_flushes
        assert not self.control_sends and not self.tcp_bytes and not self.streams

    def step_key(self, key=None, ms=100, *, flags=1, code=2):
        if key is not None:
            assert self.key(key, flags) == code, key
        self.radio_tick(ms)
        self.safe()
        return self.texts

    def udp_tick(self):
        # Deliver a NET3 tick and the local echo synchronously, no socket.
        for uid, (cb, ctx, _) in tuple(self.udp.items()):
            self.call(cb, ctx, uid, 4, 0, 0, 0, 0)
        while self.pending:
            kind, uid, data = self.pending.popleft()
            assert kind == 'echo'
            if uid in self.udp:
                self.deliver(uid, f.AP, *data)
        self.safe()

    def ap_search(self):
        self.auto_reply = False
        self.step_key('fn2')
        self.step_key()
        self.udp_tick()
        assert self.hud_visible and self.udp and self.ap and self.net_refs == 1
        assert not self.bt_refs and not self.power_calls and not self.qr_events

    def stop_search(self, key='fn2'):
        self.step_key(key)
        assert not self.qr_visible, 'hide the QR before waiting for the UDP callback'
        self.udp_tick()
        self.step_key()
        assert not self.hud_visible and not self.udp
        assert self.ap and self.net_refs == 1 and not self.power_calls

class Named(RadioCamera):
    """A v1 LSW1 provider with the optional public-name callback."""
    def __init__(self,raw,**kw):
        super().__init__(raw,**kw)
        self.auto_reply=False
        self.mock_name=b'SHARE-S5-C0F1'
        self.reads=0
        table=self.tables[int.from_bytes(b'LSW1','little')]
        pc=f.API+8
        assert pc not in self.hooks
        self.wr(table+4,16)
        self.wr(table+12,pc|1)
        self.hooks[pc]=('LSW1',12)
    def dispatch(self,name,off,a,b,c,d):
        if name=='LSW1' and off==12:
            assert b==14 and self.radio=='ready' and not self.rendering
            self.reads+=1
            if self.mock_name is None:return -1
            self.u.mem_write(a,self.mock_name.ljust(b,b'\0'))
            return 0
        return super().dispatch(name,off,a,b,c,d)

async def name_guards(raw):
    for ap in ('cold','ready'):
        c=Named(raw,status=ap)
        if ap=='ready':c.mock_name=b'LUMIX-S5-1E21'
        await c.start_panel()
        if ap=='cold':
            assert c.requests==1 and not c.reads
            c.radio='ready'
            await c.advance(100)
            await c.advance(1650)
        await c.advance(100)
        assert c.mock_name.decode() in c.texts and '热点已就绪' in c.texts,c.texts
        assert '首次按 DISP 扫码连接' in c.texts,c.texts
        assert c.reads==1 and c.requests==int(ap=='cold')
        for name in (None,b'OTHER-S5-1111',b'SHARE-S5-000X',b'LUMIX-S5-AA00X'):
            c.mock_name=name
            await c.advance(1050)
            assert not any('-S5-' in t for t in c.texts),c.texts
        c.mock_name=b'SHARE-S5-00AC'
        await c.advance(1050)
        assert 'SHARE-S5-00AC' in c.texts
        await c.exit_panel()
    print('PASS cold, reused, unavailable, invalid, recovered public Wi-Fi name, no SSID guesses')

def qr_guards(raw):
    c = Probe(raw, ap=True)
    c.ap_search()
    c.step_key('disp')
    assert c.qr_visible and c.qr_draws and c.qr_events == [1]
    c.step_key('disp')
    assert not c.qr_visible and c.qr_events == [1, 0]
    c.step_key('disp')
    c.step_key('back')
    assert not c.qr_visible and c.hud_visible
    c.step_key('disp')
    c.step_key(ms=28510)
    assert not c.qr_visible and c.qr_events == [1, 0] * 3
    c.step_key('disp')
    assert c.qr_visible
    c.stop_search()
    assert c.qr_events == [1, 0] * 4
    c=Probe(raw,ap=True)
    c.ap_search()
    c.step_key('disp')
    assert c.qr_visible
    c.deliver(next(iter(c.udp)),f.PHONE,5353,advertisement(c.peer.port,'My Xiaomi'))
    c.step_key()
    assert not c.qr_visible and 'My Xiaomi' in c.texts and c.qr_events==[1,0],c.texts
    c.step_key('disp')
    c.step_key()
    assert c.qr_visible
    c.stop_search()
    assert c.qr_events==[1,0,1,0]
    print('PASS hide empty-list QR on new receiver, keep explicit second-phone QR, no invite')
    for case in ('old_lab', 'short_table', 'refused', 'screen', 'timeout'):
        c = Probe(raw, ap=True)
        table = int.from_bytes(b'LSQ1', 'little')
        if case == 'old_lab':
            c.tables.pop(table)
        elif case == 'short_table':
            c.wr(c.tables[table] + 4, 12)
        elif case == 'refused':
            c.refuse_qr = True
        c.ap_search()
        c.step_key('disp')
        if case in ('screen', 'timeout'):
            assert c.qr_visible
            if case == 'screen':
                c.screen = 0x3002
            else:
                c.now += 90000
            c.stop_search(None)
            assert c.qr_events == [1, 0]
        else:
            assert not c.qr_visible and not c.qr_draws
            c.stop_search()
    print('PASS  existing AP, explicit LSQ1, denial, old ABI, close, screen, auto-hide')


def lifecycle(raw):
    c = Probe(raw)
    for mask, screen, menu in ((1, 0x3001, False), (4, 0x3002, False), (4, 0x3001, True)):
        c.mask, c.screen, c.visible = mask, screen, menu
        c.step_key('fn2', code=0)
        c.radio_released()
    assert not c.power_calls
    # FN2 posts a deferred network job. Cancel during that exact window,
    # before the ready job runs. The stale job must not turn on the radio.
    c = Probe(raw)
    assert c.key('fn2') == 2
    c.tick()
    assert c.jobs and not c.power_calls
    c.step_key('fn2')
    c.radio_released()
    assert not c.jobs and not c.power_calls
    for count in (1, 2):
        c = Probe(raw)
        c.step_key('fn2')
        if count == 2:
            c.step_key()
        assert not c.scanning and not c.ap
        c.close_panel()
    c = Probe(raw)
    c.tables.pop(int.from_bytes(b'BT3 ', 'little'))
    c.step_key('fn2')
    assert not c.power_calls and not c.scanning
    c.close_panel()
    c = Probe(raw, fs=False)
    c.step_key('fn2')
    assert not c.power_calls
    c.close_panel()

    c = Probe(raw)
    for i in range(4):
        c.scan()
        c.step_key('fn2', flags=2)
        assert c.scanning
        c.close_panel(('back', 'q', 'fn2', 'delete')[i])
    assert c.power_calls == [('net', 1), ('bt', 1), ('bt', 0), ('net', 0)] * 4
    for key in ('half', 'full', 'movie', 'play', 'afon'):
        c.scan()
        c.step_key(key, code=0)
        c.radio_released()

    c.scan()
    c.step_key(ms=90001)
    c.radio_released()
    c.scan()
    c.step_key('disp')
    assert not c.bt_refs and not c.net_refs and not c.scanning
    c.close_panel('back')

    for case in ('refuse', 'lost', 'bt_error', 'not_ready', 'screen', 'menu', 'unload'):
        c = Probe(raw)
        if case == 'refuse':
            c.fail_scan = True
            c.step_key('fn2')
            c.step_key()
            c.step_key()
        elif case == 'not_ready':
            c.step_key('fn2')
            c.step_key()
            c.init_hci = False
            c.step_key(ms=7600)
        else:
            c.scan()
            if case == 'unload':
                c.call(c.rd(c.desc + 24), f.CTX, 0)
                # Core detaches the HUD itself on plugin unload.
                assert not c.bt_refs and not c.net_refs and not c.bt_cb
                c.safe()
                continue
            if case == 'screen':
                c.screen = 0x3002
            elif case == 'menu':
                c.visible = True
            elif case == 'lost':
                c.lost_scan, c.scanning = True, False
            else:
                c.bt_error = -1
            c.step_key(ms=2550)
        assert not c.bt_refs and not c.net_refs and not c.bt_cb, case
        c.close_panel()
    print('PASS  FN2 scope, idle, repeated keys, scan refusal/drop, controller timeout, unload')


def peer_guards(raw):
    for saved in (None, bytes(range(32)) + b'A', b'', b'short'):
        c = Probe(raw, kv={} if saved is None else {'direct1': saved})
        before = c.kv.copy()
        c.scan()
        # Unrelated service, precise prefix but invalid digest, malformed AD,
        # zero token, non-advertisement event, and incomplete report.
        c.phone_ad(uuid=b'\x00' * 16)
        c.phone_ad(uuid=APP_UUID[:4] + b'\x99' * 8 + b'\x01\x02\x03\x04')
        c.phone_ad(0x01020304, raw=b'\x20\x07\x01')
        c.phone_ad(0)
        c.phone_ad(0x01020304, event=5)
        c.emit(2, b'\x00' * 75)
        text = c.step_key(ms=3000)
        assert not any(t.startswith(('BLE ', 'S5  ')) for t in text)
        assert not c.fs.listed and c.scanning and c.kv == before
        c.phone_ad(0x01020304, name='Not a trusted name')
        c.phone_ad(0x01020304, name='Another name')
        text = c.step_key(ms=1200)
        assert '1/1' in text and 'BLE 01020304' in text
        assert not c.fs.listed and not c.adv_token
        c.step_key('ok')
        assert c.fs.listed
        text = c.step_key(ms=16000)
        assert 'BLE 01020304' not in text and c.scanning
        assert c.kv == before
        c.close_panel()

    # Do not deliver callbacks from an older registration into a later scan.
    c = Probe(raw)
    c.scan()
    old = c.bt_cb
    c.close_panel()
    c.scan()
    current = c.bt_cb
    assert old != current
    c.bt_cb = old
    c.phone_ad(0xDEAD1234)
    c.bt_cb = current
    assert 'BLE DEAD1234' not in c.step_key()
    c.close_panel()
    print('PASS  unrelated, untrusted, malformed, duplicate, expired and stale advertisements')


def att_guards(raw):
    for case in ('mtu', 'unknown', 'double', 'drop', 'idle', 'back', 'fn2', 'screen'):
        c = Probe(raw)
        c.select_second()
        if case == 'idle':
            c.step_key(ms=35100)
            assert not c.bt_refs and not c.net_refs
            c.close_panel()
            continue
        c.connect(mtu=23 if case == 'mtu' else 517, token=0xB0B1B2B3)
        c.step_key()
        assert not c.scanning and c.connected
        svc = c.att(bytes([16, 16, 0, 255, 255, 0, 40]))
        assert svc == bytes([17, 20, 16, 0, VALUE, 0]) + SERVICE[::-1]
        char = c.att(bytes([8, 16, 0, 255, 255, 3, 40]))
        assert char == bytes([9, 21, 17, 0, 10, VALUE, 0]) + CHAR[::-1]
        if case == 'mtu':
            for op, payload in ((10, b''), (18, b'\x11')):
                error = c.att(bytes([op, VALUE, 0]) + payload)
                assert error == bytes([1, op, VALUE, 0, 4])
            c.step_key()
            assert c.connected
            c.disconnect()
        else:
            # Unrelated link termination and unrelated HCI event must not
            # tear down this camera's session or authorize a transfer.
            c.emit(3, bytes([4, 5, 4, 0, HANDLE + 1, 0, 19]))
            c.emit(3, bytes([4, 255, 1, 0]))
            c.step_key()
            assert c.connected and c.read() == b'\0'
            assert c.att(bytes([12, VALUE, 0, 0, 0]))[0] == 1
            assert c.att(bytes([18, VALUE, 0]) + bytes(181))[0] == 1
            c.att(bytes([82, VALUE, 0, 17]), reply=False)
            c.step_key()
            assert c.connected and c.read() == b'\0'
            if case == 'unknown':
                c.write(b'\xff' * 180)
            elif case == 'double':
                c.write(b'\x03')
                c.write(b'\x04')
            elif case == 'drop':
                c.disconnect()
            elif case == 'screen':
                c.screen = 0x3002
            else:
                assert c.key(case) == 2
                assert c.read() == b'\xff'
        c.step_key()
        assert not c.bt_refs and not c.net_refs and not c.connected, case
        if case in ('drop', 'mtu'):
            assert not c.disconnects
        else:
            assert c.disconnects == 1
        c.close_panel()
    print('PASS  two peers, UUIDs, MTU, unauthenticated ATT, timeout, disconnect, cancel, zero JPEG reads')



AP_STATE=276 # S5NetShmHdr (v2), protected by offsetof assertion in test_lab_abi.c
class Cold(RadioCamera):
    rejects=0
    opens=0
    def dispatch(self,name,off,a,b,c,d):
        if name=='NET3' and off==44:
            self.opens+=1
            if self.rejects:
                self.rejects-=1
                return -3
        return super().dispatch(name,off,a,b,c,d)
    def report(self,state):
        self.u.mem_write(f.SHM+AP_STATE,bytes([state]))
async def cold(raw):
    # ap0 may already have an address when the daemon is still starting.
    c=Cold(raw)
    await c.start_panel()
    c.radio='ready'; c.report(1)
    await c.advance(1800);await c.advance(1800)
    assert '正在启动热点' in c.texts and not c.udp and c.requests==1, c.texts
    c.report(2); await c.advance(80)
    assert '正在确认热点状态' in c.texts and not c.queries
    c.radio='busy';await c.advance(800)
    c.radio='ready';await c.advance(200);await c.advance(200)
    assert not c.udp and not c.queries
    await c.advance(1100);await c.advance(90)
    assert 'Phone' in c.texts and c.requests==1 and c.queries
    await c.exit_panel()
    print('PASS IPv4 before AP, readiness flap restarts holdoff, one activation, native detection')
    c=Cold(raw);c.report(1);c.radio='ready'
    await c.start_panel();await c.advance(700);assert not c.requests and not c.udp
    c.report(3);await c.advance(2400)
    assert '热点未能启动' in c.texts and not c.queries and not c.requests,c.texts
    await c.exit_panel()
    print('PASS no reissue during external AP initialization / explicit daemon failure')
    c=Cold(raw,status='ready');c.rejects=2
    await c.start_panel()
    for _ in range(8):
        await c.advance(900)
        if c.queries:break
    assert c.queries and c.opens==3 and not c.requests and 'Phone' in c.texts, (c.queries,c.opens,c.texts)
    await c.exit_panel()
    print('PASS transient discovery bind failure recovers without restarting Wi-Fi')
    c=Cold(raw,status='ready');c.auto_reply=False
    await c.start_panel()
    for _ in range(16):await c.advance(3010)
    assert not c.requests and not c.control_sends
    c.auto_reply=True
    for _ in range(5):
        await c.advance(1320)
        if 'Phone' in c.texts:break
    assert 'Phone' in c.texts,c.texts
    await c.exit_panel()
    print('PASS late phone arrives after 48s with no rescan keystroke, radio untouched')
def manual(raw):
    c=Probe(raw,ap=True);c.ap_search();c.step_key('right')
    assert '192.168.54.31' in c.texts and '192.168.54.1' in c.texts and '24' in c.texts
    c.step_key('ok')
    assert not c.fs.opened and not c.control_sends
    old=f.PHONE
    try:
        f.PHONE=0x1f36a8c0
        count=c.directed
        c.step_key(ms=3400);c.udp_tick()
        assert c.directed==count+1
        c.deliver(next(iter(c.udp)),f.PHONE,5353,advertisement(c.peer.port,'My Xiaomi'))
        c.step_key()
        assert '.31' in c.texts and 'My Xiaomi' in c.texts,c.texts
    finally:f.PHONE=old
    c.stop_search()
    print('PASS .31 static option, targeted rediscovery, no automatic selection')
if __name__=='__main__':
    raw=Path('mods/lumishr.s5p').read_bytes()
    print('ARM SHA256',hashlib.sha256(raw).hexdigest(),flush=True)
    assert '互传'.encode() in raw and '蓝牙直传'.encode() not in raw
    qr_guards(raw);manual(raw);asyncio.run(name_guards(raw));asyncio.run(cold(raw))
