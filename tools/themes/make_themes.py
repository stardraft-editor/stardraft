# Draws the themes' pictures (General, Terran, Protoss, Zerg) and writes each as a skin folder: atlas.png and skin.txt
# (apps/kit_sdl/skin.h). All of the art is computed here from height fields, noise and light; no game file is read.
# usage: make_themes.py [out folder [theme ...]]   (default: all themes, in skins beside this script; needs numpy and Pillow)
#   <theme>-full: the ornate frames; <theme>-plated: the same skin with quiet frames
import sys, os, functools, numpy as np
from PIL import Image
SS=4; D=2                       # working px and output px for each logical px
def C(*c): return np.array(c,float)
def sm(a,b,x): t=np.clip((x-a)/(b-a),0,1); return t*t*(3-2*t)
def bump(x,c,w): return np.exp(-((x-c)/w)**2)
def dome(d,r): return np.sqrt(np.clip(1-(d/r)**2,0,1))
def blur(a,s):                  # periodic, s in logical px
    s*=SS; fx=np.fft.rfftfreq(a.shape[1]); fy=np.fft.fftfreq(a.shape[0]); g=np.exp(-2*(np.pi*s)**2*(fx[None]**2+fy[:,None]**2))
    return np.fft.irfft2(np.fft.rfft2(a)*g,a.shape)
@functools.lru_cache(None)
def noise(P,beta,seed,ax=1.,ay=1.,lo=0):
    n=P*SS; r=np.random.default_rng(seed); f=np.fft.fftfreq(n)*n; k=np.hypot(f[None]*ax,f[:,None]*ay); k[0,0]=1e9
    a=k**(-beta/2); a[k<lo]=0; v=np.fft.ifft2(np.fft.fft2(r.standard_normal((n,n)))*a).real; return v/v.std()
def grid(w,h): y,x=np.mgrid[0:h*SS,0:w*SS]; return (x+.5)/SS,(y+.5)/SS
def rbox(x,y,l,t,r,b,rad):
    qx=np.abs(x-(l+r)/2)-(r-l)/2+rad; qy=np.abs(y-(t+b)/2)-(b-t)/2+rad
    return -(np.hypot(np.maximum(qx,0),np.maximum(qy,0))+np.minimum(np.maximum(qx,qy),0)-rad)
def cbox(x,y,l,t,r,b,ch): dx=np.minimum(x-l,r-x); dy=np.minimum(y-t,b-y); return np.minimum(np.minimum(dx,dy),(dx+dy-ch)/1.4142)
def mix(a,b,t): t=np.asarray(t)[...,None]; return a*(1-t)+b*t
def shade(h,alb,metal=1.,spec=.5,p=26,ao=.55,k=1.,sc=C(255,255,255),wrap=False):
    if wrap: gy=(np.roll(h,-1,0)-np.roll(h,1,0))*SS/2; gx=(np.roll(h,-1,1)-np.roll(h,1,1))*SS/2
    else: gy,gx=np.gradient(h); gy=gy*SS; gx=gx*SS
    gx=gx*k; gy=gy*k; q=1/np.sqrt(gx*gx+gy*gy+1); nx,ny,nz=-gx*q,-gy*q,q
    L=C(-.42,-.72,.62); L/=np.linalg.norm(L); H=L+C(0,0,1); H/=np.linalg.norm(H)
    d=np.clip(nx*L[0]+ny*L[1]+nz*L[2],0,1); s=np.clip(nx*H[0]+ny*H[1]+nz*H[2],0,1)**p; s0=H[2]**p
    ry=2*nz*ny+.35*nx; env=.50+.85*sm(0,-.95,ry)-.34*bump(ry,.38,.26)+.22*sm(.6,1,ry)
    m=np.asarray(metal)*1.; lum=(1-m)*(.36+1.0*d)+m*(.22+.42*d+.95*env)*.92
    occ=sum(np.clip((blur(h,s_)-h)/s_,0,1) for s_ in (.9,2.6)); lum=lum*np.exp(-occ*ao*1.7)
    return np.clip(alb*lum[...,None]+sc*(np.asarray(spec)*np.clip(s-s0*.7,0,1))[...,None],0,255)
