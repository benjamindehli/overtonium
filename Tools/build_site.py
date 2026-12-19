#!/usr/bin/env python3
"""Writes the parts of the docs site that repeat from page to page.

    python3 Tools/build_site.py           rewrite docs/ in place
    python3 Tools/build_site.py --check   fail if anything would change

The site is hand-written HTML, and most of it stays that way. What this owns is
everything a page says that another page also says, or that the source already
knows: the <head> with its metadata and structured data, the header with the
section list and the page's own contents rail, the trail above the title, the
onward links, the footer, the two card lists and the questions on the pages
that have them. Each of those is a whole element in the page, found by its tag or its
class and replaced outright, so an edit made inside one by hand is undone by
the next build and caught by --check in CI before that. Each preset in a
preset list also gets an id, its clip's file name, and one edited by hand is
put back.

It also writes three files whole: sitemap.xml, llms.txt, and llms-full.txt,
which is every page's content as Markdown for a language model to read in one
request. Reading the pages one by one takes eight. And beside each page,
index.html.md, that page alone as the same Markdown, at the address llmstxt.org gives a page's Markdown copy.
llms-full.txt is too long for a reader that cuts a fetch short, and that reader
can take one page at a time from llms.txt.

Each page's last-modified day lives in Tools/site_dates.json beside a hash of
the words in its <main>. When the words change the day becomes today, in UTC,
and the sitemap and the page's structured data both carry it. The head, the rail
and the footer sit outside what the page says, so a change to them keeps the
day. Reading this from git would need the whole history, and a CI checkout is
shallow. It would also date a page by its last commit, whatever that commit
touched.

What it reads, besides Tools/site_data.py: the version from CMakeLists.txt, the
presets from kNames in Source/Presets.cpp, every parameter from
docs/parameters.json, and each page's own headings for its rail. The parameter
file is written by the plugin itself, overtonium_runtime_test
--write-parameters, and that test fails whenever the file and the layout
disagree, so the list on the playing page is the real one. Every page is
passed through the repository's pinned prettier afterwards, so what is
written is exactly what the format job expects.

Standard library only, and Python 3.9, which is the version a Mac already has.
"""

import datetime
import hashlib
import html
import json
import re
import subprocess
import sys
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import urljoin

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
DATES = Path(__file__).resolve().parent / "site_dates.json"

sys.path.insert(0, str(Path(__file__).resolve().parent))
import site_data as data  # noqa: E402

ONES = ["zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve",
        "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"]
