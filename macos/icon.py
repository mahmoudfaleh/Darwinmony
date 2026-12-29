import sys, pathlib,  subprocess
w = pathlib.Path(sys.argv[1])
folder = w/'Darwinmony.iconset'
folder.mkdir(exist_ok=True)
for size in [16,32,128,256,512]:
    for scale in [1,2]:
        dest=folder/('icon_%dx%d%s.png'%(size,size,'@2x' if scale==2 else ''))
        subprocess.run(['sips','-s','format','png','-Z',str(size*scale),'Darwinmony.svg','--out',dest],check=True,stdout=subprocess.DEVNULL)
subprocess.run(['iconutil','-c','icns',folder],check=True)