def out(rgb,a):
    a=np.broadcast_to(np.clip(a,0,1),rgb.shape[:2]); q=SS//D; pre=np.dstack([rgb*a[...,None],a*255]); h,w=a.shape
    pre=pre.reshape(h//q,q,w//q,q,4).mean((1,3)); al=pre[...,3:]/255
    return np.dstack([np.where(al>1/512,pre[...,:3]/np.maximum(al,1/512),0),pre[...,3]]).clip(0,255).round().astype(np.uint8)
def per(tex,x,y,l=0,t=0): n=tex.shape[0]; return tex[((y-t)*SS).astype(int)%n,((x-l)*SS).astype(int)%n]
def glow(c,m,col,s,amt): g=np.clip(blur(m,s),0,1)*amt; return np.clip(c+col*g[...,None],0,255)
def level(t,c): return np.clip(t*(np.array(c,float).reshape(1,1,3)/np.maximum(t.mean((0,1)),1)),0,255)   # a texture's mean color is its token
class Race: pass
TP=256
BL,BP=72,192

COMMON=dict(symbol=(252,216,56),text=(236,238,242),faint=(112,114,126),readOnly=(20,21,26),readOnlyLine=(52,54,64),accent=(255,236,72),accentBright=(255,246,150),
 onText=(255,250,190),chip=(20,26,58),chipLine=(58,74,150),chipDim=(28,30,36),bad=(255,140,128))
def tone(c,shadow,light,lo=70,hi=170):       # the shades lean to one color, the lights to another
    v=c.mean(-1); t=sm(lo,hi,v)[...,None]; s=c*(shadow/shadow.mean()); l=c*(light/light.mean()); return np.clip(s*(1-t)+l*t,0,255)
def speck(c,seed,amt,x,y):                   # the consoles' colored grain
    n=np.stack([per(noise(96,.5,seed+i),x,y) for i in range(3)],-1); return np.clip(c*(1+amt*.55*n)+amt*9*n,0,255)
def surface(c,amt):                          # what text stands on: flat, with a fine even grain
    x,y=grid(TP,TP); return level(np.broadcast_to(C(*c),(*x.shape,3))*(1+amt*per(noise(128,.3,34),x,y))[...,None],c)
def arms(TV,TH):                             # the frame's four sides unrolled: along, depth, which
    w=2*BL+BP; x,y=grid(w,w); dx=np.minimum(x,w-x); dy=np.minimum(y,w-y); hor=dy*TH<dx*TV
    e=np.where(hor,dy,dx); a=np.where(hor,dx,dy); al=np.where(hor,x,y); ph=(al-BL)%BP; return w,x,y,dx,dy,hor,e,a,al,ph,a>=BL
def hazard(u,v,lo,hi,seed=1):                # worn stripes, yellow over navy
    s=((u+v*1.3)%11)<5.6; n=per(noise(96,1.2,seed),u,v); y=mix(np.broadcast_to(C(132,112,44),(*u.shape,3)),C(176,158,88),sm(-.2,1.6,n)); b=mix(np.broadcast_to(C(16,18,40),(*u.shape,3)),C(44,46,92),sm(-.5,1.5,-n))
    return np.where(s[...,None],y,b)*(.50+.62*sm(lo,hi,v))[...,None]
def edge(c,o,w0=.9): return mix(c,C(3,3,5),sm(w0,.1,o)*.92)

# --- gunmetal: the general theme's metal, which Terran builds on -------------------------------------------------------
STEEL=C(60,60,60); EDGE=C(206,206,210); WIRE=C(158,20,16)
def contour(w,TV,TH,top,side,bend):
    """The frame's inner outline in steps, as lengths and thicknesses (`top`, `side`: from the corner to the end of the
    part that repeats) with a slanted inner corner. d: how deep a point is in the metal."""
    x,y=grid(w,w); dx=np.minimum(x,w-x); dy=np.minimum(y,w-y); d=(bend-dx-dy)/1.4142
    for al,a,e,pts in((x,dx,dy,top),(y,dy,dx,side)):
        u=np.where(a<BL,a,BL+(al-BL)%BP); X,Y=np.array(pts,float).T; T=np.interp(u,X,Y); sl=np.interp(u+.2,X,Y)-np.interp(u-.2,X,Y)
        d=np.maximum(d,(T-e)/np.sqrt(1+(sl/.4)**2))
    return d
def gunmetal(hh,alb,x,y,en):
    c=shade(hh,alb,metal=.30,spec=.22,p=30,ao=.55,sc=C(225,225,230)); return speck(np.clip(tone(c,C(50,50,51),C(150,149,147)),0,255),36,.05,x,y)
def lip(c,d,x,y,k=1.):          # the worn bright edge along the outline, a dark line and a second, faint line behind it
    N=per(noise(192,3.2,66,lo=2),x,y); c=mix(c,C(5,5,7),sm(1.5,1.9,d)*sm(3.0,2.5,d)*.75); c=mix(c,EDGE*.62,bump(d,4.5,.32)*.42*k)
    return mix(c,EDGE,sm(.35,.65,d)*sm(1.65,1.35,d)*np.clip(.70+.24*N,.38,1.)*k)
def gunFrame(en,base,w,h_,T,orn,cut,quiet,bolts):    # a flat bar, a dark cut and a light line inside
    x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); o=cbox(x,y,0,0,w,h_,cut); N=per(en,x,y); b=-cbox(x,y,T,T,w-T,h_-T,max(1.,cut if orn else cut*.45))
    c=speck(np.broadcast_to(base*(.62 if quiet else .74),(*x.shape,3))*(1+.06*N)[...,None],36,.03,x,y)
    if bolts: d=np.hypot(dx-6.5,dy-6.5); c=mix(c,C(8,8,10),hard(0,2.6-d)); c=mix(c,base*1.5,hard(0,1.7-d))
    c=mix(c,C(6,6,8),hard(0,2-b)); c=mix(c,EDGE*(.5 if quiet else .86),hard(0,1-b)); c=mix(c,C(4,4,5),hard(0,1-o)); return c,hard(0,o)*hard(0,b)

def general():
    R=Race()
    R.tok=dict(COMMON,bg=(14,14,15),panel=(23,23,25),ctl=(45,45,48),ctlHot=(66,66,70),ctlDown=(7,7,9),field=(4,4,6),dim=(174,174,178),faint=(116,116,121),border=(62,62,66),borderHot=(176,174,176),borderStrong=(130,130,134),
     accentLine=(160,34,28),accentFill=(116,20,16),sel=(42,8,8),selHot=(62,14,12),thumb=(98,98,102),thumbHot=(148,148,152),rowLine=(37,37,40),gripDot=(128,128,132),rowHot=(46,40,41),hot=(45,45,48),rail=(18,18,20),
     readOnly=(16,16,18),readOnlyLine=(50,50,54),chip=(31,33,38),chipLine=(98,102,114),chipDim=(27,27,30))
    R.panel=surface(R.tok['panel'],.03); R.rail=surface(R.tok['rail'],.03); R.menu=R.rail; R.bg=surface(R.tok['bg'],.03); R.ground=surface((5,5,6),.03)
    en=noise(96,1.6,64,ax=.4); TV,TH=20,15
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); N=per(en,x,y)
        top=((0,14),(40,14),(44,10),(78,10),(84,16.5),(128,16.5),(133,11.5),(176,11.5),(178,10),(264,10)); side=((0,12),(44,12),(48,8),(92,8),(96,12),(120,12),(125,7),(172,7),(177,10.5),(214,10.5),(217,8),(264,8))
        d=contour(w,TV,TH,top,side,40); o=cbox(x,y,0,0,w,w,14); t=np.minimum(o,d); hh=sm(0,2.4,o)*1.8+sm(0,2.2,d)*1.5; alb=np.broadcast_to(STEEL,(*x.shape,3))*(1+.08*N)[...,None]
        # a plate set into each thick part, and long shallow cuts along the thin ones
        q=np.minimum(np.minimum(ph-14-(e-4)*.6,52-ph-(e-4)*.6),np.minimum(e-3.2,11.4-e)); q=np.where(hor&mid,q,-9); qs=np.minimum(np.minimum(ph-25,47-ph),np.minimum(e-2.8,7.4-e)); q=np.maximum(q,np.where(~hor&mid,qs,-9))
        hh=hh-1.*sm(-.4,.4,q)+.7*sm(.9,1.6,q); alb=mix(alb,STEEL*.72,sm(.6,1.4,q))
        cutl=np.where(mid,np.minimum(np.minimum(ph-72,150-ph),.55-np.abs(e-4.4)),-9); hh=hh-1.1*sm(-.3,.3,cutl)
        joint=np.where(mid,np.maximum(bump(ph,62,.4),bump(ph,158,.4)),bump(a,60,.4)); hh=hh-.8*joint
        c=lip(gunmetal(hh,alb,x,y,en),d,x,y); c=mix(c,EDGE*.5,bump(q,.2,.3)*.5); c=edge(c,t); m=sm(0,.5,o)*sm(0,.45,d)
        # the thin red wire that follows the outline in the dark
        on=np.where(hor,np.where(mid,(ph<8)|(ph>66),a>52),np.where(mid,(ph<18)|((ph>58)&(ph<98)),a>58)); wire=bump(d,-2.2,.42)*on*(np.where(hor,TV,TH)-e>.8)
        c=np.where((d<-.6)[...,None],WIRE,c); return c,np.maximum(m,np.clip(wire*1.1,0,1)*.95)
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):
        w=196; x,y=grid(w,TV); y=y if side=='t' else TV-y; cx=np.abs(x-w/2); N=per(en,x,y); T=np.interp(cx,(0,46,51,72,80,98),(19,19,14.5,14.5,8,8)); sl=np.interp(cx+.2,(0,46,51,72,80,98),(19,19,14.5,14.5,8,8))-np.interp(cx-.2,(0,46,51,72,80,98),(19,19,14.5,14.5,8,8))
        d=np.minimum((T-y)/np.sqrt(1+(sl/.4)**2),97-cx-.0*y); t=np.minimum(d,y); q=np.minimum(np.minimum(40-cx-(9-y)*.5,y-3.6),13.6-y); hh=sm(0,2.4,y)*1.8+sm(0,2.2,d)*1.5-1.8*sm(-.3,.5,q)
        c=gunmetal(hh,np.broadcast_to(STEEL*1.04,(*x.shape,3))*(1+.08*N)[...,None],x,y,en); c=lip(c,d,x,y); c=mix(c,C(4,4,6),sm(.3,.9,q)); c=mix(c,WIRE*1.1,bump(q,1.7,.42)); lm=np.zeros_like(x)
        for k in(-14,0,14): m=sm(4.6,4.,np.abs(x-w/2-k))*sm(1.1,.6,np.abs(y-8.6)); c=mix(c,C(238,214,60),m*.92); lm=np.maximum(lm,m)
        return edge(glow(c,lm,C(238,200,40),1.4,.35),t),sm(0,.5,y)*sm(0,.45,d)*sm(98,97.4,cx)
    R.crest=crest; R.frame=lambda w,h,T,orn,cut,quiet=False: gunFrame(en,STEEL,w,h,T,orn,cut,quiet,False)
    R.shape=lambda x,y,w,h_,r: cbox(x,y,0,0,w,h_,r)
    R.face=dict(line=C(142,142,147),sel=C(214,48,38)); R.led=C(238,214,60); R.steel=C(122,122,127); R.r=3
    R.metal=lambda hh,x,y: gunmetal(hh,np.broadcast_to(STEEL,(*x.shape,3))*(1+.08*per(en,x,y))[...,None],x,y,en); R.rim=EDGE; R.rod=lambda hh,x,y: R.metal(hh,x,y)*1.25
    return R

