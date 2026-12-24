#!/usr/bin/env python3
"""Quadra docs build & verification tool.

Usage:
    python tools/build_docs.py assemble    # merge i18n-src/en.json + i18n-parts/*.json
                                           # into docs/site-i18n.json
    python tools/build_docs.py generate   # generate index-<lang>.html,
                                           # manual-<lang>.html and sitemap.xml
    python tools/build_docs.py --verify   # regenerate in memory, diff against disk,
                                           # run all QA checks, exit non-zero on failure

All file I/O is strict UTF-8 without BOM. The canonical English pages
(docs/index.html, docs/manual.html) carry data-i18n keys; translations live in
docs/site-i18n.json as { "<lang>": { "<key>": "<value>" } }.
"""

import html
import json
import re
import sys
import unicodedata
from datetime import date
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
BASE_URL = "https://openrig-host.github.io/Quadra/"

LANGS = ["bn", "de", "el", "es", "fr", "hi", "hu", "id", "it", "ja", "ko",
         "ms", "nl", "pa", "pl", "pt", "ru", "th", "tl", "tr", "uk", "vi", "zh"]
ALL_LANGS = ["en"] + LANGS

PAGES = [("index", "index.html"), ("manual", "manual.html")]

MOJIBAKE_MARKERS = [
    "Ã¡", "Ã©", "Ã­", "Ã³", "Ãº", "Ã±", "Ã¼", "Ã¶", "Ã¤", "Ã§", "Ã‚", "ÃŸ",
    "Â·", "Â°", "Â«", "Â»", "Â¿", "Â¡", "â‚¬", "â„¢", "â€™", "â€œ", "â€",
    "â€¦", "ðŸ", "ñ‚", "ñ€",
]

EMOJI_RANGES = [
    (0x1F000, 0x1FAFF), (0x1FC00, 0x1FFFD), (0x2600, 0x27BF),
    (0x2B00, 0x2BFF), (0xFE00, 0xFE0F), (0x1F1E6, 0x1F1FF),
]


def read_text(path):
    """Read a file as strict UTF-8; reject BOM and invalid bytes."""
    raw = Path(path).read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        raise ValueError(f"{path}: UTF-8 BOM found")
    return raw.decode("utf-8")  # raises on invalid bytes


def write_text(path, text):
    Path(path).write_bytes(text.encode("utf-8"))


