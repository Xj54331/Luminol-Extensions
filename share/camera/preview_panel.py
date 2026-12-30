# SPDX-License-Identifier: GPL-3.0-only
"""Render an offline comparison of captured LumiShare HUD commands.

python -B preview_panel.py build/panel.json -o build/panel.html [--png build/panel.png]
No card or camera access. A browser is only used for the optional screenshot.
"""
import argparse
import html
import json
from pathlib import Path
import random


# s5_ui_render.c ui_color_rgba(), ui_style_px() and ui_char_width_px().
COLORS = ('#fafafa', '#191919', '#a8a8a8', '#ffb316', '#00d872', '#f74040', '#33e6f2')
ASCII_32 = (
    10,10,13,20,19,27,23,8,12,12,16,20,10,12,10,13,
    19,19,19,19,19,19,19,19,19,19,10,10,20,20,20,18,
    29,22,22,22,23,20,19,24,23,10,17,22,19,27,23,25,
    21,25,22,21,20,23,21,29,21,20,20,12,13,12,18,18,
    11,18,19,17,19,18,12,19,19,9,9,18,9,28,19,19,
    19,19,13,16,12,19,17,25,17,17,16,13,10,13,20,
)
assert len(ASCII_32) == 95


def advances(text, px):
    width, xs = 0, []
    for char in text:
        xs.append(str(width))
        cp = ord(char)
        units = ASCII_32[cp - 32] if 32 <= cp <= 126 else 32 if cp >= 0x2e80 else 18
        width += (px * units + 16) >> 5
    return ' '.join(xs)


def render_command(cmd):
    if not isinstance(cmd, list) or not cmd:
        raise ValueError('expected a nonempty draw command array')
    if cmd[0] == 'box' and len(cmd) == 7 and all(type(v) is int for v in cmd[1:]):
        _, x, y, w, h, r, rgba = cmd
        if w < 0 or h < 0:
            raise ValueError('negative box extent')
        return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{max(0,r)}" '
                f'fill="#{rgba & 0xffffffff:08x}"/>')
    if (cmd[0] == 'text' and len(cmd) == 6 and all(type(v) is int for v in cmd[1:5])
            and isinstance(cmd[5], str)):
        _, x, y, style, color, text = cmd
        if not text:
            return ''
        px = 24 if style == 1 else 32
        fill = COLORS[color] if 0 <= color < len(COLORS) else COLORS[0]
        # The firmware's FDL origin is the top-left. Browser font outlines
        # differ, so retain the measured character origins and ink centre.
        return (f'<text transform="translate({x} {y})" x="{advances(text,px)}" '
                f'y="{(px-1)*0.5}" font-size="{px}" fill="{fill}" '
                f'dominant-baseline="central" xml:space="preserve">{html.escape(text)}</text>')
    raise ValueError(f'unsupported or malformed {cmd[0]!r} command')


