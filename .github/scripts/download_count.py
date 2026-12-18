"""Puts the current download count on the front page, run by the Pages workflow
just before it publishes.

The count is every download of every file on every release, as GitHub reports
it. Each of those files is the plugin, in an installer or a zip, so the sum is
the number of times someone downloaded Overtonium.

The committed pages hold the count from the last time someone ran this by hand.
The workflow runs it on its own checkout, so what is published is current
while the repository stays as it was. The Pages workflow also runs once a day
so the number keeps moving between releases.

When GitHub cannot be reached, the pages keep the number they have and the run
carries a warning. A count a day or two old is better than no site.

    download_count.py           write the count into docs/
    download_count.py --print   print the count and change nothing
"""

import json
import os
import re
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DOCS = ROOT / "docs"
REPOSITORY = os.environ.get("GITHUB_REPOSITORY", "benjamindehli/overtonium")

# Each file that carries the count, and the pattern its number sits in. The
# number is the second group.
PLACES = [
    (DOCS / "index.html", re.compile(r'(<dd class="downloads">)([0-9,]+)(</dd>)')),
    (DOCS / "index.html.md", re.compile(r"(\*\*Downloads\*\*\n\n)([0-9,]+)(\n)")),
    (DOCS / "llms-full.txt", re.compile(r"(\*\*Downloads\*\*\n\n)([0-9,]+)(\n)")),
]


def fetch(url):
    request = urllib.request.Request(url, headers={"Accept": "application/vnd.github+json"})
    token = os.environ.get("GH_TOKEN")
    if token:
        request.add_header("Authorization", f"Bearer {token}")
    with urllib.request.urlopen(request, timeout=30) as response:
        return json.load(response)


def count():
    total = 0
    page = 1
    while True:
        releases = fetch(f"https://api.github.com/repos/{REPOSITORY}/releases?per_page=100&page={page}")
        if not releases:
            return total
        total += sum(asset["download_count"] for release in releases for asset in release["assets"])
        page += 1


def main():
    try:
        total = count()
    except Exception as error:  # any failure leaves the committed number
        print(f"::warning::could not read the download count from GitHub, publishing the committed one: {error}")
        return

    if total <= 0:
        print(f"::warning::GitHub reported {total} downloads, publishing the committed count")
        return

    shown = f"{total:,}"
    if "--print" in sys.argv:
        print(shown)
        return

    for path, pattern in PLACES:
        text = path.read_text(encoding="utf-8")
        new, found = pattern.subn(lambda m: m.group(1) + shown + m.group(3), text)
        if found != 1:
            sys.exit(f"{path.relative_to(ROOT)}: expected the download count once, found it {found} times")
        path.write_text(new, encoding="utf-8")
    print(f"{shown} downloads")


main()
