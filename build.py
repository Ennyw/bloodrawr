import json
U='https://ennyw.github.io/bloodrawr/'; G='https://github.com/Ennyw/bloodrawr'; R=G+'/releases/latest/download/'
def teeth(up):
    hs=[30,42,36,60,34,46,40,32,44,37,60,34,48,41,31]; w=100/len(hs)*12.8; p=''
    for i,h in enumerate(hs):
        x=i*w+w*.04; b=w*.92; r=12
        p+= f'M{x:.1f} 0h{b:.1f}v{h-r}a{r} {r} 0 0 1-{r} {r}h-{b-2*r:.1f}a{r} {r} 0 0 1-{r}-{r}z' if up else f'M{x:.1f} 64h{b:.1f}v-{h-r}a{r} {r} 0 0 0-{r}-{r}h-{b-2*r:.1f}a{r} {r} 0 0 0-{r} {r}z'
    return f'<svg class="teeth jaw {"up" if up else "down"}" viewBox="0 0 1280 64" preserveAspectRatio="none" aria-hidden="true"><path d="{p}"/></svg>'
def head(title,desc,path,ld,extra=''):
    d='../' if path else ''
    return f'''<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>{title}</title>
<meta name="description" content="{desc}">
<link rel="canonical" href="{U}{path}">
<meta name="theme-color" content="#d8152a">
<meta property="og:type" content="{'article' if path else 'website'}">
<meta property="og:site_name" content="BloodRawr">
<meta property="og:title" content="{title}">
<meta property="og:description" content="{desc}">
<meta property="og:url" content="{U}{path}">
<meta property="og:image" content="{U}a/card.png">
<meta property="og:image:width" content="1280"><meta property="og:image:height" content="640">
<meta property="og:image:alt" content="A big red mouth with bored eyes. Inside it: BloodRawr, archives that heal themselves">
<meta name="twitter:card" content="summary_large_image">
<meta name="twitter:creator" content="@El_Stradamus">
<link rel="icon" href="{d}a/logo.svg" type="image/svg+xml">
<link rel="apple-touch-icon" href="{d}a/touch.png">
<link rel="preload" href="{d}a/display.woff2" as="font" type="font/woff2" crossorigin>
<link rel="stylesheet" href="{d}a/s.css">
<script type="application/ld+json">{json.dumps(ld,ensure_ascii=False)}</script>{extra}
</head>
'''
def top(d=''):
    return f'''<div class="wrap top">
<a class="name" href="{d or './'}">BloodRawr</a>
<div class="eyes" aria-hidden="true"><div class="eye"><i></i></div><div class="eye"><i></i></div></div>
<nav aria-label="Main"><a class="wide" href="{d}how-it-heals/">How it heals</a><a href="{G}">GitHub</a></nav>
</div>'''
def end(d=''):
    return f'''<footer class="end">{teeth(True)}{teeth(False)}
<div class="face"><div class="wrap"><div class="row"><h2>Free, and it has teeth.</h2><a class="btn" href="{R}BloodRawr.exe">Download for Windows</a></div>
<p>BloodRawr is open source under the MIT licence, and written in <a href="https://github.com/anomalyco/blood">Blood</a>. The code, the Linux version and older releases are <a href="{G}">on GitHub</a>, where a star helps other people find it. It isn’t made by, connected to or approved by win.rar GmbH.</p></div></div></footer>
</body>
</html>
'''
QA=[
('How do I open a RAR file for free?','Download BloodRawr, open it, and drop the RAR on it. It opens RAR, 7z, ZIP, TAR, ISO, CAB and more, including ones with a password. There’s no trial and nothing to install.'),
('Can it fix a RAR or ZIP that’s already broken?','No. It can only heal .rawr files, because the repair data has to be there before the damage happens. For a broken RAR, try WinRAR’s own repair, or download it again.'),
('Is a .rawr stuck with BloodRawr?','No. It’s a 7z underneath. Rename it to .7z and 7-Zip opens it. The format is written up in public, so anyone can support it.'),
('How much damage can it heal?','Up to about 5% of the file, or about 10% if it’s under 4 MB. Lots of tiny bad spots all over are harder than one big one. If it can’t heal a file it says so, and gets out whatever is still good.'),
('Is it a backup?','No. It buys you time if a disk or USB stick starts to go. Keep a second copy of anything you’d miss.'),
('Why does Windows warn me about it?','It isn’t signed yet, which costs money or takes time for a free app. If Windows says it protected your PC, choose More info, then Run anyway, if you’re happy to. You can read all the code first.'),
]
ld=[{"@context":"https://schema.org","@type":"SoftwareApplication","name":"BloodRawr","url":U,"image":U+"a/card.png","description":"Free archive app that opens RAR, 7z and ZIP, and makes .rawr archives that repair themselves.","applicationCategory":"UtilitiesApplication","operatingSystem":"Windows 10, Windows 11, Linux","softwareVersion":"3.0.1","downloadUrl":R+"BloodRawr.exe","license":"https://opensource.org/license/mit","offers":{"@type":"Offer","price":"0","priceCurrency":"GBP"},"sameAs":G},
{"@context":"https://schema.org","@type":"FAQPage","mainEntity":[{"@type":"Question","name":q,"acceptedAnswer":{"@type":"Answer","text":a}} for q,a in QA]}]
def race(cap,rows):
    return f'<table class="num"><caption>{cap}</caption><thead><tr><th scope="col">Made with</th><th scope="col">Time</th><th scope="col">Size</th></tr></thead><tbody>'+''.join(f'<tr{" class=us" if i==0 else ""}><th scope="row">{a}</th><td>{b}</td><td>{c}</td></tr>' for i,(a,b,c) in enumerate(rows))+'</tbody></table>'