def landscape():
    """Generate one deterministic 960x640 illustration, shared by all views."""
    rng = random.Random(508)
    out = ['''<defs>
<linearGradient id="sky" x2="0" y2="1">
 <stop stop-color="#19293f"/><stop offset=".45" stop-color="#526683"/>
 <stop offset=".8" stop-color="#cc8e83"/><stop offset="1" stop-color="#ffc77d"/>
</linearGradient>
<linearGradient id="water" x2=".04" y2="1">
 <stop stop-color="#b99689"/><stop offset=".23" stop-color="#716e80"/>
 <stop offset=".53" stop-color="#42526b"/><stop offset="1" stop-color="#17283c"/>
</linearGradient>
<radialGradient id="gold">
 <stop stop-color="#ffbb68" stop-opacity=".95"/>
 <stop offset=".38" stop-color="#fd9470" stop-opacity=".53"/>
 <stop offset="1" stop-color="#dc7881" stop-opacity="0"/>
</radialGradient>
<linearGradient id="mist" x2="0" y2="1">
 <stop stop-color="#dba995" stop-opacity="0"/><stop offset="1" stop-color="#ffd29c" stop-opacity=".42"/>
</linearGradient>
<g id="scene">
<rect width="960" height="405" fill="url(#sky)"/>
<ellipse cx="734" cy="264" rx="441" ry="250" fill="url(#gold)"/>
<circle cx="734" cy="250" r="34" fill="#ffe1a7"/>
<circle cx="734" cy="250" r="33" fill="#fff3c7"/>
''']
    for _ in range(48):
        x, y = rng.randrange(-105, 960), rng.randrange(73, 275)
        w, h = rng.randrange(42, 275), rng.randrange(1, 7)
        out.append(f'<path d="M{x} {y} q{w//3} {-h} {w} {-h//2} Q{x+w//3} {y+h} {x} {y}" '
                   f'fill="#ffe0c3" opacity="{rng.uniform(.025,.15):.2f}"/>')

    def ridge(points, color, roughness=0.07):
        # Midpoint displacement keeps all hand-picked peaks intact.
        def span(x, y, z, t):
            if z-x <= 3:
                return f'L{z} {t}'
            m = (x+z)//2
            a = round((y+t)/2 + rng.gauss(0, (z-x)**.75*roughness))
            return span(x, y, m, a) + span(m, a, z, t)
        line = ''.join(span(*a, *b) for a, b in zip(points, points[1:]))
        out.append(f'<path d="M{points[0][0]} {points[0][1]}{line}V404H0Z" fill="{color}"/>')

    ridge([(0,214),(230,252),(315,195),(439,290),(530,235),(594,284),(641,270),
           (698,305),(791,264),(824,273),(905,209),(960,229)], '#8a6873', .22)
    out.append('<rect y="220" width="960" height="184" fill="url(#mist)"/>')
    ridge([(0,148),(189,206),(300,295),(372,270),(504,342),(578,312),(677,350),
           (722,337),(779,318),(838,288),(891,281),(960,235)], '#514e66', .19)
    out.append('<rect y="285" width="960" height="119" fill="url(#mist)"/>')
    ridge([(0,200),(145,260),(210,248),(332,329),(431,332),(587,388),
           (698,368),(820,331),(899,317),(960,271)], '#30394f', .15)
    out.append('<rect y="320" width="960" height="84" fill="url(#mist)"/>')
    ridge([(0,236),(140,291),(250,350),(319,359),(478,402),(562,404),
           (714,396),(860,367),(960,321)], '#202f45', .09)
    out.append('''<rect y="404" width="960" height="236" fill="url(#water)"/>
<clipPath id="lake"><rect y="404" width="960" height="236"/></clipPath>
<ellipse clip-path="url(#lake)" cx="734" cy="412" rx="150" ry="158" opacity=".65" fill="url(#gold)"/>
<path d="M0 404H468L319 420L250 424L140 449L0 463Z M720 404H960V436L867 416Z" opacity=".72" fill="#2a364c"/>''')
    for _ in range(370):
        y = rng.randrange(406, 640)
        x = rng.randrange(960)
        w = rng.randrange(4, 115)
        out.append(f'<path d="M{x} {y}l{w} .4" stroke="{rng.choice(("#f4d0bf","#071a33"))}" '
                   f'opacity="{rng.uniform(.04,.22):.2f}"/>')
    for _ in range(148):
        y = rng.randrange(404, 573)
        width = rng.randint(2,20)
        x = 734 + int(rng.gauss(0, 12+(y-404)*.19)) - width//2
        alpha = rng.uniform(.22,.95)*(573-y)/159
        out.append(f'<path d="M{x} {y}h{width}" stroke="#ffda97" opacity="{alpha:.2f}"/>')
    out.append('''<g fill="#122437"><path d="M615 486 Q649 491 684 484 L676 492 Q653 495 624 492Z"/>
<path d="M646 488L649 424L650 488ZM654 476L654 438L673 476Z"/>
<path d="M645 478L646 440L625 478Z" fill="#e0ada1"/>
<path d="M622 496Q648 493 678 495Q663 499 622 496M645 502H654L650 520Z" opacity=".36"/></g>
<path d="M0 482Q44 508 114 517T296 587L372 613L455 640H0ZM960 548L858 597L751 632L674 640H960Z" fill="#0f1e31"/>''')
    for group in range(2):
        for _ in range(96):
            along=rng.uniform(0,1)
            x=int(340*along) if not group else int(960-197*along)
            y=int(490+135*along) if not group else int(558+81*along)
            h=int((1-along)*rng.uniform(37,140))+16
            out.append(f'<path transform="translate({x} {y}) scale({h/100:.2f})" fill="#0f1e31" '
                       'd="M0 -100L-9 -63L-5 -65L-15 -38L-9 -41L-19 -15L-10 -18L-20 5H20L10 -20L17 -18L8 -42L14 -40L4 -65L8 -62Z"/>')
    out.append('</g></defs>')
    return ''.join(out)

