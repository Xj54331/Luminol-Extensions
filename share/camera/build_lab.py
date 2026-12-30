"""Build the optional LSW1 and LSQ1 providers in a local copy of the matching Lab plugin.

Run using the same SDK and ARM toolchain as build.py. No SD access. The
stock source must first rebuild byte-for-byte as the known Lab plugin.
"""
from pathlib import Path
import hashlib
import os
import struct
import sys
import zlib

ROOT = Path(__file__).resolve().parent
ORIGINAL = '38a87485ba8486b03dae0df66c75071ec5de4e37a31085d2a6cf08fbf70b7d0a'
INPUT_SHA = '0497b0bb864e7966b82ffc70f85e2c0e3b2cede898fd3e2461a6658ce9124812'


def build(sdk):
    stock = sdk / 'plugins/lumixlab.c'
    raw = stock.read_bytes()
    if hashlib.sha256(raw).hexdigest() != INPUT_SHA:
        raise RuntimeError('Different lumixlab.c; review this version first')
    source = raw.decode('utf-8')
    start = 'static int lab_on_register(const S5PluginCtx *ctx) {'
    success = "    if (api->trace_push) api->trace_push('X');"
    if source.count(start) != 1 or source.count(success) != 1:
        raise RuntimeError('Unexpected Lab registration code')
    source = source.replace(success, '    (void)ls_wifi_publish(ctx); /* optional, keep Lab usable on old Core */\n    (void)lsq_publish(ctx);\n'+success)
    source=source.replace('\r\n','\n')
    def change(needle, replacement):
        nonlocal source
        if source.count(needle)!=1:
            raise RuntimeError('Unexpected Lab AP lifecycle: '+repr(needle))
        source=source.replace(needle,replacement)
    # This build requires both validated QR prefixes; a mismatched older QR
    # helper would silently refuse to display the independent AP profile.
    if 'SHARE-S5-' not in (ROOT / 'ls_qr.h').read_text(encoding='utf-8-sig'):
        raise RuntimeError('QR helper lacks SHARE-S5 profile support')
    hook = 'static int lab_apply_ap(int enable);'
    change(hook, hook+'\n#define LS_LAB_PROVIDER 1\n#define LS_LAB_QR 1\n'
           '#define LS_LAB_GATE 1\n#include "share_wifi.h"')
    # Lab owns the QR matrix. Its existing timer expires it even if the
    # consumer disappears. A restart or deinit invalidates it immediately.
    change('static void lab_timer_cb(void *ctx, uint32_t now_ms) {',
           'static void lab_timer_cb(void *ctx, uint32_t now_ms) {\n    lsq_tick();')
    change('    s_deinited = 1u;', '    s_deinited = 1u;\n    lsq_reset();\n    lsw_ap_forget();')
    change('\n    s_ap_active_wpa2  = 0u;', '\n    lsw_ap_forget();\n    lsw_ap_only = 0u;\n    s_ap_active_wpa2  = 0u;')
    change('                s_ap_wait_restart = 0u;\n                s_ble_manual',
           '                s_ap_wait_restart = 0u;\n'
           '                lsw_ap_only = 0u;\n                lsw_ap_forget();\n'
           '                lsq_reset();\n                s_ble_manual')
    # The daemon stops hostapd/DHCP for every START, even identical ones.
    # Reuse an accepted tuple while starting or running. Explicit band and
    # negotiated security changes still follow Lab's ordinary code path.
    change('        s_ap_wait_restart = s_enable_ap ? 1u : 0u;',
           '        if (lsw_ap_repeat(req.channel, want_wpa2)) return 0;\n'
           '        lsq_reset();\n'
           '        s_ap_wait_restart = (s_enable_ap && !lsw_ap_only) ? 1u : 0u;')
    change('        int wrc = s_api->net_wifi_ctrl(&req);',
           '        int wrc = (lsw_ap_only && !s_enable_ap && lsw_ap_conflict()) ?\n'
           '            S5_NET_ERR_BUSY : s_api->net_wifi_ctrl(&req);')
    change('        int nrc = s_api->net_get_status(&nst);',
           '        int nrc = s_api->net_get_status(&nst);\n'
           '        if (lsw_gate.owned && lsw_ap_sample(nrc == 0 ? &nst : 0) &&\n'
           '            s_api->ui_is_open && s_api->ui_is_open() && s_api->ui_invalidate)\n'
           '            s_api->ui_invalidate();')
    change('        } else if (got_net && nst.wifi_up) {',
           '        } else if (got_net && nst.wifi_up && lsw_ap_ready()) {')
    # Native sharing uses a distinct saved network. Only AP-only starts
    # explicitly request the SDK's WPA2-PSK profile. Normal Lab retains its
    # own negotiated policy, original SSID, password and persisted band.
    security = '        if (want_wpa2) req.flags |= S5_NET_WIFI_F_WPA2_ONLY;'
    change(security, '        if (lsw_ap_only) want_wpa2 = 1u;\n'+security)
    change('lab_copy_str(req.ssid, sizeof(req.ssid), s_ble.wifi_ssid, 15u);',
           'lab_copy_str(req.ssid, sizeof(req.ssid), lsw_ssid(), 15u);')
    change('lab_append_str(msg, &mp, sizeof(msg), s_ble.wifi_ssid);',
           'lab_append_str(msg, &mp, sizeof(msg), lsw_ssid());')
    change('lab_append_str(buf, &p, cap, s_ble.wifi_ssid);',
           'lab_append_str(buf, &p, cap, lsw_ssid());')
    change('else if (asec >= 2u) lab_append_str(buf, &p, cap, " WPA3");',
           'else if (asec == 2u) lab_append_str(buf, &p, cap, " WPA2/3");\n'
           '                else if (asec == 3u) lab_append_str(buf, &p, cap, " WPA3");')
    # A new pairing cannot use Lab's advertised credentials during a
    # distinct sharing session. Do not silently replace a running network.
    tr = '    TRANSLATION("lab.toast_ap_off",       S5_LANG_EN, "Standalone AP OFF"),'
    change(tr, '    TRANSLATION("lab.share_busy", S5_LANG_EN, "Turn off Share AP first"),\n'
           '    TRANSLATION("lab.share_busy", S5_LANG_ZH, "请先关闭互传独立热点"),\n'+tr)
    usb = '        if (p1 == 0x53000032u) {'
    change(usb, usb+'\n            if (lsw_ap_only) { lab_reply_now(S5_PTP_RC_GENERAL_ERROR, 0, 0u); return; }')
    change('if (from_ui && !s_ble.has_paired_uuid && !s_ble.bt_active) {',
           'if (from_ui && !lsw_ap_only && !s_ble.has_paired_uuid && !s_ble.bt_active) {')
    ble = 'static void lab_set_ble(void *ctx, int32_t new_val) {'
    change(ble, '''static int lsw_pair_blocked(void) {
    if (!lsw_ap_only) return 0;
    if (s_api && s_api->ui_is_open && s_api->ui_is_open() && s_api->ui_toast)
        s_api->ui_toast("lab.share_busy", 2000u);
    return 1;
}

'''+ble+'\n    if (new_val && lsw_pair_blocked()) return;')
    for name in ('lab_act_clear_pair(void *ctx)', 'lab_do_clear_pair(void)'):
        key = 'static void '+name+' {'
        change(key, key+'\n    if (lsw_pair_blocked()) return;')
    dirty = '    if (s_ble.wifi_band_dirty) {'
    change(dirty, '''    if (lsw_ap_only) {
        /* An event posted before BLE was closed may still be in flight. */
        s_ble.wifi_band_dirty = 0u;
        s_ble.ap_req_pending = 0u;
    }
'''+dirty)
    # AP-only state belongs to Lab and never persists. A frequency change
    # may call lab_apply_ap(1) again; keep the entire session AP-only until
    # the user explicitly disables it from Lab and re-enables normal Lab.
    change('static int32_t          s_enable_ap       = 0;',
           'static uint8_t          lsw_ap_only;\nstatic int32_t          s_enable_ap       = 0;')
    change('} else if (!s_http) {','} else if (!s_http && !lsw_ap_only) {')
    change('        if (!s_http) {\n            s_http = lab_http_start',
           '        lsw_ap_sent(req.channel, want_wpa2);\n'
           '        if (lsw_ap_only) return 0;\n        if (!s_http) {\n            s_http = lab_http_start')
    change('        lab_http_stop(&s_http);\n        s_ble.ap_notified',
           '        lsw_ap_only = 0u;\n        lsq_reset();\n        lsw_ap_forget();\n'
           '        s_ap_wait_restart = 0u;\n        lab_http_stop(&s_http);\n        s_ble.ap_notified')
    change('        if (s_api->net_is_enabled && s_api->net_is_enabled()) {',
           '        if (s_ap_net_held && s_api->net_is_enabled && s_api->net_is_enabled()) {')
    change('    int want = new_val ? 1 : 0;\n    int rc = lab_apply_ap(want);',
           '    int want = new_val ? 1 : 0;\n    if (!s_enable_ap) lsw_ap_only = 0u;\n    int rc = lab_apply_ap(want);')
    change('        if (wrc != S5_NET_OK) {',"""
        if (wrc != S5_NET_OK) {
            if (lsw_ap_only && !s_enable_ap) {
                /* No AP command was accepted. Drop only our own NET ref.
                 * Do not issue STOP or touch a pre-existing network. */
                s_ap_net_held = 0u;
                (void)s_api->net_set_enabled(0);
                return (wrc == S5_NET_ERR_BUSY) ? -4 : -2;
            }""")
    sys.path.insert(0, str(sdk / 'tools'))
    os.chdir(sdk)
    import build_devkit as dk
    work = ROOT / 'build/lab'
    mod = ROOT / 'mods'
    loader = sdk / 'sdk/include/generated/s5_plugin.ld'
    work.mkdir(parents=True, exist_ok=True)
    mod.mkdir(exist_ok=True)
    output = work / 'lumixlab.s5p'
    dk.build_s5p_plugin(None,stock,loader,work,work)
    if hashlib.sha256(output.read_bytes()).hexdigest() != ORIGINAL:
        raise RuntimeError('Different stock Lab binary; inspect SDK and toolchain')
    print('PASS unmodified Lab rebuild SHA256',ORIGINAL)
    copy = work / 'lumixlab.c'
    copy.write_bytes(source.encode('utf-8'))
    compile_stock = dk.compile_and_link
    def include_paths(*args, **kwargs):
        kwargs['extra_cflags'] += ['-I'+str(ROOT),'-I'+str(sdk / 'plugins')]
        return compile_stock(*args,**kwargs)
    dk.compile_and_link = include_paths
    try:
        dk.build_s5p_plugin(None,copy,loader,work,work)
    finally:
        dk.compile_and_link = compile_stock
    out = output.read_bytes()
    magic,abi,entry,n,bss,count,crc,flags = struct.unpack_from('<8I',out)
    if not (magic==0x33503553 and abi==3 and entry&1 and entry<n and
            not flags and len(out)==32+n+count*4 and zlib.crc32(out[32:])==crc and
            hashlib.sha256(out).hexdigest()!=ORIGINAL and stock.read_bytes()==raw):
        raise RuntimeError('Unexpected Lab build output')
    target = mod / output.name
    target.write_bytes(out)
    if target.read_bytes()!=out:
        raise RuntimeError('Lab output changed')
    print('PASS Lab LSW1/LSQ1 S5P3/CRC, size',len(out),'loaded',n+bss,'SHA256',hashlib.sha256(out).hexdigest())


if __name__=='__main__':
    if len(sys.argv)!=2:
        raise SystemExit('usage: python build_lab.py PATH_TO_SDK')
    build(Path(sys.argv[1]).resolve())
