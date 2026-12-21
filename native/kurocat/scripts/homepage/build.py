#!/usr/bin/env python3
"""Render the kurocat.cc homepage and self-hosted download center (zh + en) from templates.

    python3 scripts/homepage/build.py

Inputs (this folder): template.html, download-template.html, zh.json, en.json, release.json,
        fonts/ZCOOLKuaiLe-Regular.ttf, ../../homepage/assets/skins/index.json
Outputs: homepage/index.html, homepage/en/index.html,
         homepage/download/index.html, homepage/en/download/index.html,
         homepage/download/download-manifest.json,
         homepage/assets/fonts/zcool-kuaile-subset.woff2 (only the glyphs the headlines use)

The skin wall comes from homepage/assets/skins/index.json; refresh it (and the images) with
`node scripts/homepage/render-skins.mjs` whenever the workshop gains skins.

Update release.json when a new version ships; the download links, sizes, checksums,
download-manifest.json and JSON-LD version all come from it. The FAQ list in each language
file feeds both the visible FAQ and the FAQPage JSON-LD, so they stay in sync.
"""
import hashlib
import html
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
OUT = {"zh": ROOT / "homepage" / "index.html", "en": ROOT / "homepage" / "en" / "index.html"}
DL_OUT = {"zh": ROOT / "homepage" / "download" / "index.html", "en": ROOT / "homepage" / "en" / "download" / "index.html"}
MG_OUT = {"zh": ROOT / "homepage" / "macos-guide" / "index.html", "en": ROOT / "homepage" / "en" / "macos-guide" / "index.html"}
MANIFEST_OUT = ROOT / "homepage" / "download" / "download-manifest.json"

ASSET_KEYS = {
    "mac": "mac", "win": "win",
    "debamd": "linDebAmd", "taramd": "linTarAmd",
    "debarm": "linDebArm", "tararm": "linTarArm",
}
ELECTRON_MAX_KB = 150 * 1024


def strip_tags(s):
    return re.sub(r"<[^>]+>", "", s)


def kb(n_bytes):
    return f"{int(n_bytes / 1024 + 0.5)} KB"  # half-up, so 818.5 KiB reads 819 KB everywhere


def asset_hash():
    """Cache-busting key: changes whenever any shipped script, style or skin bundle changes."""
    h = hashlib.sha1()
    home = ROOT / "homepage"
    for name in ("site.css", "site.js", "download/download.css", "download/download.js",
                 "pet/spec.js", "pet/renderer.js", "pet/web-pet.js", "pet/skins.json",
                 "assets/skins/index.json"):
        p = home / name
        if p.exists():
            h.update(p.read_bytes())
    return h.hexdigest()[:10]


def release_values(rel):
    tag = rel["tag"]
    v = {
        "version": rel["version"],
        "tag": tag,
        "date": rel["date"],
        "mirror": rel["downloadPage"],
        "build": asset_hash(),
    }
    for short, key in ASSET_KEYS.items():
        a = rel["assets"][key]
        v[f"{short}_file"] = a["file"]
        v[f"{short}_size"] = kb(a["bytes"])
        v[f"{short}_sha"] = a["sha256"]
        v[f"{short}_cn"] = rel["originFile"].format(tag=tag, file=a["file"])
        v[f"{short}_gh"] = rel["github"].format(tag=tag, file=a["file"])
        v[f"{short}_ratio"] = f"{(a['bytes'] / 1024) / ELECTRON_MAX_KB:.5f}"
    return v


def write_download_manifest(rel):
    tag = rel["tag"]
    manifest = {
        "schemaVersion": 1,
        "version": rel["version"],
        "tag": tag,
        "date": rel["date"],
        "originPathTemplate": rel["originFile"],
        "githubUrlTemplate": rel["github"],
        "releasePageUrl": rel["releasePage"].format(tag=tag),
        "assets": {},
    }
    for key, a in rel["assets"].items():
        manifest["assets"][key] = {
            "file": a["file"],
            "bytes": a["bytes"],
            "sha256": a["sha256"],
            "originUrl": rel["originFile"].format(tag=tag, file=a["file"]),
            "githubUrl": rel["github"].format(tag=tag, file=a["file"]),
        }
    MANIFEST_OUT.parent.mkdir(parents=True, exist_ok=True)
    MANIFEST_OUT.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"wrote {MANIFEST_OUT.relative_to(ROOT)} ({MANIFEST_OUT.stat().st_size} bytes)")