def terran():
    R=Race(); slate=C(74,76,81); lit=C(190,190,194); red=C(214,52,38)
    R.tok=dict(COMMON,symbol=(230,204,104),accent=(238,216,116),accentBright=(246,230,156),bg=(18,19,22),panel=(27,28,32),ctl=(50,52,58),ctlHot=(70,73,81),ctlDown=(11,13,22),field=(8,9,13),dim=(172,175,184),border=(66,69,79),borderHot=(136,146,180),borderStrong=(138,142,158),
     accentLine=(92,106,160),accentFill=(48,58,104),sel=(27,32,52),selHot=(35,42,68),thumb=(102,105,116),thumbHot=(148,152,168),rowLine=(41,43,49),gripDot=(126,129,140),rowHot=(37,40,50),hot=(50,52,58),rail=(20,21,24),
     chip=(30,34,50),chipLine=(80,90,130))
    R.panel=surface(R.tok['panel'],.03); R.rail=surface(R.tok['rail'],.03); R.menu=R.rail; R.bg=surface(R.tok['bg'],.03); R.ground=surface((9,10,12),.03)
    en=noise(96,1.4,35,ax=.2)
    def metal(hh,alb,x,y,ao=.6,spec=.32): return speck(tone(shade(hh,alb,metal=.38,spec=spec,p=34,ao=ao,sc=C(225,222,235)),C(56,57,61),C(150,149,148)),36,.06,x,y)
    def lamp(c,d,r): m=sm(r+.3,r-.3,d); c=mix(c,red,m); c=mix(c,C(240,176,156),sm(r*.6,0,d)*.7); return c,m
    def stripes(u,v): c=hazard(u,v,2,14); g=c.mean(-1)[...,None]; return (g+(c-g)*.62)*.82         # worn and dusty
    TV,TH=22,16
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); T=np.where(hor,TV,TH); e2=contour(w,TV,TH,((0,22),(68,22),(72,17.6),(176,17.6),(181,21.4),(226,21.4),(231,17.6),(264,17.6)),((0,16),(66,16),(70,13.4),(150,13.4),(154,16),(216,16),(220,13.4),(264,13.4)),30); N=per(en,x,y); alb=np.broadcast_to(slate,(*x.shape,3))*(1+.07*N)[...,None]
        hh=np.full_like(x,2.); o=cbox(x,y,0,0,w,w,12)
        # between the corners: plain plates. One long panel set into each thick part, a shallow cut along the thin ones
        q=np.minimum(np.minimum(ph-8-(e-4)*.6,58-ph-(e-4)*.6),np.minimum(e-4.,15.-e)); q=np.where(hor&mid,q,-9); hh=hh-1.1*sm(-.4,.4,q)+.8*sm(.9,1.6,q); alb=mix(alb,slate*.78,sm(.6,1.4,q))
        cutl=np.where(mid,np.where(hor,np.minimum(np.minimum(ph-80,166-ph),.55-np.abs(e-5.4)),np.minimum(np.minimum(ph-16,176-ph),.55-np.abs(e-6.6))),-9); hh=hh-1.1*sm(-.3,.3,cutl)
        hh=hh-.8*np.where(hor&mid,np.maximum(bump(ph,70,.4),bump(ph,178,.4)),0)
        # the corners: a chamfered block with two striped panels
        ca=sm(0,1.,66-a-np.maximum(8-e,0)*.8*hor)*~mid; hh=np.where(~mid,np.where(ca>0,sm(0,2.2,np.minimum(np.minimum(o,66-a),e2))*3.4,hh),hh); alb=mix(alb,slate*1.02,(~mid)*ca)
        pan=np.where(hor,np.minimum(np.minimum(a-24-(e-4)*.5,60-a-(e-4)*.5),np.minimum(e-4.4,14.6-e)),-9)*np.where(~mid,1,-1.); pan=np.where(mid|~hor,-1,pan); hh=hh-2.2*sm(-.3,.6,pan)
        for bx,by in((9,9),): d=np.hypot(dx-bx,dy-by); hh=hh+1.5*dome(d,2.6)-1.*bump(d,3.3,.55)
        c=metal(hh,alb,x,y)
        c=mix(c,stripes(al,np.where(y<w/2,e,TV-e)),sm(.6,1.2,pan))
        c=lip(c,e2,x,y)
        c=mix(c,lit,bump(pan,.35,.35)*(np.where(hor,e,e)>9)*.6)
        t=np.minimum(o,e2); return edge(c,t),sm(0,.5,o)*sm(0,.4,e2)
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):
        w=212; x,y=grid(w,TV); y=y if side=='t' else TV-y; cx=np.abs(x-w/2); ed=np.minimum(np.minimum(y,TV-y),(w/2-1-cx-(TV-y)*.8)/1.28); N=per(en,x,y); hh=sm(0,2.2,ed)*3.4
        q=np.minimum(28-cx-(14.6-y)*.7+4,np.minimum(y-2.6,15.6-y)); hh=hh+sm(0,.9,q)*1.6-sm(1.6,2.4,q)*3.4; alb=np.broadcast_to(slate*1.06,(*x.shape,3))*(1+.07*N)[...,None]; alb=mix(alb,C(128,128,132),sm(0,.4,q)*sm(2.2,1.7,q)); alb=mix(alb,C(10,11,15),sm(1.8,2.3,q))
        c=metal(hh,alb,x,y); lm=np.zeros_like(x)
        for k in(-12,0,12): c,m=lamp(c,np.hypot(x-w/2-k,y-9.4),2.2); lm=np.maximum(lm,m)
        c=glow(c,lm,red,1.6,.3); return edge(c,ed),sm(0,.5,ed)
    R.crest=crest
    R.frame=lambda w,h,T,orn,cut,quiet=False: gunFrame(en,slate,w,h,T,orn,cut,quiet,bool(orn))
    R.shape=lambda x,y,w,h_,r: cbox(x,y,0,0,w,h_,r)
    R.face=dict(line=C(144,146,156),sel=C(150,166,214)); R.led=C(230,204,104); R.steel=C(114,117,130); R.r=3
    R.metal=lambda hh,x,y: metal(hh,np.broadcast_to(slate,(*x.shape,3))*(1+.07*per(en,x,y))[...,None],x,y); R.rim=lit; R.rod=lambda hh,x,y: R.metal(hh,x,y)*1.15
    return R