TITLES = {
    'open':'当前照片', 'ready':'当前照片', 'idle':'当前照片',
    'wifi':'连接热点', 'hotspot':'连接热点', 'connecting':'连接热点',
    'scan':'搜索附近设备', 'scanning':'搜索附近设备', 'search':'搜索附近设备',
    'empty':'未发现设备', 'none':'未发现设备', 'peers':'选择接收设备',
    'devices':'选择接收设备', 'list':'选择接收设备', 'select':'选择接收设备',
    'confirm':'确认发送', 'invite':'等待接收', 'waiting':'等待接收',
    'sending':'发送原片', 'progress':'传输进度', 'transfer':'发送原片',
    'done':'发送完成', 'success':'发送完成', 'error':'发送失败',
    'cancel':'已取消', 'reject':'手机已拒收',
}

HEAD = '''<!doctype html>
<html lang="zh-CN"><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'">
<title>互传 · 回放页 FN2</title>
<style>
*{box-sizing:border-box}
body{margin:0;background:#101215;color:#f8fafb;font:16px/1.5 "HarmonyOS Sans SC","PingFang SC","Microsoft YaHei",sans-serif}
main{width:min(96%,1980px);margin:0 auto;padding:32px 18px}
header,nav,aside,figcaption,footer,dialog section{display:flex;align-items:center;gap:14px}
header{justify-content:space-between;padding-bottom:22px;border-bottom:1px solid #383a40;flex-wrap:wrap}
h1{font-size:25px;margin:0;font-weight:600;letter-spacing:.03em}
.brand{font:700 29px/1 Arial,sans-serif;letter-spacing:-.055em;display:flex;align-items:center}
.brand:before{content:"";width:6px;height:24px;display:inline-block;background:#ffb316;box-shadow:9px 0 #ffb316;transform:skew(-14deg);margin:0 20px 0 4px}
header nav{gap:18px}
header nav:after{content:"";order:1;height:22px;width:1px;background:#4c5056}
h1{order:2}
button{color:inherit;font:inherit;cursor:pointer;border:1px solid #4b4f55;background:#23262a;padding:7px 14px;border-radius:6px}
button:hover{background:#383b41}
button:focus-visible{outline:2px solid #ffb316;outline-offset:3px}
button[aria-pressed=true]{color:#ffbd44}
.model,footer{color:#a9aeb8;font-size:15px}
.model{font:15px/1.5 Arial,sans-serif;letter-spacing:.04em}
article{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:30px 24px;margin:24px 0 32px}
article:has(figure:only-child){grid-template-columns:minmax(0,960px);justify-content:center}
figure{margin:0}
figcaption{font-size:19px;margin:0 0 10px;font-weight:600;gap:10px}
.num{font:600 17px/1.5 Consolas,monospace;color:#ffb316;font-variant-numeric:tabular-nums}
.screen{display:block;width:100%;padding:0;overflow:hidden;border-radius:5px;border:0;position:relative;background:#151b21;cursor:zoom-in}
.screen:after{position:absolute;content:"";inset:0;box-shadow:inset 0 0 0 1px #ffffff1a;border-radius:inherit}
.frame{display:block;width:100%;height:auto;aspect-ratio:3/2;background:#44474c}
.frame text{font-family:Arial,"HarmonyOS Sans SC","Microsoft YaHei","PingFang SC","Noto Sans CJK SC",sans-serif;
font-weight:500;font-kerning:none;font-variant-ligatures:none;white-space:pre}
.flat .scenery{display:none}
footer{border-top:1px solid #383a40;padding-top:17px;justify-content:space-between;flex-wrap:wrap}
dialog{padding:18px 20px;width:min(1000px,95vw,138vh);background:#191c21;color:white;border:1px solid #44474c;border-radius:12px}
dialog::backdrop{background:#020407df}
dialog section{justify-content:space-between;margin-bottom:14px}
dialog strong{font-size:19px}
dialog nav{gap:8px}
dialog button{font-size:15px}
@media(max-width:850px){main{width:100%;padding:20px 14px}article{grid-template-columns:1fr;gap:20px}.brand{font-size:24px}h1{font-size:20px}
aside{width:100%;justify-content:space-between}dialog section{flex-wrap:wrap}button{padding:5px 10px}figcaption{font-size:17px}footer{font-size:14px}}
@media print{body{print-color-adjust:exact}aside button,footer span:last-child{display:none}figure{break-inside:avoid}}
</style>
<body>
<svg xmlns="http://www.w3.org/2000/svg" width="0" height="0" style="position:absolute" aria-hidden="true">'''
HEADER = '''</svg>
<main>
<header><nav><div class="brand">互传</div><h1>回放页 · FN2</h1></nav>
<aside><span class="model">LUMIX DC-S5　/　960 × 640</span>
<button id="bg" type="button" aria-pressed="false">隐藏模拟背景</button></aside></header>
<article>
'''
TAIL = '''</article>
<footer><span>按插件绘图指令还原。山水为模拟背景，字体与相机略有差异。</span><span>点击画面放大，使用 ← → 切换</span></footer>
</main>
<dialog aria-labelledby="caption"><section><strong id="caption"></strong>
<nav><button id="prev">← 上一张</button><button id="next">下一张 →</button><button id="close">关闭</button></nav>
</section><div id="large"></div></dialog>
<script>
const get=id=>document.getElementById(id), dialog=document.querySelector('dialog'),
    scenes=Array.from(document.querySelectorAll('figure'));
let index=0;
function show(i){
    index=(i+scenes.length)%scenes.length;
    const scene=scenes[index];
    get('caption').textContent=scene.querySelector('figcaption').textContent;
    get('large').replaceChildren(scene.querySelector('.frame').cloneNode(true));
    if(!dialog.open)dialog.showModal();
}
scenes.forEach((s,i)=>s.querySelector('button').onclick=()=>show(i));
get('bg').onclick=()=>{
    const flat=document.body.classList.toggle('flat');
    get('bg').textContent=flat?'显示模拟背景':'隐藏模拟背景';
    get('bg').setAttribute('aria-pressed',String(flat));
};
if(scenes.length===1)get('prev').hidden=get('next').hidden=true;
get('prev').onclick=()=>show(index-1);
get('next').onclick=()=>show(index+1);
get('close').onclick=()=>dialog.close();
dialog.onkeydown=e=>{
    if(e.key==='ArrowLeft')show(index-1);
    if(e.key==='ArrowRight')show(index+1);
};
dialog.onclick=e=>{
    const r=dialog.getBoundingClientRect();
    if(e.target===dialog&&(e.clientX<r.left||e.clientX>r.right||e.clientY<r.top||e.clientY>r.bottom))dialog.close();
};
</script></body></html>
'''