def faq_html(items):
    out = []
    for i, (q, a) in enumerate(items):
        out.append(
            f'          <details class="qa"{" open" if i == 0 else ""}>\n'
            f'            <summary><span>{html.escape(q)}</span><svg class="i i-xs" aria-hidden="true"><use href="#i-down" /></svg></summary>\n'
            f'            <p>{html.escape(a)}</p>\n'
            f'          </details>'
        )
    return "\n".join(out)


def memorial_letter_html(paragraphs):
    out = []
    last = len(paragraphs) - 1
    for i, para in enumerate(paragraphs):
        cls = ' class="memorial-closing"' if i == last else ""
        out.append(f"        <p{cls}>{para}</p>")
    return "\n".join(out)


def memorial_actions_html(d):
    tr = d["memorial_tracker"]
    out = [
        f'        <a class="memorial-tracker" href="{html.escape(tr["url"])}" target="_blank" rel="noopener noreferrer">',
        f'          <div class="memorial-tracker-main">',
        f'            <span class="memorial-tracker-badge"><span class="memorial-live-dot" aria-hidden="true"></span>{html.escape(tr["badge"])}</span>',
        f'            <strong class="memorial-tracker-title">{html.escape(tr["title"])}</strong>',
        f'            <span class="memorial-tracker-desc">{html.escape(tr["desc"])}</span>',
        f'          </div>',
        f'          <span class="memorial-tracker-cta"><span>{html.escape(tr["cta"])}</span><svg class="i i-xs" aria-hidden="true"><use href="#i-out" /></svg></span>',
        f'        </a>',
        '        <ol class="memorial-steps">',
    ]
    for step in d["memorial_steps"]:
        out.append('          <li class="memorial-step">')
        out.append(
            f'            <div class="memorial-step-head">'
            f'<span class="memorial-step-tag">{html.escape(step["tag"])}</span>'
            f'<h5>{html.escape(step["title"])}</h5>'
            f'</div>'
        )
        if step.get("desc"):
            out.append(f'            <p class="memorial-step-desc">{step["desc"]}</p>')
        if step.get("links"):
            out.append('            <div class="memorial-links">')
            for link in step["links"]:
                out.append(
                    f'              <a class="memorial-link" href="{html.escape(link["url"])}" target="_blank" rel="noopener noreferrer">'
                    f'<span class="memorial-link-copy">'
                    f'<strong>{html.escape(link["title"])}</strong>'
                    f'<small>{html.escape(link["desc"])}</small>'
                    f'</span>'
                    f'<svg class="i i-xs memorial-link-ico" aria-hidden="true"><use href="#i-out" /></svg>'
                    f'</a>'
                )
            out.append('            </div>')
        if step.get("warn"):
            out.append(f'            <p class="memorial-warn">{html.escape(step["warn"])}</p>')
        out.append('          </li>')
    out.append('        </ol>')
    return "\n".join(out)


WORKSHOP_PLAZA = "https://workshop.kurocat.cc/#plaza"
# Every string the pages set in the display face: headlines, pills, buttons, card titles of the
# plugin market & download center and the footer headings. Body copy stays on the system stack.
DISPLAY_KEYS = (
    "hero_h_a", "hero_h_b", "free", "ribbon", "s1_t", "s2_t", "s3_t", "s4_t", "s5_t",
    "skins_h", "dl_h", "faq_h", "close_h", "nav_skins", "nav_workshop", "nav_plugins_pill",
    "nav_reward", "hero_try", "hero_dl", "s5_link", "skins_ws", "skins_plaza", "skins_plugins",
    "pl_h", "pl1_t", "pl2_t", "pl3_t", "pl4_t", "pl5_t", "pl6_t", "pl6_cta",
    "dl_cn", "lin_tar", "close_dl", "close_plugins", "mac_t", "win_t", "lin_t",
    "modes_h", "mode_gamepad", "mode_tablet", "mode_music",
    "foot_c1", "foot_c2", "foot_c3", "foot_c4", "rw_t",
    "dlp_nav_home", "dlp_nav_obs", "dlp_nav_skins_guide", "dlp_nav_changelog",
    "dlp_h", "dlp_rec_fallback_t", "dlp_rec_btn",
    "dlp_origin_btn", "dlp_verify_h", "dlp_next_h", "dlp_next_pl_t", "dlp_next_ws_t", "dlp_next_obs_t",
)