def esc(text, attr=False):
    out = (text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;"))
    if attr:
        out = out.replace('"', "&quot;")
    return out


def load_json(path):
    return json.loads(read_text(path))


# ---------------------------------------------------------------------------
# i18n injection
# ---------------------------------------------------------------------------

ELEM_RE = re.compile(
    r'(<([a-zA-Z][a-zA-Z0-9]*)\b[^>]*?\bdata-i18n="([^"]+)"[^>]*>)(.*?)(</\2\s*>)',
    re.S,
)
ATTR_TAG_RE = re.compile(r'<[^>]*\bdata-i18n-[a-z-]+="[^"]+"[^>]*>')
ATTR_RE = re.compile(r'\bdata-i18n-([a-z-]+)="([^"]+)"')
ATTR_TARGET = {
    "content": "content",
    "alt": "alt",
    "placeholder": "placeholder",
    "title": "title",
    "aria": "aria-label",
    "aria-label": "aria-label",
}


def inject_strings(html_text, strings, strict=True):
    """Replace data-i18n element bodies and data-i18n-* attribute values."""
    missing = []

    def elem_sub(m):
        key = m.group(3)
        if key not in strings:
            missing.append(key)
            return m.group(0)
        return m.group(1) + esc(strings[key]) + m.group(5)

    out = ELEM_RE.sub(elem_sub, html_text)

    def attr_sub(tag_m):
        tag = tag_m.group(0)
        for am in ATTR_RE.finditer(tag):
            kind, key = am.group(1), am.group(2)
            target = ATTR_TARGET.get(kind)
            if target is None:
                continue
            if key not in strings:
                missing.append(key)
                continue
            val = esc(strings[key], attr=True)
            tag = re.sub(
                r"\b" + re.escape(target) + '="[^"]*"',
                f'{target}="{val}"',
                tag,
                count=1,
            )
        return tag

    out = ATTR_TAG_RE.sub(attr_sub, out)
    if strict and missing:
        raise KeyError(f"missing i18n keys: {sorted(set(missing))}")
    return out


def set_html_lang(html_text, lang):
    return re.sub(r'<html lang="[^"]*">', f'<html lang="{lang}">', html_text, count=1)


def set_selected_option(html_text, lang):
    def sub(m):
        tag = m.group(0)
        tag = re.sub(r"\s+selected(?=[\s>])", "", tag)
        if f'data-lang="{lang}"' in tag:
            tag = tag.replace("<option ", "<option selected ", 1)
        return tag

    return re.sub(r"<option\b[^>]*>", sub, html_text)


def alternates_block(page, lang):
    """Canonical + hreflang links for one output page."""
    if page == "index":
        def url(l):
            return BASE_URL if l == "en" else f"{BASE_URL}index-{l}.html"
    else:
        def url(l):
            return f"{BASE_URL}manual.html" if l == "en" else f"{BASE_URL}manual-{l}.html"

    lines = [f'<link rel="canonical" href="{url(lang)}">']
    lines.append(f'<link rel="alternate" hreflang="x-default" href="{url("en")}">')
    for l in ALL_LANGS:
        lines.append(f'<link rel="alternate" hreflang="{l}" href="{url(l)}">')
    return "\n".join(lines)


ALT_RE = re.compile(r"<!--ALT-START-->.*?<!--ALT-END-->", re.S)


def render_page(page, lang, strings):
    canonical = read_text(DOCS / dict(PAGES)[page])
    out = inject_strings(canonical, strings)
    out = set_html_lang(out, lang)
    out = set_selected_option(out, lang)
    out = ALT_RE.sub(lambda _m: f"<!--ALT-START-->\n{alternates_block(page, lang)}\n<!--ALT-END-->", out, count=1)
    return out


def out_name(page, lang):
    if lang == "en":
        return dict(PAGES)[page]
    return f"{page}-{lang}.html"


# ---------------------------------------------------------------------------
# commands
# ---------------------------------------------------------------------------

def cmd_assemble():
    en = load_json(DOCS / "i18n-src" / "en.json")
    site = {"en": en}
    problems = []
    parts_dir = DOCS / "i18n-parts"
    for lang in LANGS:
        part = parts_dir / f"{lang}.json"
        if not part.exists():
            problems.append(f"{lang}: missing i18n-parts/{lang}.json")
            continue
        data = load_json(part)
        missing = sorted(set(en) - set(data))
        extra = sorted(set(data) - set(en))
        empty = sorted(k for k, v in data.items() if not isinstance(v, str) or not v.strip())
        if missing:
            problems.append(f"{lang}: {len(missing)} missing keys: {missing[:8]}")
        if extra:
            problems.append(f"{lang}: {len(extra)} unknown keys: {extra[:8]}")
        if empty:
            problems.append(f"{lang}: {len(empty)} empty keys: {empty[:8]}")
        site[lang] = data
    if problems:
        print("ASSEMBLE PROBLEMS:")
        for p in problems:
            print("  -", p)
        return 1
    write_text(DOCS / "site-i18n.json",
               json.dumps(site, ensure_ascii=False, indent=2, sort_keys=True) + "\n")
    print(f"assembled site-i18n.json: {len(site)} languages x {len(en)} keys")
    return 0


def load_site():
    return load_json(DOCS / "site-i18n.json")


def cmd_generate(site=None):
    site = site or load_site()
    written = []
    for page, _ in PAGES:
        for lang in LANGS:
            if lang not in site:
                print(f"skip {page}-{lang}.html: no strings for {lang}")
                continue
            out = render_page(page, lang, site[lang])
            path = DOCS / out_name(page, lang)
            write_text(path, out)
            written.append(path.name)
    write_text(DOCS / "sitemap.xml", build_sitemap())
    written.append("sitemap.xml")
    print(f"generated {len(written)} files")
    return 0


def build_sitemap():
    today = date.today().isoformat()
    urls = []
    for page, _ in PAGES:
        for lang in ALL_LANGS:
            loc = BASE_URL if (page == "index" and lang == "en") else \
                BASE_URL + out_name(page, lang)
            urls.append(f"  <url><loc>{loc}</loc><lastmod>{today}</lastmod></url>")
    body = "\n".join(urls)
    return ('<?xml version="1.0" encoding="UTF-8"?>\n'
            '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n'
            f"{body}\n</urlset>\n")


# ---------------------------------------------------------------------------
# verification
# ---------------------------------------------------------------------------

def find_emojis(text):
    bad = []
    for ch in text:
        cp = ord(ch)
        for lo, hi in EMOJI_RANGES:
            if lo <= cp <= hi:
                bad.append(f"U+{cp:04X} {unicodedata.name(ch, '?')}")
                break
    return bad


def find_mojibake(text):
    hits = [m for m in MOJIBAKE_MARKERS if m in text]
    c1 = [f"U+{ord(c):04X}" for c in text if 0x80 <= ord(c) <= 0x9F]
    return hits, c1


def check_local_targets(path, text, errors):
    for m in re.finditer(r'(?:href|src)="([^"]+)"', text):
        url = m.group(1)
        if url.startswith(("http://", "https://", "data:", "mailto:")):
            continue
        if url.startswith("#"):
            anchor = url[1:]
            if anchor and f'id="{anchor}"' not in text:
                errors.append(f"{path.name}: missing anchor target {url}")
            continue
        target = (path.parent / url.split("#")[0]).resolve()
        if not target.exists():
            errors.append(f"{path.name}: missing local target {url}")


def cmd_verify():
    errors = []
    warnings = []
    site = load_site()
    en = site.get("en", {})

    # 1. all 46 pages exist, valid UTF-8, no BOM, no mojibake, no emojis
    pages = []
    for page, _ in PAGES:
        for lang in ALL_LANGS:
            pages.append(DOCS / out_name(page, lang))
    for p in pages:
        if not p.exists():
            errors.append(f"missing page: {p.name}")
            continue
        try:
            text = read_text(p)
        except (ValueError, UnicodeDecodeError) as e:
            errors.append(f"{p.name}: {e}")
            continue
        hits, c1 = find_mojibake(text)
        if hits:
            errors.append(f"{p.name}: mojibake markers {hits[:5]}")
        if c1:
            errors.append(f"{p.name}: C1 control chars {c1[:5]}")
        em = find_emojis(text)
        if em:
            errors.append(f"{p.name}: emojis {em[:5]}")
        check_local_targets(p, text, errors)

    # 2. i18n coverage: every language 100% keys vs en, no empties
    for lang in ALL_LANGS:
        if lang not in site:
            errors.append(f"site-i18n.json: missing language {lang}")
            continue
        data = site[lang]
        missing = sorted(set(en) - set(data))
        extra = sorted(set(data) - set(en))
        empty = sorted(k for k, v in data.items()
                       if not isinstance(v, str) or not v.strip())
        if missing:
            errors.append(f"{lang}: {len(missing)} missing keys {missing[:6]}")
        if extra:
            errors.append(f"{lang}: {len(extra)} extra keys {extra[:6]}")
        if empty:
            errors.append(f"{lang}: {len(empty)} empty keys {empty[:6]}")
        for k, v in data.items():
            if isinstance(v, str):
                em = find_emojis(v)
                if em:
                    errors.append(f"{lang}:{k}: emoji {em[:3]}")
                hits, c1 = find_mojibake(v)
                if hits or c1:
                    errors.append(f"{lang}:{k}: mojibake {hits[:3]} {c1[:3]}")

    # 3. canonical pages: keys used exist in en; inline text matches en.json
    used_all = set()
    for page, fname in PAGES:
        text = read_text(DOCS / fname)
        used = set(re.findall(r'data-i18n="([^"]+)"', text))
        used |= set(k for m in ATTR_TAG_RE.finditer(text)
                    for k in (am.group(2) for am in ATTR_RE.finditer(m.group(0))))
        used_all |= used
        unknown = sorted(used - set(en))
        if unknown:
            errors.append(f"{fname}: keys not in en.json: {unknown[:6]}")
        # inline text must equal en value (canonical consistency)
        for m in ELEM_RE.finditer(text):
            key, inline = m.group(3), m.group(4)
            if key in en:
                want = en[key]
                got = html.unescape(re.sub(r"<[^>]+>", "", inline)).strip()
                if got != want.strip():
                    errors.append(
                        f"{fname}: inline text for '{key}' differs from en.json")
    unused = sorted(set(en) - used_all)
    if unused:
        warnings.append(f"en.json keys not used in any canonical page: {unused[:6]}")

    # 4. generated files match a fresh in-memory render (no stale outputs)
    for page, _ in PAGES:
        for lang in LANGS:
            if lang not in site:
                continue
            path = DOCS / out_name(page, lang)
            if not path.exists():
                continue
            fresh = render_page(page, lang, site[lang])
            if read_text(path) != fresh:
                errors.append(f"{path.name}: stale (differs from fresh render)")

    # 5. sitemap lists all 46 pages with the Quadra base URL
    sm_path = DOCS / "sitemap.xml"
    if not sm_path.exists():
        errors.append("sitemap.xml missing")
    else:
        sm = read_text(sm_path)
        locs = re.findall(r"<loc>([^<]+)</loc>", sm)
        expected = set()
        for page, _ in PAGES:
            for lang in ALL_LANGS:
                expected.add(BASE_URL if (page == "index" and lang == "en")
                             else BASE_URL + out_name(page, lang))
        if set(locs) != expected:
            errors.append(
                f"sitemap.xml: {len(locs)} locs, expected {len(expected)}; "
                f"missing {sorted(expected - set(locs))[:4]}")
        bad = [u for u in locs if not u.startswith(BASE_URL)]
        if bad:
            errors.append(f"sitemap.xml: URLs outside {BASE_URL}: {bad[:4]}")

    # 6. summary
    n_pages = sum(1 for p in pages if p.exists())
    n_expected = len(pages)
    print("=" * 64)
    print("QUADRA DOCS VERIFICATION")
    print("=" * 64)
    print(f"pages on disk          : {n_pages}/{n_expected} "
          f"({len(ALL_LANGS)} index + {len(ALL_LANGS)} manual expected)")
    print(f"languages in i18n      : {len(site)}/{len(ALL_LANGS)}")
    print(f"keys per language      : {len(en)}")
    print(f"sitemap URLs           : "
          f"{len(re.findall(r'<loc>', read_text(sm_path))) if sm_path.exists() else 0}/{n_expected}")
    if warnings:
        print(f"warnings               : {len(warnings)}")
        for w in warnings[:6]:
            print("  warn:", w)
    if errors:
        print(f"ERRORS                 : {len(errors)}")
        for e in errors[:40]:
            print("  FAIL:", e)
        print("RESULT: FAIL")
        return 1
    print("RESULT: PASS - all checks green")
    return 0


def main(argv):
    cmd = argv[1] if len(argv) > 1 else "generate"
    if cmd == "assemble":
        return cmd_assemble()
    if cmd == "generate":
        return cmd_generate()
    if cmd == "--verify":
        return cmd_verify()
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