TENS = ["", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"]


def spelt(n):
    if n < 20:
        return ONES[n]
    ten, one = divmod(n, 10)
    return TENS[ten] + (f"-{ONES[one]}" if one else "")


def version():
    found = re.search(r"^project\(Overtonium VERSION ([0-9.]+)", (ROOT / "CMakeLists.txt").read_text(), re.M)
    if found is None:
        sys.exit("cannot read the version from CMakeLists.txt")
    return found.group(1)


def preset_names():
    table = re.search(r"const char \*const kNames\[\] = \{(.*?)\n\};", (ROOT / "Source/Presets.cpp").read_text(), re.S)
    if table is None:
        sys.exit("cannot find kNames in Source/Presets.cpp")
    return re.findall(r'^    "([^"]+)",$', table.group(1), re.M)


def parameters():
    return json.loads((DOCS / "parameters.json").read_text(encoding="utf-8"))


COUNTS = {}


def fill(text):
    """A string from site_data with the counts the source knows put in."""
    return text.format_map(COUNTS) if isinstance(text, str) else text


def esc(text):
    return html.escape(fill(text), quote=True)


def plain(markup):
    """The words of a piece of HTML, for a copy that holds plain text only."""
    markup = re.sub(r"<!--.*?-->", "", markup, flags=re.S)
    return " ".join(html.unescape(re.sub(r"<[^>]+>", "", markup)).split())


# --- When each page last said something new ----------------------------------

MODIFIED = {}

# The images each page shows, for its entry in the sitemap.
IMAGES = {}


def said(main):
    """What a page says: its <main> minus the trail above its title and the
    previous and next links at its foot. Those are navigation the generator
    writes, and keeping them would date every page whenever the rail changed.
    The download count on the front page is left out too, since the Pages
    workflow puts the current one in each time it publishes."""
    main = re.sub(r'<p class="crumbs">.*?</p>', "", main, flags=re.S)
    main = re.sub(r'<div class="onward">.*?</div>', "", main, flags=re.S)
    main = re.sub(r'<dd class="downloads">.*?</dd>', "", main, flags=re.S)
    return plain(main)


def dated(page, main, dates, changed):
    """The day this page's words last changed, moved to today if they just did."""
    words = hashlib.sha256(said(main).encode()).hexdigest()[:16]
    known = dates.get(page["path"])
    if known and known["words"] == words:
        return known["modified"]
    today = datetime.datetime.now(datetime.timezone.utc).date().isoformat()
    dates[page["path"]] = {"words": words, "modified": today}
    changed.append(page["path"] or "the front page")
    return today


def jsonld(block):
    return '<script type="application/ld+json">\n' + json.dumps(block, indent=4, ensure_ascii=False) + "\n</script>"


# Where links on a page point from. The front page is at the root, every other
# page one directory down, and the 404 page anywhere at all.
def prefix(page):
    if page is data.NOT_FOUND:
        return data.ROOT_PATH
    return "" if page["path"] == "" else "../"


# --- Structured data ---------------------------------------------------------


def product():
    block = dict(data.PRODUCT)
    block["softwareVersion"] = version()
    block["datePublished"] = data.RELEASED
    block["featureList"] = [fill(f) for f in block["featureList"]]
    return block


def faq(page):
    return {
        "@context": "https://schema.org",
        "@type": "FAQPage",
        "mainEntity": [
            {"@type": "Question", "name": fill(q), "acceptedAnswer": {"@type": "Answer", "text": plain(fill(a))}}
            for q, a in page["questions"]
        ],
    }


def website():
    return {
        "@context": "https://schema.org",
        "@type": "WebSite",
        "@id": data.BASE + "#website",
        "url": data.BASE,
        "name": "Overtonium",
        "inLanguage": data.LANGUAGE,
        "publisher": data.PUBLISHER,
    }


def webpage(page):
    """What this page is and how it hangs together with the rest.

    Each block on its own says one thing. These references are what let a
    search engine or an answer engine read the site as one connected
    description: this page belongs to that site, is about that product, sits
    at this place in the trail and is pictured by that card."""
    url = data.BASE + page["path"]
    block = {
        "@context": "https://schema.org",
        "@type": "WebPage",
        "@id": url + "#webpage",
        "url": url,
        "name": fill(page["title"]),
        "description": fill(page["description"]),
        "inLanguage": data.LANGUAGE,
        "isPartOf": {"@id": data.BASE + "#website"},
        "about": {"@id": data.PRODUCT["@id"]},
        "primaryImageOfPage": {"@type": "ImageObject", "url": data.BASE + page["image"], "width": 1200, "height": 630},
        "dateModified": MODIFIED[page["path"]],
    }
    if page["path"]:
        block["breadcrumb"] = {"@id": url + "#breadcrumb"}
    else:
        block["mainEntity"] = {"@id": data.PRODUCT["@id"]}
    return block


def breadcrumbs(page):
    return {
        "@context": "https://schema.org",
        "@type": "BreadcrumbList",
        "@id": data.BASE + page["path"] + "#breadcrumb",
        "itemListElement": [
            {"@type": "ListItem", "position": 1, "name": "Overtonium", "item": data.BASE},
            {"@type": "ListItem", "position": 2, "name": page["nav"], "item": data.BASE + page["path"]},
        ],
    }


def video(v):
    minutes, seconds = divmod(v["seconds"], 60)
    watch = f"https://www.youtube.com/watch?v={v['id']}"
    starts = [start for _, start in v["chapters"]]
    ends = starts[1:] + [v["seconds"]]

    return {
        "@context": "https://schema.org",
        "@type": "VideoObject",
        "@id": data.BASE + "#video-" + v["id"],
        "name": v["name"],
        "description": fill(v["description"]),
        "thumbnailUrl": v["thumbnail"],
        "uploadDate": v["uploaded"],
        "duration": f"PT{minutes}M{seconds}S",
        "contentUrl": watch,
        "embedUrl": f"https://www.youtube.com/embed/{v['id']}",
        "author": data.AUTHOR,
        "hasPart": [
            {"@type": "Clip", "name": name, "startOffset": start, "endOffset": end, "url": f"{watch}&t={start}s"}
            for (name, start), end in zip(v["chapters"], ends)
        ],
    }


# --- The clips ---------------------------------------------------------------
#
# Every clip on the site, read from the pages themselves, so adding a clip to a
# page is all it takes to describe it.
# A clip is an <audio> with an aria-label and an Ogg and a FLAC source. What
# describes it is the <dd> after it in a preset list, or the caption of the
# figure it sits in.

# Each clip by its file name: its name, what describes it, and its two files.
CLIPS = {}

# The clips on each page, by the page's path, in the order the page plays them.
PAGE_CLIPS = {}

# The clips that have a place of their own on a page, by file name, each with
# the address of that place. A preset's entry in the list is one.
CLIP_PLACES = {}


def flac_seconds(path):
    """How long a FLAC file plays, from the STREAMINFO block every one starts
    with: the sample rate in 20 bits and the total samples in 36."""
    head = path.read_bytes()[:42]
    if head[:4] != b"fLaC":
        sys.exit(f"{path}: not a FLAC file")
    info = head[8:]
    rate = (info[10] << 12) | (info[11] << 4) | (info[12] >> 4)
    total = ((info[13] & 0x0F) << 32) | (info[14] << 24) | (info[15] << 16) | (info[16] << 8) | info[17]
    return total / rate


def clips_in(main):
    """The clips in one page's <main>, each with whatever describes it there."""
    found = []
    pattern = (r'<audio\b[^>]*aria-label="([^"]+)"[^>]*>.*?'
               r'<source src="(?:\.\./)?audio/([^"]+)\.ogg".*?</audio>')

    def take(markup, description):
        for name, slug in re.findall(pattern, markup, flags=re.S):
            found.append((slug, html.unescape(name), description))

    for figure in re.findall(r'<figure class="listen">(.*?)</figure>', main, flags=re.S):
        caption = re.search(r"<figcaption>(.*?)</figcaption>", figure, flags=re.S)
        take(figure, plain(caption.group(1)) if caption else "")
    for term, definition in re.findall(r"<dt>(.*?)</dt>\s*<dd>(.*?)</dd>", main, flags=re.S):
        take(term, plain(definition))
    return found


def gather_clips(pages):
    """Reads every page once, before anything is built. A clip on two pages is
    one clip, so it gets one description: the fullest any page gives it."""
    for page, path in pages:
        if page is data.NOT_FOUND:
            continue
        clips = clips_in(main_of(path.read_text(encoding="utf-8")))
        PAGE_CLIPS[page["path"]] = [slug for slug, _, _ in clips]
        for slug, name, description in clips:
            known = CLIPS.get(slug)
            if known is None or len(description) > len(known["description"]):
                CLIPS[slug] = {"name": name, "description": description}


def audio(page):
    """Every clip on a page as an AudioObject, so a search or answer engine can
    find the sound itself and say what it is, as well as the page around it."""
    objects = []
    for slug in dict.fromkeys(PAGE_CLIPS[page["path"]]):
        clip = CLIPS[slug]
        seconds = round(flac_seconds(DOCS / "audio" / (slug + ".flac")))
        block = {
            "@type": "AudioObject",
            "@id": data.BASE + "audio/" + slug + ".ogg#clip",
            "name": clip["name"],
            "contentUrl": data.BASE + "audio/" + slug + ".ogg",
            "encodingFormat": "audio/ogg",
            "encoding": {"@type": "MediaObject", "contentUrl": data.BASE + "audio/" + slug + ".flac", "encodingFormat": "audio/flac"},
            "duration": f"PT{seconds}S",
            "isAccessibleForFree": True,
            "creator": {"@id": data.AUTHOR["@id"]},
            "about": {"@id": data.PRODUCT["@id"]},
        }
        if clip["description"]:
            block["description"] = clip["description"]
        if slug in CLIP_PLACES:
            block["url"] = CLIP_PLACES[slug]
        objects.append(block)
    return {"@context": "https://schema.org", "@graph": objects}


# --- The elements this owns --------------------------------------------------


def head(page):
    url = data.BASE + page["path"]
    title = esc(page["title"])
    description = esc(page["description"])
    social = esc(page["social"] or page["description"])
    image = data.BASE + page["image"]
    p = prefix(page)

    blocks = {
        "website": website,
        "webpage": lambda: webpage(page),
        "product": product,
        "faq": lambda: faq(page),
        "breadcrumbs": lambda: breadcrumbs(page),
        "audio": lambda: audio(page),
    }
    names = [name for name in blocks if name == "webpage" or name in page["jsonld"]]
    if PAGE_CLIPS.get(page["path"]):
        names.append("audio")

    return "\n".join(
        [
            "<head>",
            '<meta charset="utf-8" />',
            '<meta name="viewport" content="width=device-width, initial-scale=1" />',
            f"<title>{title}</title>",
            f'<meta name="description" content="{description}" />',
            f'<meta name="author" content="{esc(data.AUTHOR["name"])}" />',
            # Lets a result show the card at full width, the whole of a
            # description and a preview of the video, where a crawler's own
            # defaults would show less.
            '<meta name="robots" content="max-image-preview:large, max-snippet:-1, max-video-preview:-1" />',
            f'<link rel="canonical" href="{url}" />',
            f'<link rel="alternate" type="text/markdown" href="{url}index.html.md" />',
            *([f'<link rel="alternate" type="application/atom+xml" title="Overtonium releases" href="{data.FEED}" />'] if page.get("feed") else []),
            f'<meta name="theme-color" content="{data.THEME_COLOUR}" />',
            "",
            '<meta property="og:type" content="website" />',
            '<meta property="og:site_name" content="Overtonium" />',
            f'<meta property="og:locale" content="{data.LANGUAGE.replace("-", "_")}" />',
            f'<meta property="og:url" content="{url}" />',
            f'<meta property="og:title" content="{title}" />',
            f'<meta property="og:description" content="{social}" />',
            f'<meta property="og:image" content="{image}" />',
            '<meta property="og:image:type" content="image/jpeg" />',
            '<meta property="og:image:width" content="1200" />',
            '<meta property="og:image:height" content="630" />',
            f'<meta property="og:image:alt" content="{esc(page["image_alt"])}" />',
            "",
            '<meta name="twitter:card" content="summary_large_image" />',
            f'<meta name="twitter:title" content="{title}" />',
            f'<meta name="twitter:description" content="{social}" />',
            f'<meta name="twitter:image" content="{image}" />',
            f'<meta name="twitter:image:alt" content="{esc(page["image_alt"])}" />',
            "",
            f'<link rel="icon" href="{p}dehli-musikk.svg" />',
            f'<link rel="apple-touch-icon" href="{p}apple-touch-icon.png" />',
            f'<link rel="stylesheet" href="{p}style.css" />',
            # Runs as it loads, while the page is still parsing. The head of
            # menu.js says why it runs first.
            f'<script src="{p}menu.js"></script>',
            *[f'<script src="{p}{script}" defer></script>' for script in page["scripts"]],
            *[jsonld(blocks[name]()) for name in names],
            *[jsonld(video(data.VIDEOS[id])) for id in page.get("videos", [])],
            "</head>",
        ]
    )


def head_not_found():
    page = data.NOT_FOUND
    title = esc(page["title"])
    description = esc(page["description"])
    image = data.BASE + page["image"]
    p = data.ROOT_PATH

    return "\n".join(
        [
            "<head>",
            '<meta charset="utf-8" />',
            '<meta name="viewport" content="width=device-width, initial-scale=1" />',
            f"<title>{title}</title>",
            f'<meta name="description" content="{description}" />',
            '<meta name="robots" content="noindex" />',
            f'<meta name="theme-color" content="{data.THEME_COLOUR}" />',
            "",
            '<meta property="og:type" content="website" />',
            '<meta property="og:site_name" content="Overtonium" />',
            f'<meta property="og:url" content="{data.BASE}" />',
            f'<meta property="og:title" content="{title}" />',
            f'<meta property="og:description" content="{description}" />',
            f'<meta property="og:image" content="{image}" />',
            "",
            '<meta name="twitter:card" content="summary_large_image" />',
            f'<meta name="twitter:title" content="{title}" />',
            f'<meta name="twitter:description" content="{description}" />',
            f'<meta name="twitter:image" content="{image}" />',
            "",
            f'<link rel="icon" href="{p}dehli-musikk.svg" />',
            f'<link rel="apple-touch-icon" href="{p}apple-touch-icon.png" />',
            f'<link rel="stylesheet" href="{p}style.css" />',
            # Runs as it loads, while the page is still parsing. The head of
            # menu.js says why it runs first.
            f'<script src="{p}menu.js"></script>',
            "</head>",
        ]
    )


def rail(page, main):
    """The page's contents, read from its own headings.

    A section with an id whose first child is an <h2> is an entry, and an <h3>
    with an id is an entry under the section before it. That is the whole
    rule, so the id alone decides whether a heading is in the rail."""
    found = []
    for m in re.finditer(r'<section\b[^>]*\bid="([^"]+)"[^>]*>\s*<h2\b[^>]*>(.*?)</h2>|<h3\b[^>]*\bid="([^"]+)"[^>]*>(.*?)</h3>', main, re.S):
        if m.group(1):
            label = plain(m.group(2))
            if page.get("rail_before_comma"):
                label = label.split(",")[0]
            found.append((m.group(1), label, []))
        elif found:
            found[-1][2].append((m.group(3), plain(m.group(4))))

    def entry(target, label):
        return f'<li><a href="#{target}">{html.escape(label, quote=False)}</a></li>'

    lines = ['<nav class="contents" aria-label="On this page">', "<ul>"]
    for target, label, children in found:
        if children:
            lines += ["<li>", f'<a href="#{target}">{html.escape(label, quote=False)}</a>', "<ul>"]
            lines += [entry(t, l) for t, l in children]
            lines += ["</ul>", "</li>"]
        else:
            lines.append(entry(target, label))
    lines += ["</ul>", "</nav>"]
    return "\n".join(lines)


def header(page, main):
    current = None if page is data.NOT_FOUND else page["path"]
    root = page is not data.NOT_FOUND and page["path"] == ""

    lines = [
        '<header class="nav-only">' if root else "<header>",
        '<p class="brand">',
        f'<a href="{link(page, "")}"><img class="wordmark" src="{prefix(page)}overtonium-wordmark.webp" width="2464" height="448" alt="Overtonium" /></a>',
        "</p>",
        "",
        # Shown only on a narrow screen, and only once menu.js is running, so
        # a page where the script is blocked or fails keeps the list open with
        # every link.
        '<button class="menu" type="button" aria-expanded="false" aria-controls="sections">',
        '<svg viewBox="0 0 16 16" aria-hidden="true"><path d="M2 4h12M2 8h12M2 12h12" /></svg>',
        "Menu",
        "</button>",
        "",
        '<nav id="sections" aria-label="Sections">',
        '<ul class="sections">',
    ]
    for other in data.PAGES:
        target = link(page, other["path"])
        if other["path"] == current:
            lines += ["<li>", f'<a href="{target}" aria-current="page">{esc(other["nav"])}</a>', rail(page, main), "</li>"]
        else:
            lines.append(f'<li><a href="{target}">{esc(other["nav"])}</a></li>')
    lines += ["</ul>", "</nav>", "</header>"]
    return "\n".join(lines)


def link(page, target):
    """A link from one page to a path under the site root."""
    if page is data.NOT_FOUND:
        return data.ROOT_PATH + target
    if page["path"] == "":
        return target or "./"
    return "../" + target


def crumbs(page):
    return f'<p class="crumbs"><a href="{link(page, "")}">Overtonium</a> / {esc(page["nav"])}</p>'


def onward(page):
    """The previous and next pages, in the order the rail lists them.

    Derived from the rail's order, so the foot of every page answers the same
    question, where to go from here if reading the site through, and a page
    added to the rail takes its place in the sequence by itself."""
    at = data.PAGES.index(page)
    lines = ['<div class="onward">', '<nav aria-label="Previous and next page">']
    for rel, other in (("prev", at - 1), ("next", at + 1)):
        if 0 <= other < len(data.PAGES):
            target = data.PAGES[other]
            word = "Previous" if rel == "prev" else "Next"
            lines.append(
                f'<a class="{rel}" rel="{rel}" href="{link(page, target["path"])}">'
                f'<span class="onward-label">{word}</span> <span class="onward-name">{esc(target["nav"])}</span></a>'
            )
    lines += ["</nav>", "</div>"]
    return "\n".join(lines)


def cards(page, field):
    # The front page has six cards, so it is kept to three a row, where a wide
    # window would fit four and leave two on the second row. The page-not-found
    # page has eight, which four a row divides evenly.
    lines = ['<ul class="cards three">' if field == "card" else '<ul class="cards">']
    for other in data.PAGES:
        if other[field] is None:
            continue
        lines += [
            "<li>",
            f'<a href="{link(page, other["path"])}"><strong>{esc(other["nav"])}</strong><span>{esc(other[field])}</span></a>',
            "</li>",
        ]
    lines.append("</ul>")
    return "\n".join(lines)


# --- The parameter list ------------------------------------------------------


def folded(params):
    """The parameters as the reader thinks of them: one row for a control that
    every partial has, one for a control that every macro has, and one each
    for the rest. Returned in four groups, in the order the host lists them."""
    groups = {"global": {}, "partial": {}, "noise": {}, "macro": {}}
    for param in params:
        for group, pattern in (("partial", r"h(\d+)_(\w+)"), ("macro", r"macro(\d+)_(\w+)"), ("noise", r"noise_()(\w+)")):
            found = re.fullmatch(pattern, param["id"])
            if found:
                groups[group].setdefault(found.group(2), []).append(param)
                break
        else:
            groups["global"][param["id"]] = [param]
    return groups


def span(first, last):
    return first if first == last else f"{first} to {last}"


def described(members, each):
    """Range and default for a row. The range is the same for every member,
    which the build insists on, and the default can differ: the partial
    faders start on a falling series and each macro wears its own colour."""
    one = members[0]
    unit = f" {one['unit']}" if one.get("unit") else ""

    if one["type"] == "choice":
        travel = ", ".join(one["choices"])
    elif one["type"] == "switch":
        travel = "Off or on"
    else:
        travel = f"{one['min']} to {one['max']}{unit}"

    shape = {k: v for k, v in one.items() if k not in ("id", "name", "default")}
    for other in members[1:]:
        if {k: v for k, v in other.items() if k not in ("id", "name", "default")} != shape:
            sys.exit(f"{other['id']} has a different range from {one['id']}, so one row cannot describe both")

    first, last = members[0]["default"], members[-1]["default"]
    if all(m["default"] == one["default"] for m in members):
        return travel, first + unit
    def owner(member):
        return re.match(r"H\d+|Macro \d+", member["name"]).group(0)

    return travel, f"Differs by {each}, {first}{unit} on {owner(members[0])} to {last}{unit} on {owner(members[-1])}"


def parameter_list(page):
    params = parameters()
    groups = folded(params)
    own = link(page, "parameters.json")

    copies = {group: len(next(iter(rows.values()))) for group, rows in groups.items() if rows}
    heads = {
        "global": ("Global", f"{spelt(len(groups['global']))} of them"),
        "partial": ("On every partial", f"{spelt(len(groups['partial']))} controls, each one on all {copies['partial']} partials"),
        "noise": ("On the noise channel", f"{spelt(len(groups['noise']))} of them"),
        "macro": ("On every macro", f"{spelt(len(groups['macro']))} controls, each one on all {spelt(copies['macro'])} macros"),
    }

    lines = [
        '<section class="parameter-list">',
        '<h3 id="every-parameter">Every parameter</h3>',
        "<p>",
        f"All {len(params)} as the host lists them, with a control that every partial or every macro carries given one row for all of "
        "them. The range and the default are what the plugin itself shows. The same list, one parameter per line with its id, is "
        f'<a href="{own}">parameters.json</a>, written by the plugin itself.',
        "</p>",
    ]

    for group, rows in groups.items():
        title, count = heads[group]
        lines += [f"<p><strong>{title}</strong>, {count}.</p>"]
        lines += ['<div class="scroll">', "<table>", "<thead>", "<tr>"]
        lines += [f"<th>{h}</th>" for h in ("What the host calls it", "Id", "Range", "Default")]
        lines += ["</tr>", "</thead>", "<tbody>"]
        for members in rows.values():
            travel, default = described(members, {"partial": "channel", "macro": "macro"}.get(group, ""))
            name = span(members[0]["name"], members[-1]["name"])
            ident = span(members[0]["id"], members[-1]["id"])
            lines += [
                "<tr>",
                f"<td><code>{html.escape(name)}</code></td>",
                f"<td><code>{html.escape(ident)}</code></td>",
                f"<td>{html.escape(travel)}</td>",
                f"<td>{html.escape(default)}</td>",
                "</tr>",
            ]
        lines += ["</tbody>", "</table>", "</div>"]

    lines.append("</section>")
    return "\n".join(lines)


def questions(page):
    lines = ['<dl class="qa">']
    for q, a in page["questions"]:
        lines += [f"<dt>{esc(q)}</dt>", "<dd>", fill(a), "</dd>"]
    lines.append("</dl>")
    return "\n".join(lines)


def footer(page):
    lines = [
        "<footer>",
        '<div class="maker">',
        f'<img src="{prefix(page)}dehli-musikk.svg" alt="" width="392" height="232" loading="lazy" />',
        '<div>By Benjamin Dehli for <a href="https://www.dehlimusikk.no/">Dehli Musikk</a>. Hosts list it under DehliMusikk.</div>',
        "</div>",
        "",
        '<ul class="elsewhere">',
        *[f'<li><a href="{url}">{esc(label)}</a></li>' for url, label in data.FOOTER_LINKS],
        "</ul>",
        "",
        "<p>",
        'Released under the <a href="https://github.com/benjamindehli/overtonium/blob/main/LICENSE">GNU Affero General Public License v3</a>, '
        'which follows from JUCE. Built with <a href="https://juce.com/">JUCE 9</a>. '
        'The images are by Benjamin Dehli, under <a href="https://creativecommons.org/licenses/by/4.0/">Creative Commons Attribution 4.0</a>.',
        "</p>",
        "</footer>",
    ]
    return "\n".join(lines)


# --- Putting it in the pages -------------------------------------------------


def replace(text, opening, closing, new, path, required=True):
    """Swaps one whole element, found by its opening tag, for new markup."""
    starts = [m.start() for m in re.finditer(opening, text)]
    if len(starts) != 1:
        if not starts and not required:
            return text
        sys.exit(f"{path}: expected one element matching {opening}, found {len(starts)}")
    start = starts[0]
    end = text.index(closing, start) + len(closing)
    return text[:start] + new + text[end:]


def main_of(text):
    return text[text.index("<main"):text.index("</main>")]


def preset_anchors(page, text):
    """Gives each entry in a preset list an id, its clip's file name, so a link,
    a search result or an answer engine can point at one preset. Taken
    from the clip so that a new preset gets one by itself, and a renamed one
    moves with its file."""

    def anchor(m):
        slug = m.group(2)
        CLIP_PLACES[slug] = data.BASE + page["path"] + "#" + slug
        return f'<div id="{slug}">' + m.group(1)

    entry = r'<div(?:\s+id="[^"]*")?>(\s*<dt>\s*[^<]*<audio\b[^>]*>\s*<source src="(?:\.\./)?audio/([^"]+)\.ogg")'
    lists = re.findall(r'<dl class="presets">.*?</dl>', text, flags=re.S)
    for found in lists:
        text = text.replace(found, re.sub(entry, anchor, found))
    return text


def build(page, text, path, dates, changed):
    not_found = page is data.NOT_FOUND

    text = replace(text, r"<html\b", ">", f'<html lang="{data.LANGUAGE}">', path)
    text = replace(text, r"<header\b", "</header>", header(page, main_of(text)), path)
    text = replace(text, r"<footer>", "</footer>", footer(page), path)

    if not not_found and page["path"]:
        text = replace(text, r'<p class="crumbs">', "</p>", crumbs(page), path)
    if not not_found:
        text = replace(text, r'<div class="onward">', "</div>", onward(page), path)
    if not_found:
        text = replace(text, r'<ul class="cards[ "]', "</ul>", cards(page, "card_404"), path)
    elif page["path"] == "":
        text = replace(text, r'<ul class="cards[ "]', "</ul>", cards(page, "card"), path)
        text = replace(text, r'<dd class="version">', "</dd>", f'<dd class="version">{version()}</dd>', path)
    if not not_found and page.get("questions"):
        text = replace(text, r'<dl class="qa">', "</dl>", questions(page), path)
    if not not_found:
        text = preset_anchors(page, text)
    text = replace(text, r'<section class="parameter-list">', "</section>", "" if not_found else parameter_list(page), path, required=False)

    # Last, because the head carries the day the words in <main> last changed,
    # and the parts above can change those words.
    if not not_found:
        MODIFIED[page["path"]] = dated(page, main_of(text), dates, changed)
        IMAGES[page["path"]] = images_in(page, main_of(text))
    return replace(text, r"<head>", "</head>", head_not_found() if not_found else head(page), path)


# --- The files written whole -------------------------------------------------


def moved(written):
    """moved.js, which sends a link to a section at its old address on to the
    page it lives on now.

    Written from the ids, so it forwards only to sections that exist and
    catches every one that moved. An id still on the old page is left out of
    the list, and the script checks that again in the browser before it does
    anything, so a section moved back is found where it is."""
    if len(data.MOVED) != 1:
        sys.exit("moved.js forwards from one page, and MOVED names more")
    (old, news), = data.MOVED.items()
    by_path = {page["path"]: page for page in data.PAGES}
    ids = lambda path: re.findall(r'\bid="([^"]+)"', main_of(written[DOCS / path / "index.html"]))
    staying = set(ids(old))
    targets = {}
    for new in news:
        for ident in ids(new):
            if ident not in staying:
                targets[ident] = link(by_path[old], new)

    return "\n".join(
        [
            "/* Sends a link to a section at its old address on to the page it lives on",
            "   now. Written by Tools/build_site.py from the ids on each page, so edit",
            "   MOVED in Tools/site_data.py rather than this.",
            "",
            "   Like every script on this site it leaves nothing broken without it: a",
            "   moved section's old address still opens the page it used to be on, at",
            "   the top. */",
            "(function () {",
            '    "use strict";',
            "",
            f"    var MOVED = {json.dumps(targets, sort_keys=True)};",
            "",
            "    var id = decodeURIComponent(window.location.hash.slice(1));",
            "",
            "    if (Object.prototype.hasOwnProperty.call(MOVED, id) && !document.getElementById(id)) {",
            '        window.location.replace(MOVED[id] + "#" + id);',
            "    }",
            "})();",
        ]
    ) + "\n"


class Images(HTMLParser):
    """Collects the src of every <img> that has alt text."""

    def __init__(self):
        super().__init__()
        self.found = []

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if tag == "img" and attrs.get("src") and (attrs.get("alt") or "").strip():
            self.found.append(attrs["src"])

    handle_startendtag = handle_starttag


def images_in(page, main):
    """The images a page shows in its <main>, as full addresses, each once and
    in the order they appear. An image with empty alt text is decoration and
    is left out. The src is the full-size file, and the smaller copies in a
    srcset are left out, so a search engine indexes one copy of each."""
    parser = Images()
    parser.feed(main)
    found = []
    for src in parser.found:
        url = urljoin(data.BASE + page["path"], src)
        if url not in found:
            found.append(url)
    return found


def sitemap():
    lines = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9" xmlns:image="http://www.google.com/schemas/sitemap-image/1.1">',
    ]
    for page in data.PAGES:
        lines += [
            "  <url>",
            f"    <loc>{data.BASE + page['path']}</loc>",
            f"    <lastmod>{MODIFIED[page['path']]}</lastmod>",
            "    <changefreq>monthly</changefreq>",
            f"    <priority>{page['priority']}</priority>",
        ]
        for url in IMAGES[page["path"]]:
            lines += ["    <image:image>", f"      <image:loc>{html.escape(url)}</image:loc>", "    </image:image>"]
        lines.append("  </url>")
    lines.append("</urlset>")
    return "\n".join(lines) + "\n"