def skins_manifest():
    return json.loads((ROOT / "homepage" / "assets" / "skins" / "index.json").read_text(encoding="utf-8"))["skins"]


def wall_html(lang, d, skins):
    out = []
    for s in skins:
        title = s.get("titleEn") if lang == "en" and s.get("titleEn") else s["title"]
        tag = f'<span class="card-tag">{html.escape(d["wall_official"])}</span>' if s["official"] else ""
        alt = d["wall_alt"].replace("{t}", title)
        out.append(
            f'          <li class="card" style="--body:{html.escape(s["body"])}">'
            f'<a href="{WORKSHOP_PLAZA}" target="_blank" rel="noopener">'
            f'<img src="{d["base"]}assets/skins/{s["id"]}.webp" width="{s["w"]}" height="{s["h"]}" alt="{html.escape(alt)}" loading="lazy" decoding="async" />'
            f'<span class="card-cap"><span class="card-t">{html.escape(title)}</span>'
            f'<span class="card-a">{html.escape(s["author"])}</span>{tag}</span></a></li>'
        )
    return "\n".join(out)


def subset_display_font():
    """Cut ZCOOL KuaiLe down to the glyphs the Chinese headlines use (about 20-35 KB instead of 1.5 MB)."""
    src = HERE / "fonts" / "ZCOOLKuaiLe-Regular.ttf"
    dst = ROOT / "homepage" / "assets" / "fonts" / "zcool-kuaile-subset.woff2"
    text = set("0123456789")
    for lang in ("zh", "en"):
        d = json.loads((HERE / f"{lang}.json").read_text(encoding="utf-8"))
        for k in DISPLAY_KEYS:
            text.update(ch for ch in strip_tags(d[k]) if ord(ch) > 0x2E7F)
        text.update(ch for ch in d["js"]["dl_for"] if ord(ch) > 0x2E7F)
    try:
        from fontTools import subset
    except ImportError:
        if dst.exists():
            print("fontTools missing; keeping the existing display-font subset")
            return
        sys.exit("pip install fonttools brotli  (needed once to subset the Chinese display font)")
    opts = subset.Options()
    opts.flavor = "woff2"
    opts.layout_features = ["*"]
    font = subset.load_font(str(src), opts)
    sub = subset.Subsetter(opts)
    sub.populate(text="".join(sorted(text)))
    sub.subset(font)
    dst.parent.mkdir(parents=True, exist_ok=True)
    subset.save_font(font, str(dst), opts)
    print(f"wrote {dst.relative_to(ROOT)} ({dst.stat().st_size // 1024} KB, {len(text)} glyphs)")


OFFICIAL_SAME_AS = [
    "https://kurocat.cc/",
    "https://workshop.kurocat.cc/",
    "https://github.com/chanke17/KuroCat",
    "https://github.com/chanke17/KuroCat-Workshop",
    "https://github.com/chanke17/homebrew-tap",
    "https://x.com/ChankeDoki",
]


