# Adds the page's non-move sections (engine numbers, defense, movement) to <char>_data.json as "sections".
# usage: python3 html_sections_to_json.py index.html chunli_data.json
import re, html, json, sys
page, js = sys.argv[1], sys.argv[2]
s = open(page).read()
WANT = ('Engine numbers', 'Defense', 'Movement')
def txt(x): return html.unescape(re.sub(r'<[^>]+>', '', x)).strip()
heads = [(m.start(), txt(m.group(1))) for m in re.finditer(r'<h2[^>]*>(.*?)</h2>', s)]
out = []
for n, (pos, title) in enumerate(heads):
    if not title.startswith(WANT): continue
    end = heads[n + 1][0] if n + 1 < len(heads) else len(s)
    blk = s[pos:end]
    notes = [txt(p) for p in re.findall(r'<p[^>]*>(.*?)</p>', blk, re.S)]
    for t in re.findall(r'<table.*?</table>', blk, re.S):
        cols = [txt(c) for c in re.findall(r'<th[^>]*>(.*?)</th>', (re.search(r'<thead>(.*?)</thead>', t, re.S) or [None, ''])[1], re.S)]
        rows = []
        body = (re.search(r'<tbody>(.*?)</tbody>', t, re.S) or [None, t])[1]
        for r in re.findall(r'<tr[^>]*>(.*?)</tr>', body, re.S):
            cells = [txt(c) for c in re.findall(r'<t[hd][^>]*>(.*?)</t[hd]>', r, re.S)]
            if len(cells) == 1: rows.append({'heading': cells[0]})
            elif cells: rows.append({'name': cells[0], 'cells': cells[1:]})
        out.append({'title': title, 'note': ' '.join(notes), 'columns': cols[1:] if cols and cols[0] == '' else cols, 'rows': rows})
        notes = []
d = json.load(open(js))
d['sections'] = out
json.dump(d, open(js, 'w'), indent=1, ensure_ascii=False)
print([(o['title'], len(o['rows'])) for o in out])