def protoss():
    R=Race(); gold=C(164,140,70); goldL=C(216,200,156); goldD=C(100,80,36); blue=C(50,84,118); cyan=C(52,146,168); cyanL=C(92,208,220)
    R.tok=dict(COMMON,symbol=(230,204,104),accent=(238,216,116),accentBright=(246,230,156),bg=(9,10,12),panel=(16,18,22),ctl=(24,29,36),ctlHot=(34,52,68),ctlDown=(4,7,11),field=(4,5,8),dim=(168,180,190),border=(38,68,86),borderHot=(80,172,190),borderStrong=(56,120,144),
     accentLine=(56,132,160),accentFill=(30,84,118),sel=(16,48,74),selHot=(22,66,98),thumb=(60,94,124),thumbHot=(92,146,176),rowLine=(26,38,48),gripDot=(94,142,168),rowHot=(20,38,52),hot=(24,29,36),rail=(12,13,16),readOnly=(13,15,19),readOnlyLine=(36,54,68),chip=(16,38,54),chipLine=(46,100,126))
    R.panel=surface(R.tok['panel'],.02); R.rail=surface(R.tok['rail'],.02); R.menu=R.rail; R.bg=surface(R.tok['bg'],.02); R.ground=surface((4,5,8),.02)
    en=noise(96,2.,45,lo=1); sheen=noise(192,3.4,46,ay=.5,lo=1); TV,TH=22,17
    def lacquer(hh,x,y,u):                       # smooth yellow plates: wide soft lights along the plate (u), a few dark pits
        g=np.clip(.42+.20*per(sheen,x,y)+.20*np.sin(u*2*np.pi/96+.6),0,1); alb=mix(np.broadcast_to(gold*.86,(*x.shape,3)),goldL*.94,sm(.5,1.1,g)); alb=mix(alb,goldD*1.15,sm(.32,0.,g)*.75)
        n=192; r=np.random.default_rng(49); pit=np.zeros_like(x)
        for px,py,pr in zip(r.random(26)*n,r.random(26)*n,.5+r.random(26)*.7):
            d=np.hypot((x-px+n/2)%n-n/2,(y-py+n/2)%n-n/2); pit=np.maximum(pit,sm(pr*2.4,pr*.2,d))
        c=shade(hh,mix(alb,goldD*.6,pit*.6),metal=.12,spec=.30,p=18,ao=.35,sc=C(255,246,214)); return speck(c,47,.018,x,y)
    def trim(c,d,k=1.):                          # what follows a plate's edge: a dark line, the blue bevel, the cyan line; d: from the plate outward
        c=np.where((d>0)[...,None],mix(np.broadcast_to(blue*1.12,c.shape),blue*.78,sm(.6,3.2,d)),c); c=mix(c,cyan,sm(3.,3.2,d)*sm(4.3,4.1,d)*k); return mix(c,C(6,10,14),bump(d,.1,.42)*.9)
    def capsule(c,a,q,k=1.):                     # a small blue slot in a cyan outline
        c=mix(c,blue*.9,sm(-.1,.2,q)); c=mix(c,cyan,bump(q,.55,.42)*k); return c,np.maximum(a,sm(-.1,.3,q))
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); o=rbox(x,y,.2,.2,w-.2,w-.2,13); gt,gs=12.,9.
        ins=rbox(x,y,gs,gt,w-gs,w-gt,9); d=ins                        # the plate's inner edge, with round corners
        plate=d<=0; hh=sm(0,2.2,o)*1.7+sm(0,1.8,-d)*1.3; u=np.where(hor,x,y); T=np.where(hor,gt,gs)
        # seams: a plate laid over the next one, its edge in a step; an end cap at the corners
        sd=np.full_like(x,9.)
        def line(m,v):
            nonlocal sd
            sd=np.where(m&(np.abs(v)<np.abs(sd)),v,sd)
        lo=np.where((ph>34)&(ph<150),T*.62,T*.30); line(mid,e-lo)
        for p0 in(34,150): line(mid&(e>T*.30-.4)&(e<T*.62+.4),ph-p0)
        line(~mid&(a>40),e-T*.30); line(~mid&(e>T*.30-.4),a-40)
        hh=hh-1.5*bump(sd,0,.7)+.5*sm(.2,1.4,np.abs(sd)); c=lacquer(hh,x,y,u); c=mix(c,C(8,8,4),sm(.75,.35,np.abs(sd))); c=mix(c,C(250,250,206),bump(sd,1.15,.4)*.42*plate); c=edge(c,o)
        c=trim(c,d); a_=np.where(plate,1.,sm(4.6,4.2,d))
        # capsules on the inner line, in pairs
        ee=e-T-5.5; q=np.full_like(x,-9.)
        for p0,p1 in((58,86),(92,120)): q=np.maximum(q,np.minimum(1.5-np.abs(ee),np.minimum(ph-p0,p1-ph))*mid-9*(~mid))
        c,a_=capsule(c,a_,q); return c,np.minimum(a_,sm(0,.5,o))
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):                             # a yellow handle around a black window with three stones
        w=128; x,y=grid(w,TV); y=y if side=='t' else TV-y; o=rbox(x,y,.3,-9,w-.3,TV-.4,7); win=rbox(x,y,20,5,w-20,TV-5.2,3.4); hh=sm(0,2.4,o)*1.9+sm(0,1.6,-win)*1.
        hh=hh-1.3*bump(np.abs(x-w/2)-54,0,.6); c=lacquer(hh,x,y,x); c=mix(c,C(8,8,4),bump(np.abs(x-w/2)-54,0,.45)*.9); c=edge(c,o,1.1); c=mix(c,C(10,12,8),bump(win,-.3,.5)*.8)
        c=np.where((win>0)[...,None],C(2,4,8),c); c=mix(c,blue,sm(0,.2,win)*sm(1.5,1.3,win)); c=mix(c,cyan,sm(1.3,1.5,win)*sm(2.3,2.1,win)); lm=np.zeros_like(x)
        for k in(-15,0,15): g=rbox(x,y,w/2+k-4.4,8.3,w/2+k+4.4,TV-8.5,1.4); c=mix(c,C(52,140,216),sm(0,.3,g)); c=mix(c,cyanL,sm(0,.3,g)*sm(1.3,1.,g)); lm=np.maximum(lm,sm(0,.4,g))
        return glow(c,lm,C(20,140,200),1.3,.30),sm(0,.5,o)
    R.crest=crest
    def frame(w,h_,T,orn,cut,quiet=False):
        x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); o=rbox(x,y,.2,.2,w-.2,h_-.2,cut); ins=rbox(x,y,T,T,w-T,h_-T,max(1.5,cut-T*.5)); t=np.minimum(o,-ins)
        b=-ins; c=np.broadcast_to(C(4,8,14),(*x.shape,3))*1.; k=.62 if quiet else 1.
        if T<3.5: c=mix(c,blue*(.6+.4*k),hard(1,o)); c=mix(c,cyan*k,hard(0,1-b))
        else:
            m=np.maximum(dx,dy); c=lacquer(np.zeros_like(x),x,y,np.where(dy<dx,x,y))*1.02; c=mix(c,goldL,hard(1,o)*hard(0,2-o)*.55); c=mix(c,C(8,8,4),hard(0,1-o))
            if orn: c=mix(c,C(8,8,4),hard(0,.5-np.abs(m-21.5))*.9)
            c=mix(c,blue,hard(0,2-b)); c=mix(c,cyan,hard(0,1-b))
        return c,hard(0,o)*hard(0,b)
    R.frame=frame
    R.shape=lambda x,y,w,h_,r: rbox(x,y,0,0,w,h_,r)
    R.face=dict(line=C(58,102,132),sel=C(88,196,212)); R.led=C(92,196,212); R.steel=C(52,108,136); R.r=3
    R.metal=lambda hh,x,y: speck(shade(hh,np.broadcast_to(C(38,48,60),(*x.shape,3))*1.,metal=.2,spec=.3,p=20,ao=.5,sc=C(190,220,240)),47,.018,x,y); R.rim=gold; R.rod=lambda hh,x,y: lacquer(hh,x,y,y)*.92
    def over(c,x,y):                             # two slots in the long panel
        for p0,p1 in((40,72),(80,112)): c,_=capsule(c,np.ones_like(x),np.minimum(1.5-np.abs(y-15),np.minimum(x-p0,p1-x)),.4)
        return c
    R.over=over
    return R