def jsonld(lang, d, v):
    zh = lang == "zh"
    graph = [
        {
            "@type": "Person", "@id": "https://kurocat.cc/#creator", "name": "chanke17",
            "url": "https://github.com/chanke17",
            "sameAs": [
                "https://github.com/chanke17",
                "https://github.com/chanke17/KuroCat",
                "https://x.com/ChankeDoki",
            ],
        },
        {
            "@type": "Organization", "@id": "https://kurocat.cc/#organization", "name": "KuroCat",
            "alternateName": ["KuroCat 官网", "KuroCat Official Website", "kurocat.cc"],
            "url": "https://kurocat.cc/",
            "logo": "https://kurocat.cc/assets/favicon-192.png",
            "founder": {"@id": "https://kurocat.cc/#creator"},
            "sameAs": OFFICIAL_SAME_AS,
        },
        {
            "@type": "WebSite", "@id": "https://kurocat.cc/#website", "name": "KuroCat",
            "alternateName": [
                "KuroCat 官网",
                "KuroCat 官方网站",
                "KuroCat Official Website",
                "kurocat.cc",
                "KuroCat 桌宠",
                "KuroCat Desktop Pet",
                "Kuro Cat",
            ],
            "url": "https://kurocat.cc/", "inLanguage": ["zh-CN", "en"],
            "publisher": {"@id": "https://kurocat.cc/#organization"},
        },
        {
            "@type": "WebPage", "@id": f"{d['canonical']}#webpage", "url": d["canonical"],
            "name": d["meta_title"], "description": d["meta_desc"],
            "inLanguage": d["html_lang"],
            "isPartOf": {"@id": "https://kurocat.cc/#website"},
            "about": {"@id": "https://kurocat.cc/#software"},
            "primaryImageOfPage": {"@type": "ImageObject", "url": d["og_image"], "width": 1200, "height": 630},
            "dateModified": v["date"],
        },
        {
            "@type": "SoftwareApplication", "@id": "https://kurocat.cc/#software", "name": "KuroCat",
            "identifier": "github:chanke17/KuroCat",
            "disambiguatingDescription": d.get("disambiguating_desc", ""),
            "alternateName": [
                "KuroCat 官网",
                "KuroCat 官方网站",
                "KuroCat Official Website",
                "kurocat.cc",
                "Kuro Cat",
                "KuroCat 桌面萌猫",
                "KuroCat Desktop Cat Pet",
            ],
            "applicationCategory": "UtilitiesApplication",
            "operatingSystem": "macOS 11+, Windows 7 SP1, Windows 8, Windows 10, Windows 11, Linux, UnionTech UOS 20, Kylin V10",
            "softwareVersion": v["version"],
            "dateModified": v["date"],
            "fileSize": v["win_size"].replace(" ", ""),
            "license": "https://opensource.org/licenses/MIT",
            "isAccessibleForFree": True,
            "offers": {"@type": "Offer", "price": "0", "priceCurrency": "CNY" if zh else "USD"},
            "url": d["canonical"],
            "downloadUrl": d["dl_page_canonical"],
            "installUrl": "https://github.com/chanke17/KuroCat/releases/latest",
            "codeRepository": "https://github.com/chanke17/KuroCat",
            "sameAs": OFFICIAL_SAME_AS,
            "image": d["og_image"],
            "screenshot": [
                "https://kurocat.cc/assets/preview_siamese.jpg",
                "https://kurocat.cc/assets/preview_black.jpg",
                "https://kurocat.cc/assets/preview_orangeWhite.jpg",
            ],
            "featureList": [strip_tags(d[k]) for k in ("s1_t", "s2_t", "s3_t", "s4_t", "modes_h", "s5_t", "skins_h", "pl_h")],
            "description": d["meta_desc"],
            "inLanguage": d["html_lang"],
            "author": {"@id": "https://kurocat.cc/#creator"},
            "publisher": {"@id": "https://kurocat.cc/#organization"},
        },
        {
            "@type": "FAQPage",
            "inLanguage": d["html_lang"],
            "mainEntity": [
                {"@type": "Question", "name": q, "acceptedAnswer": {"@type": "Answer", "text": a}}
                for q, a in d["faq"]
            ],
        },
    ]
    text = json.dumps({"@context": "https://schema.org", "@graph": graph}, ensure_ascii=False, indent=2)
    return text.replace("</", "<\\/")