vs=[('Price','Free','40-day trial, then a licence'),('Open source','Yes','No'),('Download for Windows','2.6 MB','3.7 MB'),('On Linux','A proper window','Command line only'),('Archives that can be repaired','Always','If you tick the box'),('Opens locked RAR, 7z and ZIP','Yes','Yes'),('Makes RAR files','No, only WinRAR may','Yes'),('Repairs broken RAR and ZIP files','No','Yes, if it can'),('Teeth','38','0')]
T='BloodRawr: a free WinRAR alternative with archives that heal themselves'
D='Open RAR, 7z and ZIP files for free, and make .rawr archives that repair themselves when they get damaged. For Windows and Linux. Open source, no trial.'
open('index.html','w').write(head(T,D,'',ld)+f'''<body>
<header class="face">
{top()}
<div class="mouth">{teeth(True)}
<div class="wrap in">
<div>
<h1>Archives that heal themselves.</h1>
<p class="lede">BloodRawr opens RAR, 7z and ZIP for free. It also makes .rawr files, which repair their own damage.</p>
<div class="get"><a class="btn" id="get" href="{R}BloodRawr.exe">Download for Windows</a><a class="btn quiet" id="other" href="{R}BloodRawr-linux.tar.xz">Download for Linux</a></div>
<p class="small" id="sys">2.6 MB on Windows. No installer, no account, no trial.</p>
</div>
<div>
<canvas id="wall" role="img" aria-label="A wall of small pieces that spells .rawr. Biting it removes some pieces, and they get rebuilt."></canvas>
<div class="say"><button class="btn quiet" id="bite" disabled>Take a bite</button><p id="say" role="status">This is real. Press the button, or pick a spot on the wall, and it’ll repair what you break.</p></div>
</div>
</div>
{teeth(False)}</div>
<div class="wrap" style="height:1.6rem"></div>
</header>
<main>
<section><div class="wrap two">
<h2>“The archive is corrupt.”</h2>
<div class="copy">
<p>A big download, an old USB stick, one bad patch on a disk. A few broken bytes can cost you the files inside.</p>
<p>A .rawr keeps about 5% extra, spread through the file. When part of it breaks, BloodRawr spots which pieces are wrong and works them out again from the rest. Your damaged file is left alone, and you get the real thing back.</p>
<p>It was tested by damaging archives in 17,604 random ways, each with up to 4% gone. 99.8% came back exactly the same. It said it couldn’t heal the others, and never passed off a bad repair as a good one.</p>
<p><a href="how-it-heals/">How the healing works, and when it doesn’t</a></p>
</div></div></section>
<section class="film"><div class="wrap">
<h2>See it in 36 seconds</h2>
<video controls preload="none" playsinline poster="a/poster.webp" width="1920" height="1080"><source src="a/film.mp4" type="video/mp4"></video>
</div></section>
<section style="border:0"><div class="wrap"><div class="two">
<h2>It does the everyday things too</h2>
<div class="copy"><ul>
<li>Opens RAR, 7z, ZIP, TAR, ISO, CAB, DEB and split archives, with or without a password.</li>
<li>Opens a file inside an archive without extracting it first.</li>
<li>Adds itself to the Windows right-click menu if you want it there, and comes off again with one button.</li>
<li>Makes ZIPs and .rawr files with AES-256 passwords. A .rawr hides the file names too.</li>
<li>Extracts into a new folder every time, so it never overwrites anything.</li>
<li>Has <a href="{G}/blob/main/mcp/README.md">a version for AI apps</a>, so you can ask yours which archive has your CV in it.</li>
</ul></div></div>
<div class="shots"><img src="a/dark.webp" width="1200" height="840" loading="lazy" alt="BloodRawr with a ZIP of holiday photos open and two photos picked"><div><img src="a/lock.webp" width="1200" height="840" loading="lazy" alt="BloodRawr asking for a password, with two bored eyes"><img src="a/popup.webp" width="1200" height="840" loading="lazy" alt="A joke nag screen: day 11,579 of your 40-day free trial"></div></div>
</div></section>
<section><div class="wrap two">
<div class="copy"><h2>Smaller and quicker than RAR</h2><p>In both of these tests, with the repair data included.</p><p class="note">If size is all you care about, 7-Zip on its normal setting still wins. Yours will differ, so <a href="{G}/tree/main/bench">race them on your own files</a>.</p></div>
<div class="races">{race('A 400 MB folder of 5,600 files, on 2 cores',[('.rawr, with 5% for repairs','23 s','143 MB'),('RAR, with 5% for repairs','41 s','161 MB'),('RAR, without','37 s','153 MB'),('7z, fast, can’t be repaired','31 s','140 MB'),('7z, normal, can’t be repaired','90 s','127 MB')])}
{race('Git for Windows, 459 MB and 9,547 files, on 4 cores',[('.rawr, with 5% for repairs','18 s','122 MB'),('RAR, with 5% for repairs','19 s','160 MB'),('7z, fast, can’t be repaired','16 s','119 MB'),('7z, normal, can’t be repaired','68 s','96 MB')])}</div>
</div></section>
<section><div class="wrap two">
<h2>Next to WinRAR</h2>
<table><thead><tr><td></td><th scope="col">BloodRawr</th><th scope="col">WinRAR</th></tr></thead><tbody>{''.join(f'<tr><th scope="row">{a}</th><td class="us">{b}</td><td>{c}</td></tr>' for a,b,c in vs)}</tbody></table>
</div></section>
<section><div class="wrap two">
<h2>Questions</h2>
<div class="ask copy">{''.join(f'<div><h3>{q}</h3><p>{a}</p></div>' for q,a in QA)}</div>
</div></section>
</main>
'''+end().replace('</body>','<script src="a/bite.js"></script>\n</body>'))

AT='How an archive can repair itself'
AD='What happens inside a .rawr file when part of it breaks: checksums, Reed-Solomon repair data, how much damage it survives, and when it can’t be saved.'
ald={"@context":"https://schema.org","@type":"Article","headline":AT,"description":AD,"datePublished":"2027-01-02","author":{"@type":"Person","name":"EL","url":"https://x.com/El_Stradamus"},"image":U+"a/card.png","mainEntityOfPage":U+"how-it-heals/"}
body=open('article.txt').read()
open('how-it-heals/index.html','w').write(head(AT+' | BloodRawr',AD,'how-it-heals/',ald)+f'<body>\n<header class="face">{top("../")}</header>\n<main class="wrap"><article>{body}</article></main>\n'+end('../'))
open('sitemap.xml','w').write(f'<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9"><url><loc>{U}</loc><lastmod>2027-01-02</lastmod></url><url><loc>{U}how-it-heals/</loc><lastmod>2027-01-02</lastmod></url></urlset>\n')
open('.nojekyll','w').write('')
