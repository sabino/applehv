#!/usr/bin/env python3
"""Build the optional standalone engineering book from repository Markdown.

Requires the separately installed packages in requirements-docs.txt.
Core builds and tests do not require these packages or this renderer.
"""
from pathlib import Path
import argparse
import html
import json
import re
ROOT=Path(__file__).resolve().parents[1]
CSS=r'''
@page { size: A4; margin: 19mm 19mm 18mm; @top-left { content: "AppleHV / Engineering specification"; font-family: sans-serif; font-size: 8pt; color: #526575; } @bottom-left {content: "Research scaffold 0.1.0 · 17 September 2026";font-family: sans-serif;font-size: 7.5pt;color:#526575;} @bottom-right {content: counter(page);font-family:sans-serif;font-size:8pt;color:#173a52;} }
@page:first { @top-left {content:none;} @bottom-left {content:none;} @bottom-right {content:none;} }
body {font-family: "DejaVu Sans", sans-serif; font-size: 9.5pt; line-height:1.43; color:#243544; margin:0;}
h1,h2,h3 {font-family:"DejaVu Sans",sans-serif;line-height:1.22;break-after:avoid;color:#173a52;}
h1 {font-size:23pt;margin:0 0 8mm;font-weight:700;letter-spacing:-0.65pt;}
h2 {font-size:13.5pt;margin:6mm 0 2.6mm;}
h3 {font-size:11pt;margin:4mm 0 2mm;}
p {margin:0 0 3.2mm;orphans:3;widows:3;}
a {color:#14716e;text-decoration:none;overflow-wrap:anywhere;}
strong {font-weight:700;}
code {font-family:"DejaVu Sans Mono",monospace;font-size:8.25pt;overflow-wrap:anywhere;}
pre {background:#f0f4f6;border-left:2.5pt solid #2b7d7b;padding:3mm 3.5mm;line-height:1.4;white-space:pre-wrap;overflow-wrap:anywhere;break-inside:avoid;}
pre code {font-size:7.6pt;}
table {border-collapse:collapse;width:100%;table-layout:fixed;font-size:8.1pt;line-height:1.37;margin:3mm 0 5mm;}
thead {display:table-header-group;background:#e7eff3;}
th {font-weight:700;text-align:left;color:#173a52;padding:2.2mm;border-bottom:1pt solid #93a9b8;}
td {padding:2mm;border-bottom:0.4pt solid #d6e0e6;vertical-align:top;overflow-wrap:anywhere;}
tr {break-inside:avoid;}
ul,ol {margin:2mm 0 4mm;padding-left:6mm;} li {margin:1mm 0;}
section.chapter {break-before:page;}
.cover {height:246mm;display:block;box-sizing:border-box;border-top:8pt solid #173a52;padding-top:23mm;}
.cover .eyebrow {font-size:10pt;color:#187a76;letter-spacing:2pt;text-transform:uppercase;}
.cover h1 {font-size:48pt;margin:13mm 0 5mm;letter-spacing:-2pt;}
.cover h2 {font-size:23pt;max-width:145mm;margin:0 0 11mm;font-weight:400;}
.cover .subtitle {font-size:12pt;max-width:145mm;line-height:1.6;}
.cover .scope {margin-top:15mm;padding:5mm;background:#eef3f5;border-left:3pt solid #2b7d7b;font-size:10pt;}
.cover .meta {margin-top:15mm;font-size:9pt;color:#526575;}
.toc {break-before:page;}
.toc li {list-style:none;margin:0 0 2.3mm;}
.toc ul {padding:0;}
.toc a {color:#243544;display:block;}
.toc a::after {content:leader('.') target-counter(attr(href),page);}
.note {padding:4mm;background:#eef3f5;font-size:9pt;}
@media screen {body{max-width:950px;margin:40px auto;padding:0 24px;} .cover{height:auto;padding-bottom:40px;} section.chapter{margin-top:70px;} .toc a::after{content:none;} }
'''
def main():
    import mistune
    from weasyprint import HTML
    ap=argparse.ArgumentParser();ap.add_argument('--out-dir',default=str(ROOT/'dist'));args=ap.parse_args()
    out=Path(args.out_dir);out.mkdir(parents=True,exist_ok=True)
    paths=[ROOT/'README.md']+sorted(p for p in (ROOT/'docs').glob('[0-9][0-9]-*.md') if p.name!='00-index.md')+sorted((ROOT/'docs/adr').glob('*.md'))+[ROOT/'backlog/README.md',ROOT/'docs/references.md']
    names={str(p.relative_to(ROOT)):f'chapter-{i}' for i,p in enumerate(paths)}
    md=mistune.create_markdown(escape=True,plugins=['table'])
    chapters=[];toc=[]
    for i,p in enumerate(paths):
        text=p.read_text();title=text.splitlines()[0].lstrip('# ')
        if p==ROOT/'README.md':title='Overview and quick start';text=re.sub(r'^# .*', '# '+title,text,count=1)
        if p==ROOT/'backlog/README.md':title='Appendix: implementation queue';text=re.sub(r'^# .*','# '+title,text,count=1)
        rendered=md(text)
        def rewrite_link(m):
            href=html.unescape(m.group(1));label=m.group(2)
            if '://' in href or href.startswith('#'):return m.group(0)
            target=(p.parent/href.split('#')[0]).resolve()
            try:key=str(target.relative_to(ROOT))
            except ValueError:return label
            if key in names:return f'<a href="#{names[key]}">{label}</a>'
            return label+' <span>(repository file)</span>'
        rendered=re.sub(r'<a href="([^"]+)">(.*?)</a>',rewrite_link,rendered,flags=re.S)
        if p.name=='references.md':
            rendered=re.sub(r'<h2>(S\d{2}):',lambda m:f'<h2 id="ref-{m.group(1)}">{m.group(1)}:',rendered)
        rendered=re.sub(r'\[(S\d{2}(?:, S\d{2})*)\]',lambda m:'['+', '.join(f'<a href="#ref-{s}">{s}</a>' for s in m.group(1).split(', '))+']',rendered)
        anchor=names[str(p.relative_to(ROOT))]
        chapters.append(f'<section class="chapter" id="{anchor}">{rendered}</section>')
        toc.append(f'<li><a href="#{anchor}">{html.escape(title)}</a></li>')
    cover=book_cover()
    contents='<section class="toc"><h1>Contents</h1><p>Design proposals and executed results are intentionally separate. Read the research corrections and validation report before implementing a backend.</p><ul>'+''.join(toc)+'</ul></section>'
    updated=json.loads((ROOT/'specs/host/pinephone-a64.json').read_text())['updated']
    css=CSS.replace('Research scaffold 0.1.0 · 17 September 2026',
                    'Research port 0.1.0 - '+updated)
    doc='<!doctype html><html lang="en"><head><meta charset="utf-8"><title>AppleHV Engineering Specification</title><style>'+css+'</style></head><body>'+cover+contents+''.join(chapters)+'</body></html>'
    hp=out/'AppleHV_Engineering_Specification.html';pp=out/'AppleHV_Engineering_Specification.pdf'
    hp.write_text(doc);HTML(string=doc,base_url=str(ROOT)).write_pdf(pp)
    print(json.dumps({'html':str(hp),'pdf':str(pp),'chapters':len(paths)},indent=2))
def book_cover():
    """Use the maintained physical profile rather than a stale release claim."""
    profile=json.loads((ROOT/'specs/host/pinephone-a64.json').read_text())
    current=profile['current_physical_checkpoint']
    if not current['springboard_interaction_confirmed']:
        raise ValueError('Cover requires the documented physical checkpoint')
    updated=html.escape(profile['updated'])
    return '''<div class="cover"><div class="eyebrow">Native port research / 0.1.0</div><h1>AppleHV</h1><h2>Original iPhone OS userspace on PinePhone</h2><p class="subtitle">Engineering specification, implementation records and evidence from reference emulation and physical native execution.</p><div class="scope"><strong>Physically demonstrated:</strong> adapted original XNU, N45AP 4A102 SpringBoard interaction, offline Photos pinch, Settings brightness, screenshots and clean reboot.<br><strong>Still open:</strong> measured spinlock speed, boot/app regression, complete M68AP support, audio playback, networking/modem and GPU acceleration.</div><p class="meta">Prepared for Sabino<br>'''+updated+'''<br>Original sources and bounded evidence; private firmware and derived images are excluded.</p></div>'''

if __name__=='__main__':main()