def dl_jsonld(lang, d, v):
    zh = lang == "zh"
    home_url = "https://kurocat.cc/" if zh else "https://kurocat.cc/en/"
    home_name = "KuroCat 官网" if zh else "KuroCat Official"
    dl_name = "国内高速下载中心" if zh else "Download Center"
    graph = [
        {
            "@type": "BreadcrumbList",
            "itemListElement": [
                {"@type": "ListItem", "position": 1, "name": home_name, "item": home_url},
                {"@type": "ListItem", "position": 2, "name": dl_name, "item": d["dl_page_canonical"]},
            ],
        },
        {
            "@type": "WebPage",
            "@id": f"{d['dl_page_canonical']}#webpage",
            "url": d["dl_page_canonical"],
            "name": d["dlp_title"],
            "description": d["dlp_desc"],
            "inLanguage": d["html_lang"],
            "isPartOf": {"@id": "https://kurocat.cc/#website"},
            "dateModified": v["date"],
        },
        {
            "@type": "SoftwareApplication",
            "name": "KuroCat",
            "applicationCategory": "UtilitiesApplication",
            "operatingSystem": "macOS 11+, Windows 7 SP1, Windows 8, Windows 10, Windows 11, Linux, UnionTech UOS 20, Kylin V10",
            "softwareVersion": v["version"],
            "dateModified": v["date"],
            "license": "https://opensource.org/licenses/MIT",
            "isAccessibleForFree": True,
            "offers": {"@type": "Offer", "price": "0", "priceCurrency": "CNY" if zh else "USD"},
            "downloadUrl": d["dl_page_canonical"],
            "codeRepository": "https://github.com/chanke17/KuroCat",
            "sameAs": OFFICIAL_SAME_AS,
        },
    ]
    text = json.dumps({"@context": "https://schema.org", "@graph": graph}, ensure_ascii=False, indent=2)
    return text.replace("</", "<\\/")


def dl_i18n_js(d):
    return json.dumps({
        "rec_kicker": d["dlp_rec_kicker"],
        "dl_for": d["js"]["dl_for"],
        "os_short_mac": d["js"]["os_mac"],
        "os_short_win": d["js"]["os_win"],
        "os_short_linux": d["js"]["os_linux"],
        "os_title_mac": d["mac_t"],
        "os_title_win": d["win_t"],
        "os_title_linux": d["lin_t"],
        "os_desc_mac": d["mac_req"],
        "os_desc_win": d["win_req"],
        "os_desc_linux": d["lin_req"],
        "copied": d["js"]["copied"],
        "cmd_copied": d["dlp_cmd_copied"],
        "copy_fail": d["js"]["copy_fail"],
    }, ensure_ascii=False).replace("</", "<\\/")


def substitute(tpl_path, values, lang):
    tpl = tpl_path.read_text(encoding="utf-8")
    missing = set()

    def sub(m):
        key = m.group(1)
        if key not in values:
            missing.add(key)
            return m.group(0)
        return values[key]

    page = re.sub(r"\{\{\s*(@?[\w.]+)\s*\}\}", sub, tpl)
    if missing:
        sys.exit(f"[{lang}:{tpl_path.name}] missing keys: {', '.join(sorted(missing))}")
    return page


def memorial_pane_html(pane_lang, d, is_active):
    hidden = "" if is_active else " hidden"
    html_lang = d["html_lang"]
    letter = memorial_letter_html(d["memorial_paragraphs"])
    actions = memorial_actions_html(d)
    actions_title = html.escape(d["memorial_actions_title"])
    actions_sub = html.escape(d["memorial_actions_sub"])
    return (
        f'        <div class="memorial-pane" data-memorial-pane="{pane_lang}" lang="{html_lang}"{hidden}>\n'
        f'          <article class="memorial-letter">\n'
        f'{letter}\n'
        f'          </article>\n'
        f'          <section class="memorial-actions" aria-labelledby="memorialActionsTitle-{pane_lang}">\n'
        f'            <div class="memorial-actions-head">\n'
        f'              <h4 id="memorialActionsTitle-{pane_lang}">{actions_title}</h4>\n'
        f'              <p>{actions_sub}</p>\n'
        f'            </div>\n'
        f'{actions}\n'
        f'          </section>\n'
        f'        </div>'
    )