def llms():
    lines = ["# Overtonium", "", f"> {fill(data.LLMS_SUMMARY)}", ""]
    for paragraph in data.LLMS_INTRO:
        lines += [fill(paragraph), ""]
    lines += ["## Documentation", ""]
    lines += [f"- [{page['nav']}]({data.BASE + page['path']}index.html.md): {fill(page['llms'])}" for page in data.PAGES]
    lines += ["", "## Source", ""]
    lines += [f"- [{name}]({url}): {fill(text)}" for name, url, text in data.LLMS_SOURCE]
    lines += ["", "## Facts", ""]
    lines += [f"- {name}: {fill(text)}" for name, text in data.LLMS_FACTS]
    lines += ["", "## Optional", ""]
    lines += [f"- [{name}]({url}): {fill(text)}" for name, url, text in data.LLMS_OPTIONAL]
    return "\n".join(lines) + "\n"


class Markdown(HTMLParser):
    """The prose of a page as Markdown, for llms-full.txt.

    Only what a reader would take in: headings, paragraphs, lists, tables,
    questions and answers, captions and the words a diagram is labelled with.
    The trail and the onward links are navigation, and the text of an audio
    player or a video poster is its name alone."""

    SKIP = {"audio", "script", "style", "button", "video", "iframe"}
    VOID = {"br", "img", "source", "hr", "input", "meta", "link", "wbr"}

    def __init__(self, url):
        super().__init__(convert_charrefs=True)
        self.url = url
        self.blocks = []
        self.buffers = [[]]
        self.prefix = ""
        self.skipping = 0
        self.depth = 0
        self.links = []
        self.pre = None
        self.table = None
        self.diagram = None
        self.svg_depth = 0
        self.video = None

    def text(self, value):
        self.buffers[-1].append(value)

    # Inline markup collects its own words, so the markers can sit against
    # them: "**Just Saw**". Markdown reads "** Just Saw **", with the spaces
    # inside, as plain asterisks. Space just inside the element moves outside
    # it.
    def open_inline(self):
        self.buffers.append([])

    def close_inline(self, left, right=None):
        inner = "".join(self.buffers.pop())
        words = " ".join(inner.split())
        before = " " if inner[:1].isspace() else ""
        after = " " if inner[-1:].isspace() else ""
        self.text(before + (left + words + (left if right is None else right) if words else "") + after)

    def flush(self):
        words = " ".join("".join(self.buffers[-1]).split())
        self.buffers[-1] = []
        if words:
            self.blocks.append(self.prefix + words)
        self.prefix = ""

    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        if self.skipping:
            if tag not in self.VOID:
                self.skipping += 1
            return
        if self.diagram is not None:
            if tag in ("title", "desc"):
                self.diagram.append([])
            self.svg_depth += 1
            return

        classes = (a.get("class") or "").split()

        # A video is a poster and a player until somebody presses it, which
        # as text is a link to where it can be watched.
        if tag == "figure" and "video" in classes:
            self.flush()
            self.video = a.get("data-title") or "Video"
            return
        if tag == "a" and "poster" in classes:
            self.blocks.append(f"[Video: {self.video}]({urljoin(self.url, a['href'])})")
            self.skipping = 1
            return
        if tag == "figcaption" and self.video:
            self.skipping = 1
            return

        # An upright drawing is the phone's copy of the wide one beside it,
        # which has already said the same in words.
        hidden = a.get("aria-hidden") == "true" or "crumbs" in classes or "onward" in classes or "upright" in classes
        if tag in self.SKIP or hidden or (tag == "svg" and a.get("role") != "img"):
            if tag not in self.VOID:
                self.skipping = 1
            return
        if tag == "svg":
            self.flush()
            self.diagram = []
            self.svg_depth = 0
        elif tag in ("h1", "h2", "h3", "h4"):
            self.flush()
            self.prefix = "#" * int(tag[1]) + " "
        elif tag in ("p", "figcaption", "dd", "blockquote"):
            self.flush()
        elif tag == "dt":
            self.flush()
            self.open_inline()
        elif tag in ("ul", "ol"):
            self.flush()
            self.depth += 1
        elif tag == "li":
            self.flush()
            self.prefix = "  " * (self.depth - 1) + "- "
        elif tag == "pre":
            self.flush()
            self.pre = []
        elif tag == "table":
            self.flush()
            self.table = []
        elif tag == "tr" and self.table is not None:
            self.table.append([])
        elif tag in ("td", "th") and self.table is not None:
            self.buffers.append([])
        elif tag in ("code", "strong", "b", "em", "i") and self.pre is None:
            self.open_inline()
        elif tag == "a":
            self.links.append(urljoin(self.url, a["href"]) if a.get("href") else None)
            self.open_inline()
        elif tag == "br":
            self.text(" ")
        elif tag == "img" and a.get("alt"):
            self.text(f"[Image: {a['alt']}]")

    def handle_startendtag(self, tag, attrs):
        # A self-closed element opens and closes at once, so the depth stays
        # the same.
        if self.diagram is not None or self.skipping:
            return
        if tag in self.VOID:
            self.handle_starttag(tag, attrs)

    def handle_endtag(self, tag):
        if self.skipping:
            self.skipping -= 1
            return
        if self.diagram is not None:
            if self.svg_depth == 0:
                said = [" ".join("".join(part).split()) for part in self.diagram]
                self.blocks.append("[Diagram: " + " ".join(s.rstrip(".") + "." for s in said if s) + "]")
                self.diagram = None
            else:
                self.svg_depth -= 1
            return

        if tag in ("h1", "h2", "h3", "h4", "p", "figcaption", "dd", "li", "blockquote"):
            self.flush()
        elif tag == "dt":
            self.close_inline("**")
            self.flush()
        elif tag in ("ul", "ol"):
            self.flush()
            self.depth -= 1
        elif tag == "figure" and self.video:
            self.video = None
        elif tag == "pre" and self.pre is not None:
            self.blocks.append("```\n" + "".join(self.pre).strip("\n") + "\n```")
            self.pre = None
        elif tag in ("td", "th") and self.table is not None:
            cell = " ".join("".join(self.buffers.pop()).split()).replace("|", "\\|")
            self.table[-1].append(cell)
        elif tag == "table" and self.table is not None:
            rows = [row for row in self.table if row]
            if rows:
                width = max(len(row) for row in rows)
                rows = [row + [""] * (width - len(row)) for row in rows]
                lines = ["| " + " | ".join(rows[0]) + " |", "|" + "---|" * width]
                lines += ["| " + " | ".join(row) + " |" for row in rows[1:]]
                self.blocks.append("\n".join(lines))
            self.table = None
        elif tag == "code" and self.pre is None:
            self.close_inline("`")
        elif tag in ("strong", "b") and self.pre is None:
            self.close_inline("**")
        elif tag in ("em", "i") and self.pre is None:
            self.close_inline("*")
        elif tag == "a" and self.links:
            target = self.links.pop()
            self.close_inline("[", f"]({target})") if target else self.close_inline("")

    def handle_data(self, value):
        if self.skipping:
            return
        if self.diagram is not None:
            if self.diagram:
                self.diagram[-1].append(value)
            return
        if self.pre is not None:
            self.pre.append(value)
        else:
            self.text(value)

    def markdown(self):
        """The blocks, a blank line apart, except that a list is kept tight."""
        self.flush()
        out = []
        for block in self.blocks:
            item = block.lstrip().startswith("- ")
            if out and item and out[-1][1]:
                out.append(("\n", item))
            elif out:
                out.append(("\n\n", item))
            out.append((block, item))
        return "".join(text for text, _ in out)


