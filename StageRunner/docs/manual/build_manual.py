#!/usr/bin/env python3
"""Build the German HTML/PDF manual from manual_content.json (requires ReportLab)."""
from pathlib import Path
import html, json
from reportlab.pdfgen import canvas
from reportlab.platypus import SimpleDocTemplate, Paragraph, Spacer, Table, TableStyle, PageBreak, Preformatted, KeepInFrame
from reportlab.lib.styles import getSampleStyleSheet, ParagraphStyle
from reportlab.lib import colors
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.lib.enums import TA_LEFT
from reportlab.platypus.tableofcontents import TableOfContents
ROOT=Path(__file__).resolve().parents[3]
HERE=Path(__file__).resolve().parent
DATA=json.loads((HERE/'manual_content.json').read_text())
OUT=ROOT/'output/pdf/StageRunner_Handbuch_DE.pdf'
OUT.parent.mkdir(parents=True,exist_ok=True)
for name,file in [('DejaVu','DejaVuSans.ttf'),('DejaVu-Bold','DejaVuSans-Bold.ttf'),('DejaVuMono','DejaVuSansMono.ttf')]:
 candidates=list(Path('/usr/share/fonts').rglob(file))
 if not candidates:
  raise RuntimeError('Required font not installed: '+file)
 pdfmetrics.registerFont(TTFont(name,str(candidates[0])))
pdfmetrics.registerFontFamily('DejaVu',normal='DejaVu',bold='DejaVu-Bold',italic='DejaVu',boldItalic='DejaVu-Bold')
styles=getSampleStyleSheet()
for key in ['Normal','BodyText','Heading1','Heading2','Heading3']:
 styles[key].fontName='DejaVu'
styles['BodyText'].fontSize=9;styles['BodyText'].leading=12.4;styles['BodyText'].spaceAfter=6
styles['Heading1'].fontName='DejaVu-Bold';styles['Heading1'].fontSize=21;styles['Heading1'].leading=26;styles['Heading1'].spaceAfter=14
styles['Heading2'].fontName='DejaVu-Bold';styles['Heading2'].fontSize=11;styles['Heading2'].leading=15;styles['Heading2'].spaceBefore=10;styles['Heading2'].spaceAfter=6
styles.add(ParagraphStyle('Cell',fontName='DejaVu',fontSize=8.2,leading=11,spaceAfter=0))
styles.add(ParagraphStyle('Source',fontName='DejaVu',fontSize=7.4,leading=11,textColor=colors.HexColor('#536477'),spaceBefore=12))
styles.add(ParagraphStyle('CodeX',fontName='DejaVuMono',fontSize=8,leading=11,backColor=colors.HexColor('#edf3f7'),borderPadding=9,spaceBefore=6,spaceAfter=10))
def clean(x):return html.escape(x)
def para(x,sty='BodyText'):return Paragraph(clean(x),styles[sty])
class Doc(SimpleDocTemplate):
 def afterFlowable(self,flow):
  if isinstance(flow,Paragraph) and flow.style.name=='Heading1':
   title=flow.getPlainText(); key='chapter'+str(self.page)
   self.canv.bookmarkPage(key); self.canv.addOutlineEntry(title,key,0)
   if title[:2].isdigit(): self.notify('TOCEntry',(0,title,self.page,key))
def footer(c,d):
 c.setStrokeColor(colors.HexColor('#dce4ec'));c.line(44,40,551,40)
 c.setFont('DejaVu',7);c.setFillColor(colors.HexColor('#536477'))
 c.drawString(44,27,'StageRunner | V1.03.00.00 | Dokumentationsstand 09.12.2026')
 c.drawRightString(551,27,str(d.page))