def zerg():
    R=Race(); hi=C(198,150,120); midc=C(100,57,41); lo=C(28,13,10); iron=C(56,55,56)
    R.tok=dict(COMMON,symbol=(230,204,104),accent=(238,216,116),accentBright=(246,230,156),bg=(14,13,13),panel=(24,22,22),ctl=(47,44,44),ctlHot=(70,62,60),ctlDown=(9,7,7),field=(6,5,6),text=(240,237,234),dim=(184,177,173),border=(68,62,60),borderHot=(180,140,122),borderStrong=(136,122,116),
     accentLine=(156,96,74),accentFill=(98,50,38),sel=(50,27,22),selHot=(68,37,30),thumb=(116,92,82),thumbHot=(164,128,112),rowLine=(41,37,36),gripDot=(140,120,112),rowHot=(48,37,34),hot=(47,44,44),rail=(18,16,16),readOnly=(18,16,16),readOnlyLine=(54,49,47),chip=(46,31,27),chipLine=(114,80,68),chipDim=(32,28,27),faint=(122,114,110))
    R.panel=surface(R.tok['panel'],.03); R.rail=surface(R.tok['rail'],.03); R.menu=R.rail; R.bg=surface(R.tok['bg'],.03); R.ground=surface((7,6,6),.03)
    en=noise(192,2.6,55,lo=1); eg=noise(96,1.6,56,lo=3); eb=noise(192,3.,57,lo=9); TV,TH=25,19
    def wet(hh,alb,x,y,spec=.55): return shade(hh,alb,metal=.05,spec=spec,p=40,ao=.7,sc=C(255,224,206))
    def flesh(t,x,y):                            # brown to rose with the light, dark red patches
        G=per(eg,x,y); a=mix(np.broadcast_to(lo,(*x.shape,3)),midc,sm(.05,.55,t)); a=mix(a,hi,sm(.55,1.05,t)); a=a*(.88+.05*G)[...,None]; a=mix(a,C(88,24,16),sm(.3,1.5,per(eb,x,y))*.4); return mix(a,lo*.7,sm(1.3,2.4,G)*.35)
    class Skin_:                                 # what grows over the rail: heights, colors and what is covered
        def __init__(S,x,y): S.x,S.y=x,y; S.h=np.zeros_like(x); S.a=np.zeros((*x.shape,3)); S.m=np.zeros(x.shape,bool); S.hole=np.zeros_like(x)
        def strand(S,u,v,c0,rad,rib=0.,lift=0.,lean=1.6,where=True,pitch=3.):   # along u at v=c0(u), as thick as rad(u); rib(u): 0 smooth, 1 ribbed
            f=lambda g,t: g(t) if callable(g) else np.full_like(t,float(g))
            c=f(c0,u); sl=(f(c0,u+.5)-f(c0,u-.5)); rr=np.maximum(f(rad,u),.05); d=(v-c)/np.sqrt(1+sl*sl)/rr; H=np.sqrt(np.clip(1-d*d,0,1)); k=f(rib,u)
            w=.5+.5*np.cos((u+lean*d+sl*(v-c)*.5)*2*np.pi/pitch); w=w**.7; h=H*rr*.80+lift-k*(1-w)*1.15*sm(.0,.5,H); t=.06+.62*H-.26*d+k*(.34*w-.30)
            m=(np.abs(d)<1)&(h>S.h)&where; S.h=np.where(m,h,S.h); S.a=np.where(m[...,None],flesh(t,S.x,S.y),S.a); S.m|=m
        def pore(S,d,r): S.h=S.h+.9*bump(d,r+.8,.7)*S.m-2.6*sm(r+.3,r-.6,d)*S.m; S.hole=np.maximum(S.hole,sm(r+.3,r-.4,d)*S.m)
        def color(S,spec=.55):
            c=wet(S.h+S.m*.22*per(eb,S.x,S.y),S.a,S.x,S.y,spec); return speck(mix(c,C(6,4,4),S.hole*.96),58,.018,S.x,S.y)
    def bezel():                                 # dark metal with thin light lines; one ribbed strand on its top and bottom, which ends round the corners
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); N=per(en,x,y); q=al-BL; k_=np.where(hor,1.,.80); v=e/k_; s_=2*np.pi/BP
        d=contour(w,TV,TH,((0,25),(60,25),(64,22.5),(158,22.5),(162,25),(238,25),(242,22.5),(264,22.5)),((0,19),(56,19),(61,14),(150,14),(154,16.5),(222,16.5),(226,14),(264,14)),46)
        o=cbox(x,y,0,0,w,w,12); rim=np.minimum(o,d); hh=sm(0,2.4,o)*1.8+sm(0,2.2,d)*1.5; cutl=np.where(mid&~hor,np.minimum(np.minimum(ph-14,132-ph),.55-np.abs(e-6.4)),-9); hh=hh-1.1*sm(-.3,.3,cutl)-.8*np.where(mid&~hor,bump(ph,150,.4),0)
        c=lip(gunmetal(hh,np.broadcast_to(iron,(*x.shape,3))*(1+.08*N)[...,None],x,y,en),d,x,y); c=edge(c,rim); m=sm(0,.5,o)*sm(0,.45,d)
        S=Skin_(x,y); bell=lambda t,c,wd: np.exp(-((((t-c+96)%192)-96)/wd)**2); fade=np.where(hor,1.,np.clip((76-a)/46,0,1)**.7); on=fade>.03
        c1=lambda t: 10.4+3.*np.sin(s_*t+.4)*np.where(hor,1,.4); r1=lambda t: (2.9+4.6*bell(t,112,34)+1.9*bell(t,22,20))*fade; rib1=lambda t: sm(.35,.6,bell(t,58,27))
        S.strand(q,v,c1,r1,rib1,1.4,where=on,pitch=4.8); S.strand(q,v,lambda t: 10.4+3.6*np.sin(s_*t+2.6),lambda t: .9*fade,0,4.4,where=on)
        f=np.clip((v-11)/11,0,1); S.strand(v,((q-124+96)%192)-96,lambda t: -8*np.clip((t-11)/10.5,0,1)**1.4,lambda t: 1.7*np.clip(1-(t-11)/11.8,0,1)**.8,0,1.5,where=hor&mid&(v>10))      # one short leg that reaches over the metal
        for px,py,pr in((108,7.6,1.7),(117,9.2,2.6)): S.pore(np.hypot(((ph-px+96)%192)-96,(v-py)*1.15)+np.where(hor,0,99),pr)
        # the corner: a knot
        ln=np.hypot(dx-13,dy-13); an=np.arctan2(dy-13,dx-13); dd=ln/(9.4+3.2*np.maximum(np.cos(an-.785),0)**2+1.6*np.cos(4*an)*(np.cos(an-.785)>0)+.6*per(en,x,y)); H=np.sqrt(np.clip(1-dd*dd,0,1)); h=H*7+2.4; mm=(dd<1)&(h>S.h)
        S.h=np.where(mm,h,S.h); S.a=np.where(mm[...,None],flesh(.18+.66*H-.12*np.sin(an),x,y),S.a); S.m|=mm
        for px,py,pr in((11.4,11.8,2.3),): S.pore(np.hypot(dx-px,dy-py),pr)
        solid=np.clip(blur(S.m*1.,.2)*1.15,0,1); under=np.exp(-np.clip(blur(S.m*1.,1.6),0,1)*1.3)[...,None]
        return mix(c*under,S.color(.45),solid),np.maximum(m,solid*sm(0,.4,rbox(x,y,.2,.2,w-.2,w-.2,9)))
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):
        w=190; x,y=grid(w,TV); y=y if side=='t' else TV-y; u=x-w/2; S=Skin_(x,y); b=lambda t,c,wd: np.exp(-((t-c)/wd)**2)
        body=lambda t: np.maximum(9.*np.exp(-(np.abs(t)/44)**2.6)+3.4*np.exp(-(np.abs(t)/76)**6)*np.clip((93-np.abs(t))/22,0,1)**.6,.05)
        S.strand(u,y,lambda t: 10.4+1.2*np.sin(t/17),lambda t: .84*body(t),lambda t: sm(.3,.7,b(np.abs(t),57,17)),2.); S.strand(u,y,lambda t: 11+4.*np.sin(t/21+1.),lambda t: 1.2*np.clip((86-np.abs(t))/20,0,1)**.6,0,8.2)
        for px,py,pr in((-13,8.8,2.2),(0,10.4,3.),(13,9.2,2.)): S.pore(np.hypot(u-px,(y-py)*1.15),pr)
        return S.color(.45),blur(np.pad(S.m*1.,0),.2)*sm(0,.4,y)
    R.crest=crest
    def frame(w,h_,T,orn,cut,quiet=False):       # the same metal, thin; short strands round the corners
        c,a=gunFrame(en,iron,w,h_,T,orn,cut,quiet,False)
        if orn and T>=4 and not quiet:
            x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); e=np.minimum(dx,dy); al=np.maximum(dx,dy); S=Skin_(x,y); fade=np.clip((23-al)/17,0,1)**.7
            S.strand(al,e,T*.46,lambda t: T*.40*fade,lambda t: sm(8,10,t),.8,1.2,where=fade>.05,pitch=3.6); d=np.hypot(dx-5.4,dy-5.4)/(4.3+.3*per(en,x,y)); H=np.sqrt(np.clip(1-d*d,0,1)); h=H*3.6+1.2; m=(d<1)&(h>S.h); S.h=np.where(m,h,S.h); S.a=np.where(m[...,None],flesh(.2+.66*H,x,y),S.a); S.m|=m
            k=np.clip(blur(S.m*1.,.2)*1.15,0,1)*sm(0,.4,rbox(x,y,.2,.2,w-.2,h_-.2,cut)); c=mix(c,S.color(.4),k); a=np.maximum(a,k)
        return c,a
    R.frame=frame
    R.shape=lambda x,y,w,h_,r: rbox(x,y,0,0,w,h_,r)
    R.face=dict(line=C(142,136,133),sel=C(206,146,120)); R.led=C(230,204,104); R.steel=C(120,110,106); R.r=3
    R.metal=lambda hh,x,y: gunmetal(hh,np.broadcast_to(iron,(*x.shape,3))*(1+.08*per(en,x,y))[...,None],x,y,en); R.rim=EDGE
    def over(c,x,y):                             # one thin strand along it
        S=Skin_(x,y); s_=2*np.pi/BANDW; S.strand(x,y,lambda t: 15+4.*np.sin(s_*t+.6),lambda t: 2.+1.3*np.sin(s_*t+2.),lambda t: sm(.2,.6,np.sin(s_*t+4.2)),1.,pitch=4.8); k=np.clip(blur(S.m*1.,.2)*1.15,0,1); sh=np.exp(-np.clip(blur(S.m*1.,1.4),0,1)*1.1)[...,None]; return mix(c*sh,S.color(.35)*.8,k)
    R.over=over
    def rib(x,y,w,h):
        S=Skin_(x,y); S.strand(y,x,w/2,w/2-.2,lambda t: sm(12,15,np.minimum(t,h-t)),1.,.0,pitch=44/9); return S.color(.35)*.95
    R.rib=rib
    return R

