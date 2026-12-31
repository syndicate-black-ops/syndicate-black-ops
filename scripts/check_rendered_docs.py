#!/usr/bin/env python3
"""Check rendered docs for unresolved internal links and Markdown printed as prose."""
from html.parser import HTMLParser
from pathlib import Path
import re
import sys
from urllib.parse import unquote, urljoin, urlsplit


class Page(HTMLParser):
    def __init__(self):
        super().__init__()
        self.ids = set()
        self.links = set()
        self.text = []
        self.skip = 0

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if 'id' in attrs:
            self.ids.add(attrs['id'])
        if tag == 'a' and 'href' in attrs:
            self.links.add(attrs['href'])
        if tag in ('pre', 'script', 'style', 'code'):
            self.skip += 1
        if tag in ('p', 'li', 'td', 'div', 'h1', 'h2', 'h3'):
            self.text.append('\n')

    def handle_endtag(self, tag):
        if tag in ('pre', 'script', 'style', 'code'):
            self.skip -= 1

    def handle_data(self, data):
        if not self.skip:
            self.text.append(data)


def check(root):
    pages = {}
    errors = set()
    for path in sorted(root.rglob('*.html')):
        name = path.relative_to(root).as_posix()
        page = Page()
        page.feed(path.read_text(encoding='utf-8'))
        page.close()
        pages[name] = page
        for line in ''.join(page.text).splitlines():
            if re.search(r'\]\(\s*[^()\s]+\)', line):
                errors.add(f'{name}: visible Markdown: {line.strip()[:220]}')
        page.text.clear()

    if not pages:
        raise SystemExit(f'No HTML pages in {root}')
    for name, page in pages.items():
        for href in page.links:
            url = urlsplit(urljoin('/' + name, href))
            if url.scheme or url.netloc:
                continue
            dest = unquote(url.path).strip('/') or 'index.html'
            target = next((pages[key] for key in (dest, dest + '.html', dest + '/index.html')
                           if key in pages), None)
            if target is None:
                if not (root / dest).is_file():
                    errors.add(f'{name}: missing target {href}')
            elif url.fragment and unquote(url.fragment) not in target.ids:
                errors.add(f'{name}: missing anchor {href}')
    for error in sorted(errors):
        print(error)
    print(f'Rendered docs checked {len(pages)} HTML pages and found {len(errors)} link error(s).')
    return int(bool(errors))


if __name__ == '__main__':
    if len(sys.argv) != 2:
        raise SystemExit('Usage: check_rendered_docs.py BUILD_DIR')
    sys.exit(check(Path(sys.argv[1])))