def mg_faq_html(items):
    out = []
    for i, (q, a) in enumerate(items):
        out.append(
            f'      <details class="qa"{" open" if i == 0 else ""}>\n'
            f'        <summary>{html.escape(q)}</summary>\n'
            f'        <p>{html.escape(a)}</p>\n'
            f'      </details>'
        )
    return "\n".join(out)


def mg_jsonld(lang, d, mg, v):
    zh = lang == "zh"
    home_url = "https://kurocat.cc/" if zh else "https://kurocat.cc/en/"
    graph = [
        {
            "@type": "BreadcrumbList",
            "itemListElement": [
                {"@type": "ListItem", "position": 1, "name": mg["mg_crumb_home"], "item": home_url},
                {"@type": "ListItem", "position": 2, "name": mg["mg_crumb_page"], "item": mg["mg_canonical"]},
            ],
        },
        {
            "@type": "Organization",
            "@id": "https://kurocat.cc/#organization",
            "name": "KuroCat",
            "alternateName": ["KuroCat 官网", "KuroCat Official Website", "kurocat.cc"],
            "url": "https://kurocat.cc/",
            "logo": "https://kurocat.cc/assets/favicon-192.png",
            "sameAs": OFFICIAL_SAME_AS,
        },
        {
            "@type": "SoftwareApplication",
            "@id": "https://kurocat.cc/#software",
            "name": "KuroCat",
            "applicationCategory": "UtilitiesApplication",
            "operatingSystem": "macOS 11+ (Apple Silicon arm64 & Intel x86_64)",
            "softwareVersion": v["version"],
            "dateModified": v["date"],
            "fileSize": v["mac_size"].replace(" ", ""),
            "license": "https://opensource.org/licenses/MIT",
            "isAccessibleForFree": True,
            "offers": {"@type": "Offer", "price": "0", "priceCurrency": "CNY" if zh else "USD"},
            "url": home_url,
            "downloadUrl": d["dl_page_canonical"],
            "codeRepository": "https://github.com/chanke17/KuroCat",
            "publisher": {"@id": "https://kurocat.cc/#organization"},
            "sameAs": OFFICIAL_SAME_AS,
        },
        {
            "@type": "HowTo",
            "name": mg["mg_howto_name"],
            "description": mg["mg_howto_desc"],
            "inLanguage": d["html_lang"],
            "totalTime": "PT3M",
            "tool": [
                {"@type": "HowToTool", "name": f"KuroCat {v['tag']} macOS Universal ({v['mac_file']})"},
                {"@type": "HowToTool", "name": "macOS 11+ (Apple Silicon & Intel)"},
            ],
            "step": [
                {
                    "@type": "HowToStep",
                    "position": idx + 1,
                    "name": step["name"],
                    "text": step["text"],
                }
                for idx, step in enumerate(mg["mg_howto_steps"])
            ],
        },
        {
            "@type": "FAQPage",
            "inLanguage": d["html_lang"],
            "mainEntity": [
                {"@type": "Question", "name": q, "acceptedAnswer": {"@type": "Answer", "text": a}}
                for q, a in mg["mg_faq"]
            ],
        },
    ]
    text = json.dumps({"@context": "https://schema.org", "@graph": graph}, ensure_ascii=False, indent=2)
    return text.replace("</", "<\\/")