# --- the pieces that every race has, in its own metal, shape and light -------------------------------------------------
# --- controls: flat, with one sharp line; a state changes the fill and the line, never a bevel --------------------------
def hard(a,x): return np.clip((x-a)*SS+.5,0,1)                   # an edge as sharp as the working pixels
def plate(R,fill,line,w=40,h=40,r=None,top=False,shape=None,hollow=False):    # top: open below (a tab, a title)
    x,y=grid(w,h); o=(shape or R.shape)(x,y,w,h+30 if top else h,R.r if r is None else r); c=mix(np.broadcast_to(C(*line).clip(0,255),(*x.shape,3)),C(*fill),hard(1,o)); return c,hard(0,o)*(1-hard(1,o) if hollow else 1)
def raised(R,key,top=False,hot=False,sel=False,h=40):
    F=R.face; return plate(R,R.tok[key],F['sel']*(1.12 if hot else 1.) if sel else F['line']*(1.45 if hot else 1.),h=h,top=top)
def sunk(R,key,w=40,h=40,r=None): return plate(R,R.tok[key],R.steel*.62,w,h,r)
def check(R,on,hot,round_=False):
    n=18; x,y=grid(n,n); line=R.led if on else R.steel*(1.5 if hot else 1.05); c,a=plate(R,R.tok['accentFill' if on and not round_ else 'field'],line,n,n,9 if round_ else R.r*.6,shape=(lambda x,y,w,h,r: rbox(x,y,0,0,w,h,r)) if round_ else None)
    if on and round_: c=mix(c,R.led,hard(0,4.-np.hypot(x-9,y-9)))
    return c,a