def build(paths):
    frames = []
    for path in paths:
        obj = json.loads(path.read_text(encoding='utf-8-sig'))
        if not isinstance(obj, dict) or not obj:
            raise ValueError(f'{path.name}: expected a JSON object of named scenes')
        for key, commands in obj.items():
            if not isinstance(commands, list):
                raise ValueError(f'{key}: expected an array of draw commands')
            title = html.escape(TITLES.get(key.lower(), key))
            parts = []
            for i, cmd in enumerate(commands):
                try:
                    parts.append(render_command(cmd))
                except ValueError as exc:
                    raise ValueError(f'{path.name} / {key} / #{i + 1}: {exc}') from exc
            frames.append(f'''<figure><figcaption><span class="num">{len(frames)+1:02}</span> {title}</figcaption>
<button type="button" class="screen" aria-label="放大 {title}">
<svg class="frame" viewBox="0 0 960 640" xmlns="http://www.w3.org/2000/svg" aria-hidden="true">
<use class="scenery" href="#scene"/>
{''.join(parts)}
</svg></button></figure>''')
    return HEAD + landscape() + HEADER + '\n'.join(frames) + TAIL, len(frames)


def screenshot(source, dest, width):
    from playwright.sync_api import sync_playwright
    with sync_playwright() as p:
        options = {'headless':True, 'args':['--disable-background-networking']}
        if not Path(p.chromium.executable_path).is_file():
            options['channel'] = 'chrome'
        with p.chromium.launch(**options) as browser:
            page = browser.new_page(viewport={'width':width,'height':520}, offline=True)
            page.goto(source.resolve().as_uri(),wait_until='load')
            page.evaluate('document.fonts.ready')
            page.evaluate("""() => {
                document.getElementById('bg').remove();
                document.querySelector('footer span:last-child').remove();
            }""")
            page.screenshot(path=str(dest),type='png',full_page=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inputs',nargs='+',type=Path)
    parser.add_argument('-o','--output',type=Path)
    parser.add_argument('--png',type=Path,help='Optional contact sheet via local Playwright')
    parser.add_argument('--width',type=int,default=1640,help='Browser viewport width for --png')
    args = parser.parse_args()
    dst = args.output or args.inputs[0].with_suffix('.html')
    if dst.suffix.lower() != '.html' or (args.png and args.png.suffix.lower() != '.png'):
        parser.error('Expected .html and optional .png outputs')
    body,count = build(args.inputs)
    dst.parent.mkdir(parents=True,exist_ok=True)
    dst.write_text(body,encoding='utf-8')
    print(f'Wrote {count} HUD scenes to {dst}')
    if args.png:
        args.png.parent.mkdir(parents=True,exist_ok=True)
        screenshot(dst,args.png,args.width)
        print(f'Wrote {args.png}')


if __name__ == '__main__':
    main()