story=[Spacer(1,90),para('STAGERUNNER','Heading1'),para('Bedienhandbuch und technische Referenz','Heading2'),para('Audio · Video · DMX · Sequenzen · Timelines · FxScript'),Spacer(1,30),para('V1.03.00.00 / Zeugin'),para('Deutsch · Stand 9. Dezember 2026'),para('Grundlage: Quellcode-Arbeitsstand auf Commit 5ac489a einschließlich der zum Erstellungszeitpunkt vorhandenen lokalen Änderungen.'),Spacer(1,20),para('Dieses Handbuch beschreibt die implementierten Funktionen. Es ersetzt keine Abnahme am konkreten Audio-, Video- und DMX-System. Betriebssystemabhängige Geräte und Codecs wurden für diese Dokumentation nicht praktisch getestet.'),PageBreak(),para('Inhalt','Heading1')]
toc=TableOfContents()
toc.levelStyles=[ParagraphStyle('TOC',fontName='DejaVu',fontSize=10,leading=22)]
story.append(toc)
body=[]
for i,s in enumerate(DATA,1):
 story.extend([PageBreak(),para(f'{i:02d}  {s["title"]}','Heading1')]); parts=[]
 chapter_start=len(story)
 for b in s['blocks']:
  kind=b[0]
  if kind=='p':story.append(para(b[1]));parts.append('<p>'+clean(b[1])+'</p>')
  elif kind=='h':story.append(para(b[1],'Heading2'));parts.append('<h3>'+clean(b[1])+'</h3>')
  elif kind=='code':story.append(Preformatted(b[1],styles['CodeX']));parts.append('<pre><code>'+clean(b[1])+'</code></pre>')
  elif kind=='list':
   parts.append('<ol>'+''.join('<li>'+clean(x)+'</li>' for x in b[1])+'</ol>')
   for n,x in enumerate(b[1],1):story.append(para(f'{n}. {x}'))
  elif kind=='table':
   rows=b[1];width=507/len(rows[0]); t=Table([[para(c,'Cell') for c in r] for r in rows],colWidths=[width]*len(rows[0]),repeatRows=1,hAlign='LEFT')
   t.setStyle(TableStyle([('BACKGROUND',(0,0),(-1,0),colors.HexColor('#e1edf3')),('ROWBACKGROUNDS',(0,1),(-1,-1),[colors.white,colors.HexColor('#f4f7fa')]),('VALIGN',(0,0),(-1,-1),'TOP'),('LEFTPADDING',(0,0),(-1,-1),8),('RIGHTPADDING',(0,0),(-1,-1),8),('TOPPADDING',(0,0),(-1,-1),5),('BOTTOMPADDING',(0,0),(-1,-1),5),('LINEBELOW',(0,0),(-1,0),.7,colors.HexColor('#9eb7c9'))]))
   story.extend([t,Spacer(1,8)])
   parts.append('<div class="tablewrap"><table>'+''.join('<tr>'+''.join(('<th>' if j==0 else '<td>')+clean(c)+('</th>' if j==0 else '</td>') for c in r)+'</tr>' for j,r in enumerate(rows))+'</table></div>')
 source='Quellennachweis (relativ zu StageRunner/): '+s['source']
 story.append(para(source,'Source'));parts.append('<p class="source">'+clean(source)+'</p>')
 chapter_content=story[chapter_start:]
 del story[chapter_start:]
 if i==14:
  split=next(j for j,f in enumerate(chapter_content) if isinstance(f,Paragraph) and f.getPlainText()=='Wichtige Unterschiede zur alten Hilfe')
  story.extend([KeepInFrame(507,660,chapter_content[:split],mode='shrink'),PageBreak(),para('FxScript: Anwendung und Beispiele','Heading2'),KeepInFrame(507,690,chapter_content[split:],mode='shrink')])
 else:
  story.append(KeepInFrame(507,660,chapter_content,mode='shrink'))
 body.append(f'<section id="kap{i}"><h2>{i:02d} {clean(s["title"])}</h2>'+''.join(parts)+'</section>')
Doc(str(OUT),pagesize=(595.28,841.89),leftMargin=44,rightMargin=44,topMargin=42,bottomMargin=52,title='StageRunner - Bedienhandbuch und technische Referenz',author='StageRunner Dokumentation').multiBuild(story,onFirstPage=footer,onLaterPages=footer)
css='''*{box-sizing:border-box}html{scroll-behavior:smooth}body{margin:0;color:#172d40;background:#f3f6f9;font:16px/1.65 system-ui,sans-serif}nav{position:fixed;inset:0 auto 0 0;width:285px;padding:24px;overflow:auto;background:#122d42;color:white}nav a{display:block;color:#dceaf4;text-decoration:none;padding:6px 0;font-size:14px}nav a:hover{color:#65dfce}main{max-width:1120px;margin-left:285px;padding:45px 55px}header,section{background:white;border-radius:12px;padding:34px;margin-bottom:24px;box-shadow:0 2px 9px #102f4410}h1{font-size:48px;line-height:1.1}h2{font-size:29px;line-height:1.3;color:#123e5b}h3{margin-top:30px;font-size:20px}p,li{max-width:80ch}li{margin-bottom:10px}pre{background:#edf3f7;padding:18px;border-left:4px solid #20998d;white-space:pre-wrap;overflow-wrap:anywhere;line-height:1.5}table{border-collapse:collapse;width:100%;font-size:14px}th,td{text-align:left;vertical-align:top;padding:12px;border-bottom:1px solid #dce4ec}th{background:#e1edf3}tr:nth-child(even){background:#f4f7fa}.source{font-size:12px;color:#607489;overflow-wrap:anywhere}.tag{color:#17877b;letter-spacing:2px;font-weight:bold}.tablewrap{overflow:auto}a{color:#126a88}@media(max-width:900px){nav{position:static;width:auto;max-height:320px}main{margin:0;padding:16px}header,section{padding:22px}h1{font-size:36px}}@media print{body{background:white;font-size:10pt}nav{position:static;width:auto;background:white;color:black;break-after:page}nav a{color:black}main{margin:0;padding:0;max-width:none}header,section{box-shadow:none;padding:0;break-before:page}h2,h3{break-after:avoid}tr,pre{break-inside:avoid}a{color:inherit}@page{size:A4;margin:18mm}}'''
nav='<nav aria-label="Inhaltsverzeichnis"><b>STAGERUNNER</b><p>Handbuch / Deutsch</p>'+''.join(f'<a href="#kap{i}">{i:02d} {clean(s["title"])}</a>' for i,s in enumerate(DATA,1))+'</nav>'
head='<header><p class="tag">BEDIENHANDBUCH + REFERENZ</p><h1>StageRunner</h1><p>Audio · Video · DMX · Sequenzen · Timelines · FxScript</p><p><b>V1.03.00.00 / Zeugin</b><br>Stand 9. Dezember 2026 · Commit 5ac489a mit lokalen Änderungen</p><p>Quellcodebasierte Dokumentation des vorhandenen Programms. Geräte, Codecs und plattformspezifische Funktionen sind am Zielsystem zu prüfen.</p></header>'
(HERE/'StageRunner_Handbuch_DE.html').write_text('<!doctype html><html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>StageRunner - Handbuch</title><style>'+css+'</style></head><body>'+nav+'<main>'+head+''.join(body)+'</main></body></html>')
print(OUT);print(HERE/'StageRunner_Handbuch_DE.html')