def grip(R,key,w,h,vert,n=3):        # a handle: a flat bar with short cuts across it
    x,y=grid(w,h); b=C(*R.tok[key]); c,a=plate(R,b,b*1.3,w,h,min(w,h)*.3); u,L,v,W=(y,h,x,w) if vert else (x,w,y,h)
    for i in range(n): c=mix(c,b*.42,hard(0,.5-np.abs(u-np.floor(L/2)-(i-(n-1)/2)*3-.5))*hard(0,W/2-3-np.abs(v-W/2)))
    return c,a
def strip(R,h,top,bottom,w=48):      # a bar's edges over its own texture: a line, and a dark one beside it
    x,y=grid(w,h); c=np.zeros((*x.shape,3)); a=np.zeros_like(x)
    for on,v in((top,y),(bottom,h-y)):
        if on: m=(v<2)*1.; c=np.where((v<1)[...,None],R.steel*.72,np.where((v<2)[...,None],C(0,0,0),c)); a=np.maximum(a,np.where(v<1,1.,m*.55))
    return c,a
BANDW,TABH=192,30
def recess(x,y,x0,x1,t,b): return np.minimum(np.minimum(x-x0-(b-y)*.5,x1-x-(b-y)*.5),np.minimum(y-t,b-y))
def band(R):                         # behind the document tabs: a dark, quiet plate with one long shallow panel and an edge
    x,y=grid(BANDW,TABH); q=recess(x,y,6,146,7,23); hh=-1.1*sm(-.4,.4,q)+.7*sm(.9,1.6,q)
    for k in(158,166,174): hh=hh-1.2*sm(1.2,.6,np.abs(x-k-(15-y)*.5))*sm(8.,7.,np.abs(y-15))
    c=R.metal(hh,x,y)*.62; c=mix(c,c*.72,sm(.6,1.4,q))
    c=mix(c,C(3,3,5),hard(0,1-y)); c=mix(c,R.rim*.42,hard(0,1-np.abs(y-1.5)*2)); c=mix(c,C(3,3,5),hard(0,3-(TABH-y))); c=mix(c,R.rim*.75,hard(0,1-(TABH-y))); return R.over(c,x,y) if hasattr(R,'over') else c,np.ones_like(x)
def docTab(R,key,on=False,hot=False):    # a document's tab: a plate in a thin frame of the theme's metal, open below; the active one is taller and lit
    w,T=56,4; d=0 if on else 3; x,y=grid(w,TABH); c0,a0=R.frame(w,TABH+30,T,0,6,not(on or hot)); n=(TABH-d)*SS
    c=np.zeros((*x.shape,3)); a=np.zeros_like(x); c[d*SS:]=c0[:n]; a[d*SS:]=a0[:n]; v=y-d
    o=R.shape(x,v,w,TABH+30,6); inside=hard(0,np.minimum(np.minimum(x-T,w-T-x),v-T)); f=C(*R.tok[key])
    c=np.where((a<.02)[...,None],f,c); c=mix(c*(1 if on else .8 if hot else .62),f,inside*(1-a)); a=np.maximum(a,inside)*hard(0,o+.0)
    if on:                               # a lit line under the frame's top, and two short cuts beside it
        c=mix(c,R.led,hard(0,np.minimum(1.-np.abs(v-T-1.),np.minimum(x-13,w-13-x))))
    return c,a
def bar(R,hot,vert):                 # a scroll bar's handle: a rod of the theme's metal with two cuts at each end (Zerg: ribbed)
    w,h=8,72; x,y=grid(w,h); o=R.shape(x,y,w,h,2.5); hh=sm(0,3.4,o)*2.; e=np.minimum(y,h-y)
    if hasattr(R,'rib'): c=R.rib(x,y,w,h)
    else:
        for k in(7,10): hh=hh-1.3*bump(e,k,.55)*sm(1.5,2.5,np.minimum(x,w-x))
        c=R.rod(hh,x,y); c=mix(c,R.led,hard(0,.8-np.abs(x-w/2))*hard(0,e-16)*(.75 if hot else .4))
    c=np.clip(c*(1.45 if hot else 1.),0,255); c=mix(c,C(3,3,5),hard(0,1-o)); a=hard(0,o)
    return (c,a) if vert else (c.transpose(1,0,2),a.T)
def groove(R):                       # its track: a dark slot between two thin metal lines
    x,y=grid(16,16); c=np.broadcast_to(C(*R.tok['field']),(*x.shape,3))*1.; e=np.minimum(x,16-x); f=np.minimum(e,np.minimum(y,16-y)); return mix(c,R.rim*.34,hard(0,1-f)),np.ones_like(x)
def bottom(R):                       # along the window's lower edge: the lower side of the map's frame
    c,a=R.bezel(); n=R.inset[1]*SS; return c[-n:],a[-n:]
