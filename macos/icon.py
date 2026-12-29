import sys, pathlib, re, subprocess
w = pathlib.Path(sys.argv[1])
folder = w/'Droidmony.iconset'
folder.mkdir(exist_ok=True)
paths = re.findall('android:pathData="([^"]+)"',pathlib.Path('../app/src/main/res/drawable/front.xml').read_text())
svg = '<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024" viewBox="0 0 108 108"><rect x="4" y="4" width="100" height="100" rx="23" fill="#d3e3fd"/><g fill="#0b57d0" fill-rule="evenodd" transform="translate(-16 -9) scale(1.3)">'+''.join('<path d="'+p+'"/>' for p in paths)+'</g></svg>'
(w/'mark.svg').write_text(svg)
for size in [16,32,128,256,512]:
    for scale in [1,2]:
        dest=folder/('icon_%dx%d%s.png'%(size,size,'@2x' if scale==2 else ''))
        subprocess.run(['sips','-s','format','png','-Z',str(size*scale),w/'mark.svg','--out',dest],check=True,stdout=subprocess.DEVNULL)
subprocess.run(['iconutil','-c','icns',folder],check=True)