def render(lang, rel, all_langs, mg_all):
    d = all_langs[lang]
    v = release_values(rel)
    values = {**v, **{k: val for k, val in d.items() if isinstance(val, str)}}
    if lang == "zh":
        # Headlines keep words whole (word-break: keep-all); let them wrap after each comma.
        for k in DISPLAY_KEYS:
            if k == "ribbon":  # SVG text, no <wbr> there
                continue
            values[k] = values[k].replace("，", "，<wbr>")
    values["@faq_html"] = faq_html(d["faq"])
    values["memorial_default_lang"] = lang
    values["memorial_title_zh"] = html.escape(all_langs["zh"]["memorial_title"])
    values["memorial_title_en"] = html.escape(all_langs["en"]["memorial_title"])
    values["memorial_zh_pressed"] = "true" if lang == "zh" else "false"
    values["memorial_en_pressed"] = "true" if lang == "en" else "false"
    values["@memorial_panes_html"] = "\n".join(
        memorial_pane_html(p_lang, all_langs[p_lang], p_lang == lang)
        for p_lang in ("zh", "en")
    )
    values["@font_preload_extra"] = (
        f'\n  <link rel="preload" href="{d["base"]}assets/fonts/zcool-kuaile-subset.woff2" as="font" type="font/woff2" crossorigin />'
        if lang == "zh" else ""
    )
    values["@dlp_font_preload_extra"] = (
        '\n  <link rel="preload" href="/assets/fonts/zcool-kuaile-subset.woff2" as="font" type="font/woff2" crossorigin />'
        if lang == "zh" else ""
    )
    skins = skins_manifest()
    values["@wall_html"] = wall_html(lang, d, skins)
    values["wall_sub"] = d["wall_sub"].replace("{n}", str(len(skins)))
    values["@jsonld"] = jsonld(lang, d, v)
    values["@i18n_js"] = json.dumps(d["js"], ensure_ascii=False).replace("</", "<\\/")
    values["@dlp_jsonld"] = dl_jsonld(lang, d, v)
    values["@dlp_i18n_js"] = dl_i18n_js(d)

    page = substitute(HERE / "template.html", values, lang)
    OUT[lang].parent.mkdir(parents=True, exist_ok=True)
    OUT[lang].write_text(page, encoding="utf-8")
    print(f"wrote {OUT[lang].relative_to(ROOT)} ({len(page) // 1024} KB)")

    dl_page = substitute(HERE / "download-template.html", values, lang)
    DL_OUT[lang].parent.mkdir(parents=True, exist_ok=True)
    DL_OUT[lang].write_text(dl_page, encoding="utf-8")
    print(f"wrote {DL_OUT[lang].relative_to(ROOT)} ({len(dl_page) // 1024} KB)")

    mg = mg_all[lang]
    mg_values = dict(values)
    fmt_ctx = {**v}
    for k, val in mg.items():
        if isinstance(val, str):
            rendered = val.format(**fmt_ctx)
            if k.endswith("_html") or k in ("mg_s1_p", "mg_s1_c1_d", "mg_s1_c2_d", "mg_s2_p", "mg_s2_m1_l1", "mg_s2_m1_l2", "mg_s2_m1_l3", "mg_s2_m2_d", "mg_s2_m2_up", "mg_s3_p", "mg_s3_l1", "mg_s3_l2", "mg_s3_l3", "mg_s3_l4", "mg_s3_note", "mg_s4_p", "mg_s4_c1_d", "mg_s4_c2_d", "mg_s4_c3_d", "mg_s4_c4_d"):
                mg_values[f"@{k}"] = rendered
            else:
                mg_values[k] = html.escape(rendered, quote=True)
    mg_values["@mg_faq_html"] = mg_faq_html(mg["mg_faq"])
    mg_values["@mg_jsonld"] = mg_jsonld(lang, d, mg, v)
    mg_page = substitute(HERE / "macos-guide-template.html", mg_values, lang)
    MG_OUT[lang].parent.mkdir(parents=True, exist_ok=True)
    MG_OUT[lang].write_text(mg_page, encoding="utf-8")
    print(f"wrote {MG_OUT[lang].relative_to(ROOT)} ({len(mg_page) // 1024} KB)")


if __name__ == "__main__":
    rel = json.loads((HERE / "release.json").read_text(encoding="utf-8"))
    all_langs = {
        lang: json.loads((HERE / f"{lang}.json").read_text(encoding="utf-8"))
        for lang in ("zh", "en")
    }
    mg_all = json.loads((HERE / "macos-guide.json").read_text(encoding="utf-8"))
    subset_display_font()
    write_download_manifest(rel)
    for lang in ("zh", "en"):
        render(lang, rel, all_langs, mg_all)