def build(name,race,quiet,dst):
    R=race(); tok=R.tok; L=['density 2']+['token %s %d %d %d'%(a,*c) for a,c in tok.items()]; items=[]
    P=lambda role,im,m,outset=0,stretch=2: items.append(('patch',role,out(*im),m,outset,stretch))
    for r in('panel','bg','rail','ground'): items.append(('tile',r,out(getattr(R,r),1.),(0,)*4,0,0))
    if not quiet: items.append(('tile','wall',out(wall(name),1.),(0,)*4,0,0))
    items.append(('tile','menuBar',out(getattr(R,'menu',R.rail),1.),(0,)*4,0,0))
    m=(10,)*4
    P('ctl',raised(R,'ctl'),m); P('hot',raised(R,'ctl'),m); P('ctlHot',raised(R,'ctlHot',hot=True),m); P('sel',raised(R,'sel',sel=True),m); P('selHot',raised(R,'selHot',sel=True,hot=True),m)
    P('ctlDown',plate(R,tok['ctlDown'],tok['ctlDown']),m); P('field',sunk(R,'field'),m);
    P('tab',raised(R,'readOnly',h=30,top=True),m); P('tabHot',raised(R,'ctl',h=30,top=True),m); P('tabOn',raised(R,'ctl',h=30,top=True,hot=True),m); P('tabSel',raised(R,'sel',h=30,top=True,sel=True),m)
    P('mapView',plate(R,(0,0,0),tok['accent'],16,16,0,shape=lambda x,y,w,h,r: cbox(x,y,0,0,w,h,0),hollow=True),(4,)*4)
    if quiet: P('doc',raised(R,'readOnly',h=30,top=True),m); P('docHot',raised(R,'ctl',h=30,top=True),m); P('docOn',raised(R,'ctl',h=30,top=True,hot=True),m)
    else:
        P('doc',docTab(R,'readOnly'),(16,12,16,6)); P('docHot',docTab(R,'ctl',hot=True),(16,12,16,6)); P('docOn',docTab(R,'ctl',on=True),(16,12,16,6))
        P('tabStrip',band(R),(0,14,0,14),0,1); P('bottomStrip',bottom(R),(BL,R.inset[1]//2-1,BL,R.inset[1]//2-1),0,1); items.append(('stamp','bottomStrip b',out(*R.crest('b')),(0,)*4,0,0))
    P('title',raised(R,'ctl',h=28,top=True),m)
    for k,o,h in(('check',0,0),('checkHot',0,1),('checkOn',1,0)): P(k,check(R,o,h),(8,)*4); P(k.replace('check','radio'),check(R,o,h,True),(8,)*4)
    P('track',sunk(R,'field',24,8,2.),(4,3,4,3)); P('trackFill',plate(R,R.led*.86,R.led,24,8,2.),(4,3,4,3))
    P('knob',grip(R,'thumb',14,16,False,1),(6,7,6,7)); P('knobHot',grip(R,'thumbHot',14,16,False,1),(6,7,6,7))
    P('scrollTrack',plate(R,C(*tok['field']),C(*tok['field']),16,16,2.) if quiet else groove(R),(5,)*4)
    if quiet:
        P('handle',grip(R,'thumb',12,30,True,0),(4,12,4,12)); P('handleHot',grip(R,'thumbHot',12,30,True,0),(4,12,4,12)); P('handleH',grip(R,'thumb',30,12,False,0),(12,4,12,4)); P('handleHHot',grip(R,'thumbHot',30,12,False,0),(12,4,12,4))
    else:
        for k,v in(('handle',True),('handleH',False)): m4=(3,14,3,14) if v else (14,3,14,3); P(k,bar(R,0,v),m4,0,0); P(k+'Hot',bar(R,1,v),m4,0,0)
    if quiet: P('thumb',grip(R,'thumb',12,24,True,0),(4,6,4,6)); P('thumbHot',grip(R,'thumbHot',12,24,True,0),(4,6,4,6))
    else: P('thumb',bar(R,0,True),(3,14,3,14),0,0); P('thumbHot',bar(R,1,True),(3,14,3,14),0,0)
    P('barTop',strip(R,44,False,True),(4,4,4,4)); P('barStatus',strip(R,24,True,False),(4,4,4,4))
    q=strip(R,60,False,True); P('barRail',(q[0].transpose(1,0,2),q[1].T),(4,4,4,4))
    pl=24
    if quiet: P('panelFrame',R.frame(48+2*pl,48+2*pl,3,0,5,True),(pl,)*4,1,0)
    else: P('panelFrame',R.frame(48+2*pl,48+2*pl,6,14,7),(pl,)*4,3,0)
    P('popup',R.frame(48+2*pl,48+2*pl,3,0,4),(pl,)*4,0,0); P('floatFrame',R.frame(48+2*pl,48+2*pl,4,0 if quiet else 10,5),(pl,)*4,0 if quiet else 2,0)
    if not quiet:
        P('bezel',R.bezel(),(BL,)*4,0,0); L.append('inset bezel %d %d %d %d'%R.inset)
        for s in'tb': items.append(('stamp','bezel '+s,out(*R.crest(s)),(0,)*4,0,0))
    W=2048; at=[0,0,0]; pos=[]; pad=4
    for it in sorted(items,key=lambda i:-i[2].shape[0]):
        h,w=it[2].shape[:2]
        if at[0]+w+2*pad>W: at=[0,at[1]+at[2],0]
        pos.append((it,at[0]+pad,at[1]+pad)); at[0]+=w+2*pad; at[2]=max(at[2],h+2*pad)
    A=np.zeros((at[1]+at[2],W,4),np.uint8)
    for it,X,Y in pos:
        im=it[2]; h,w=im.shape[:2]; A[Y-pad:Y+h+pad,X-pad:X+w+pad]=np.pad(im,((pad,pad),(pad,pad),(0,0)),'wrap' if it[0]=='tile' else 'edge')
        L.append('%s %s %d %d %d %d'%(it[0],it[1],X,Y,w,h)+('' if it[0]=='stamp' else '  %d %d %d %d  %d %d'%(*it[3],it[4],it[5])))
    os.makedirs(dst,exist_ok=True); Image.fromarray(A).save(dst+'/atlas.png'); open(dst+'/skin.txt','w').write('\n'.join(L)); print(dst,A.shape)
# --- the Start screen's wall: calm, one quiet surface with hardly visible large seams ---------
WP=256
WALL=dict(general=(19,19,20),terran=(19,20,23),protoss=(11,13,17),zerg=(20,17,16))
def wall(name):
    x,y=grid(WP,WP); big=per(noise(256,3.4,301,lo=1),x,y); fine=per(noise(128,.4,300),x,y); c=np.broadcast_to(C(*WALL[name]),(*x.shape,3))
    if name=='zerg': f=per(noise(256,5.,303,lo=2),x,y); q=.10*big+.10*np.tanh(f)-.16*np.exp(-(f/.10)**2)
    else:
        d=np.minimum(np.minimum(x,WP-x),np.minimum(y,WP-y)) if name!='protoss' else np.abs(rbox(x,y,10,10,WP-10,WP-10,40))
        q=.05*big-.30*bump(d,0,.8)+.12*bump(d,1.9,.7)
    return np.clip(c*(1+q+.025*fine)[...,None],0,255)
THEMES=dict(general=general,terran=terran,protoss=protoss,zerg=zerg)
if __name__=='__main__':
    from concurrent.futures import ProcessPoolExecutor as E
    base=sys.argv[1] if len(sys.argv)>1 else os.path.join(os.path.dirname(os.path.abspath(__file__)),'skins')
    only=sys.argv[2:] or list(THEMES)
    with E(min(8,os.cpu_count() or 4)) as ex:
        [f.result() for f in [ex.submit(build,n,THEMES[n],q,f'{base}/{n}-{"plated" if q else "full"}') for q in(False,True) for n in only]]