def llms_full(pages):
    lines = [
        "# Overtonium, the whole site",
        "",
        f"> {fill(data.LLMS_SUMMARY)}",
        "",
        f"Every page of {data.BASE} as Markdown, in the order the site lists them, so the whole of it can be read in one request. "
        f"The short version, with links into each page, is {data.BASE}llms.txt.",
    ]
    for page, text in pages:
        lines += ["", "---", "", page_markdown(page, text)]
    return "\n".join(lines) + "\n"


def page_markdown(page, text):
    """One page as llms-full.txt carries it, and as its index.html.md is."""
    reader = Markdown(data.BASE + page["path"])
    reader.feed(main_of(text))
    lines = [f"Page: {fill(page['title'])}", f"URL: {data.BASE + page['path']}", f"Last changed: {MODIFIED[page['path']]}", ""]
    lines.append(reader.markdown())
    return "\n".join(lines)


def prettier(path, text):
    local = ROOT / "node_modules/.bin/prettier"
    command = [str(local)] if local.exists() else ["npx", "--no-install", "prettier"]
    done = subprocess.run(command + ["--stdin-filepath", str(path)], input=text, capture_output=True, text=True, cwd=ROOT)
    if done.returncode != 0:
        sys.exit(f"prettier refused {path}:\n{done.stderr}\nRun npm ci first if it is not installed.")
    return done.stdout


