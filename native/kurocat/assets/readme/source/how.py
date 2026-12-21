import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import catart
lang, out = sys.argv[1], sys.argv[2]
INK="#16161A"; EYE="#CAF240"; CAP="#F4F2EA"; ORG="#F6B027"; MUT="#5A605C"
SANS="-apple-system, BlinkMacSystemFont, 'Segoe UI', 'PingFang SC', 'Microsoft YaHei', 'Noto Sans CJK SC', sans-serif"
MONO="ui-monospace, SFMono-Regular, Menlo, Consolas, monospace"
L = {
 "en": dict(h=("PLATFORM","HARDWARE INPUT","NATIVE RENDERER"), out1="Transparent", out2="cat overlay",
            foot="Every key and mouse event stays in local memory · nothing is logged · network is used only to check for updates",
            desc="How KuroCat works: on each platform, low-level hardware input is read and drawn by a native renderer into a transparent overlay, all in local memory."),
 "zh": dict(h=("平台","硬件级输入","原生渲染"), out1="透明窗口", out2="猫咪叠加层",
            foot="所有键鼠信号只在本地内存中实时处理 · 不记录任何按键 · 仅检查更新时联网",
            desc="KuroCat 工作原理：各平台读取底层硬件输入，经原生渲染器绘制到透明叠加窗口，全程只在本地内存中处理。"),
 "ru": dict(h=("ПЛАТФОРМА","АППАРАТНЫЙ ВВОД","НАТИВНЫЙ РЕНДЕР"), out1="Прозрачный", out2="оверлей с котом",
            foot="Ввод обрабатывается только в памяти · нажатия не записываются · сеть нужна лишь для обновлений",
            desc="Как работает KuroCat: на каждой платформе аппаратный ввод считывается и отрисовывается нативным рендерером в прозрачном оверлее, всё только в локальной памяти."),
}[lang]
rows=[("macOS","IOHIDManager + CGEventTap","Swift · CoreGraphics"),
      ("Windows","Raw Input · RIDEV_INPUTSINK","C++17 · GDI+"),
      ("Linux / UOS","XInput2 + evdev","C++17 · GTK3 / Cairo")]
W,H=1200,466
o=[f'''<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" role="img" aria-labelledby="title desc">
  <title id="title">How KuroCat works</title>
  <desc id="desc">{L["desc"]}</desc>
  <defs>{catart.defs("how")}</defs>
  <rect width="{W}" height="{H}" rx="28" fill="{CAP}"/>
  <g font-family="{SANS}">
''']
a=o.append
cols=[64,262,660]
for x,h in zip(cols,L["h"]):
    a(f'    <text x="{x}" y="70" font-family="{MONO}" font-size="18" font-weight="600" letter-spacing="2" fill="{MUT}">{h}</text>\n')
y0,rh=96,84
for i,(p,inp,ren) in enumerate(rows):
    y=y0+i*rh
    # platform key
    a(f'''    <g transform="translate(64 {y})">
      <rect y="5" width="170" height="58" rx="12" fill="{INK}"/>
      <rect width="170" height="56" rx="12" fill="#FFFFFF" stroke="{INK}" stroke-width="2.4"/>
      <text x="85" y="36" text-anchor="middle" font-size="22" font-weight="700" fill="{INK}">{p}</text>
    </g>
    <path d="M238 {y+28} H258" stroke="{INK}" stroke-width="2.4"/>
    <g transform="translate(262 {y})">
      <rect width="372" height="56" rx="12" fill="{INK}"/>
      <text x="22" y="35" font-family="{MONO}" font-size="20" fill="{CAP}">{inp}</text>
    </g>
    <path d="M638 {y+28} H656" stroke="{INK}" stroke-width="2.4"/>
    <g transform="translate(660 {y})">
      <rect width="276" height="56" rx="12" fill="#FFFFFF" stroke="{INK}" stroke-width="2.4"/>
      <text x="22" y="35" font-family="{MONO}" font-size="20" fill="{INK}">{ren}</text>
    </g>
    <path d="M940 {y+28} C984 {y+28} 990 {y0+rh+28} 1010 {y0+rh+28}" stroke="{INK}" stroke-width="2.4" fill="none"/>
''')
# output: mini cat head on overlay window
cx,cy=1080,y0+rh+28
a(f'''    <g id="overlay">
      <g transform="translate({1080-621*0.1121:.1f} {cy-6-631*0.1121:.1f}) scale(0.1121)">
{catart.icon_art(prefix="how")}
      </g>
      <text x="1080" y="{cy+106}" text-anchor="middle" font-size="18" font-weight="600" fill="{INK}">{L["out1"]}</text>
      <text x="1080" y="{cy+130}" text-anchor="middle" font-size="18" font-weight="600" fill="{INK}">{L["out2"]}</text>
    </g>
''')
fy=y0+3*rh+34
a(f'''    <rect x="64" y="{fy}" width="1072" height="2" fill="{INK}" opacity="0.12"/>
    <circle cx="74" cy="{fy+40}" r="7" fill="{ORG}"/>
    <text x="94" y="{fy+47}" font-size="19" fill="{INK}">{L["foot"]}</text>
  </g>
</svg>
''')
open(out,"w").write("".join(o))