def main():
    check = "--check" in sys.argv[1:]

    names = preset_names()
    COUNTS["presets"] = spelt(len(names))
    COUNTS["preset_names"] = ", ".join(names)
    COUNTS["parameters"] = len(parameters())

    dates = json.loads(DATES.read_text(encoding="utf-8")) if DATES.exists() else {}
    changed = []

    pages = [(page, DOCS / page["path"] / "index.html") for page in data.PAGES]
    pages.append((data.NOT_FOUND, DOCS / data.NOT_FOUND["file"]))
    gather_clips(pages)

    written = {}
    for page, path in pages:
        written[path] = prettier(path, build(page, path.read_text(encoding="utf-8"), path, dates, changed))

    built = [(page, written[path]) for page, path in pages if page is not data.NOT_FOUND]
    written[DOCS / "moved.js"] = prettier(DOCS / "moved.js", moved(written))
    written[DOCS / "sitemap.xml"] = sitemap()
    written[DOCS / "llms.txt"] = llms()
    written[DOCS / "llms-full.txt"] = llms_full(built)
    for page, text in built:
        path = DOCS / page["path"] / "index.html.md"
        written[path] = prettier(path, page_markdown(page, text) + "\n")
    written[DATES] = prettier(DATES, json.dumps(dates, indent=4) + "\n")

    stale = []
    for path, after in written.items():
        before = path.read_text(encoding="utf-8") if path.exists() else None
        if after != before:
            stale.append(path.relative_to(ROOT))
            if not check:
                path.write_text(after, encoding="utf-8")

    if check and stale:
        for path in stale:
            print(f"::error file={path}::{path} is not what Tools/build_site.py writes. Run it and commit the result.")
        if changed:
            print(f"::error::the words changed on {', '.join(changed)}, so the day each was last modified has to move with them")
        sys.exit(1)

    verb = "would change" if check else "rewrote"
    print(f"{verb} {len(stale)} of {len(written)} files" if stale else f"all {len(written)} files are current")
    if changed and not check:
        print(f"dated today: {', '.join(changed)}")


if __name__ == "__main__":
    main()
