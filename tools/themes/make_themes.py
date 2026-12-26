# Draws the themes' pictures (General, Terran, Protoss, Zerg) and writes each as a skin folder: atlas.png and skin.txt
# (apps/kit_sdl/skin.h). All of the art is computed here from height fields, noise and light; no game file is read.
# usage: make_themes.py [out folder [theme ...]]   (default: all themes, in skins beside this script; needs numpy and Pillow)
#   <theme>-full: the ornate frames, with accent1.png... for its other accent colors; <theme>-plated: the same skin with quiet frames
import sys, os, functools, colorsys, numpy as np
from PIL import Image
SS=4; D=2                       # working px and output px for each logical px
def C(*c): return np.array(c,float)
# The accent colors that a theme offers, its own first: a name (the editor's: theme.inc, kAccents) and a hue, saturation and lightness factor
ACCENTS=dict(general=[('Red',None),('Blue',(214,.52,1.)),('Green',(140,.38,.95)),('Violet',(272,.40,1.05))],
 terran=[('Blue',None),('Red',(6,.50,.95)),('Green',(130,.30,.92)),('Teal',(184,.42,.90))],
 protoss=[('Blue',None),('Green',(150,.50,.95)),('Violet',(272,.40,1.05)),('Red',(4,.50,1.))],
 zerg=[('Red',None),('Violet',(285,.30,1.)),('Green',(84,.40,.9)),('Orange',(34,.60,.95))])
ACCENTED=('accentLine','accentFill','sel','selHot','chip','chipLine')     # the tokens that follow it
TINT=None                       # the accent that is drawn now (build)
def A(*c):                      # a color that follows the accent
    if TINT is None: return C(*c)
    h,s,k=TINT; l=colorsys.rgb_to_hls(*[v/255 for v in c])[1]; return C(*[round(255*min(1,v*k)) for v in colorsys.hls_to_rgb(h/360,l,s)])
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

# --- gunmetal, and what the frames share ----------------------------------------------------------------------------------
EDGE=C(206,206,210)
def outline(w,TV,TH,steps):
    """The frame's edges. d: into the metal from the map, whose edge is straight, so the frame ends exactly at the map.
    o: into the metal from outside; `steps`: how far the outside is from the box, along the part that repeats."""
    x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH)[1:]; X,Y=np.array(steps,float).T; q=np.where(mid,ph,0.); sl=np.interp(q+.2,X,Y)-np.interp(q-.2,X,Y)
    return -cbox(x,y,TH,TV,w-TH,w-TV,0),(e-np.interp(q,X,Y))/np.sqrt(1+(sl/.4)**2)
def gunmetal(hh,alb,x,y,en):
    c=shade(hh,alb,metal=.30,spec=.22,p=30,ao=.55,sc=C(225,225,230)); return speck(np.clip(tone(c,C(50,50,51),C(150,149,147)),0,255),36,.05,x,y)
def gunFrame(en,base,w,h_,T,orn,cut,quiet,bolts):    # a flat bar, a dark cut and a light line inside
    x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); o=cbox(x,y,0,0,w,h_,cut); N=per(en,x,y); b=-cbox(x,y,T,T,w-T,h_-T,max(1.,cut if orn else cut*.45))
    c=speck(np.broadcast_to(base*(.62 if quiet else .74),(*x.shape,3))*(1+.06*N)[...,None],36,.03,x,y)
    if bolts: d=np.hypot(dx-6.5,dy-6.5); c=mix(c,C(8,8,10),hard(0,2.6-d)); c=mix(c,base*1.5,hard(0,1.7-d))
    c=mix(c,C(6,6,8),hard(0,2-b)); c=mix(c,EDGE*(.5 if quiet else .86),hard(0,1-b)); c=mix(c,C(4,4,5),hard(0,1-o)); return c,hard(0,o)*hard(0,b)

def general():                  # a dark machine: black metal in steps with thin bright edges, clamps at the corners, a few slanted slots
    R=Race(); iron=C(47,47,48); edge_=C(150,150,150); wire=A(150,44,18)
    R.tok=dict(COMMON,bg=(12,12,12),panel=(20,20,20),ctl=(36,36,36),ctlHot=(56,56,55),ctlDown=(6,6,6),field=(4,4,4),dim=(172,172,170),faint=(114,114,112),border=(56,56,55),borderHot=(160,158,152),borderStrong=(116,115,112),
     accentLine=(158,52,26),accentFill=(110,34,16),sel=(44,14,7),selHot=(62,20,10),thumb=(88,88,86),thumbHot=(136,135,131),rowLine=(33,33,33),gripDot=(118,117,114),rowHot=(43,39,37),hot=(36,36,36),rail=(15,15,15),
     readOnly=(14,14,14),readOnlyLine=(44,44,43),chip=(40,20,14),chipLine=(116,54,36),chipDim=(24,24,24))
    R.panel=surface(R.tok['panel'],.03); R.rail=surface(R.tok['rail'],.03); R.menu=R.rail; R.bg=surface(R.tok['bg'],.03); R.ground=surface((4,4,4),.03)
    en=noise(96,1.6,64,ax=.4); TV,TH=20,15
    def metal(hh,x,y,alb=None):
        alb=np.broadcast_to(iron,(*x.shape,3)) if alb is None else alb; c=shade(hh,alb*(1+.035*per(en,x,y))[...,None],metal=.22,spec=.24,p=34,ao=.75,sc=C(225,225,222)); return speck(np.clip(tone(c,C(48,48,50),C(150,149,145)),0,255),36,.022,x,y)
    def octa(u,v,r): return r-np.maximum(np.maximum(np.abs(u),np.abs(v)),(np.abs(u)+np.abs(v))*.7071)
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); d,o=outline(w,TV,TH,((0,1),(28,1),(33,5),(159,5),(164,1),(192,1))); o=np.minimum(o,cbox(x,y,0,0,w,w,8))
        hh=sm(0,1.8,o)*1.6+sm(0,1.6,d)*1.; sl=np.full_like(x,-9.)
        for k in(-7,0,7): sl=np.maximum(sl,np.where(mid&hor,np.minimum(1.3-np.abs(ph-96-k+(e-12)*.9),3.4-np.abs(e-12.)),-9))      # three slanted slots
        joint=np.where(mid,np.maximum(bump(ph,24,.45),bump(ph,168,.45)),0); hh=hh-1.5*sm(-.3,.4,sl)-.8*joint
        c=metal(hh,x,y); c=mix(c,C(3,3,3),sm(-.1,.5,sl)); c=mix(c,edge_*.5,bump(o,1.2,.4)*.55); c=edge(c,o)
        # the corner's clamp: a cap with a black slot under a bright line
        u,v=dx-TH*.5-1.5,dy-TV*.5-.5; i=octa(u,v,7.6); s=np.minimum(4.-np.abs(u),2.1-np.abs(v+.6)); k=metal(sm(0,1.6,i)*2.-2.*sm(-.3,.4,s),x,y,np.broadcast_to(iron*1.2,(*x.shape,3))); k=mix(k,C(3,3,3),sm(-.1,.4,s)); k=mix(k,edge_*.8,bump(v,-3.6,.4)*(np.abs(u)<4)*.8); k=mix(k,C(3,3,3),sm(.9,.2,i)); c=mix(c,k,sm(-.1,.3,i))
        # one short accent line in each side
        g=np.where(mid,np.minimum(np.minimum(ph-46,74-ph),.5-np.abs(d-5.)),-9); c=mix(c,C(3,3,3),hard(-.9,g)*.8); c=np.where((g>0)[...,None],wire,c)
        c=mix(c,C(3,3,3),bump(d,1.7,.45)*.75); c=mix(c,edge_*.92,hard(0,1-d)); return c,sm(0,.5,o)*(d>0)
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):                             # one plate with a dark window
        w=112; x,y=grid(w,TV); y=y if side=='t' else TV-y; cx=np.abs(x-w/2); d=TV-y; o=np.minimum(y-.4,(55-cx-np.maximum(7-y,0)*1.1)/1.2); q=np.minimum(np.minimum(24-cx-(y-9)*.6,y-6.),14.4-y)
        c=metal(sm(0,1.8,o)*1.8-1.6*sm(-.3,.5,q),x,y,np.broadcast_to(iron*1.12,(*x.shape,3))); c=mix(c,C(3,3,3),sm(0,.6,q)); c=mix(c,edge_*.5,bump(o,1.2,.4)*.6); c=edge(c,o); c=mix(c,C(3,3,3),bump(d,1.7,.45)*.75); return mix(c,edge_*.92,hard(0,1-d)),sm(0,.5,o)
    R.crest=crest
    def frame(w,h_,T,orn,cut,quiet=False):       # a black bar between two thin lines, with a clamp's collar cut across each corner
        x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); cut=cut+(4 if orn else 1); o=cbox(x,y,0,0,w,h_,cut); b=-cbox(x,y,T,T,w-T,h_-T,cut*.75); N=per(en,x,y)
        c=speck(np.broadcast_to(iron*(.42 if quiet else .5),(*x.shape,3))*(1+.06*N)[...,None],36,.03,x,y); c=mix(c,edge_*(.36 if quiet else .5),hard(1,o)*hard(0,2-o))
        if orn: s=dx+dy; g=hard(0,17-s); c=mix(c,iron*1.1,g*hard(2,o)); c=mix(c,C(3,3,3),hard(0,.6-np.abs(s-17)))
        c=mix(c,C(3,3,3),hard(0,2-b)); c=mix(c,edge_*(.34 if quiet else .62),hard(0,1-b)); c=mix(c,C(2,2,2),hard(0,1-o)); return c,hard(0,o)*hard(0,b)
    R.frame=frame
    R.shape=lambda x,y,w,h_,r: cbox(x,y,0,0,w,h_,r)
    R.face=dict(line=C(104,103,100),sel=A(196,70,34)); R.led=C(238,214,60); R.steel=C(98,97,94); R.r=2.5
    R.metal=lambda hh,x,y: metal(hh,x,y); R.rim=edge_
    def struts(x,y):                             # behind the document tabs: three slanted struts in the dark, far apart
        u=x+(y-15)*.8; q=np.minimum(np.maximum.reduce([5-np.abs(u-k) for k in(140,156,172)]),np.minimum(y-7,TABH-8-y)); return metal(.9*sm(-.4,1.,q),x,y,np.broadcast_to(iron*.60,(*x.shape,3)))*.80
    R.hide=struts
    return R

def terran():                   # a navy console: soft bevels, worn stripes at the corners, a plate in three parts, two small red lamps
    R=Race(); navy=C(58,59,68); lit=C(172,173,184); red=C(178,40,30)
    R.tok=dict(COMMON,symbol=(236,212,88),accent=(240,220,104),accentBright=(248,234,150),bg=(16,17,21),panel=(25,26,31),ctl=(47,48,57),ctlHot=(68,69,82),ctlDown=(9,10,17),field=(7,8,12),dim=(172,172,188),border=(63,64,76),borderHot=(140,143,166),borderStrong=(131,132,148),
     accentLine=(88,104,164),accentFill=(44,56,108),sel=(24,31,58),selHot=(32,41,74),thumb=(98,99,112),thumbHot=(146,147,162),rowLine=(40,41,49),gripDot=(124,125,138),rowHot=(36,38,48),hot=(47,48,57),rail=(18,19,23),readOnly=(20,21,26),readOnlyLine=(52,53,63),
     chip=(28,33,54),chipLine=(76,88,132))
    R.panel=surface(R.tok['panel'],.03); R.rail=surface(R.tok['rail'],.03); R.menu=R.rail; R.bg=surface(R.tok['bg'],.03); R.ground=surface((6,6,10),.03)
    en=noise(96,1.4,35,ax=.2)
    def metal(hh,alb,x,y,ao=.6,spec=.30): return speck(tone(shade(hh,alb,metal=.30,spec=spec,p=26,ao=ao,sc=C(214,212,232)),C(53,54,64),C(150,149,152)),36,.022,x,y)
    def lamp(c,x,y,cx,cy): d=-cbox(x,y,cx-3.2,cy-1.7,cx+3.2,cy+1.7,1.); m=sm(.3,-.3,d); c=mix(c,red,m); return mix(c,C(232,120,92),sm(-.5,-1.4,d)*.5),m
    def stripes(u,v): c=hazard(u,v,1,12); g=c.mean(-1)[...,None]; return (g+(c-g)*.80)*.92          # worn and dusty
    TV,TH=22,16
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); N=per(en,x,y); d,o=outline(w,TV,TH,((0,4),(46,4),(50,1),(142,1),(146,4),(192,4))); o=np.minimum(np.where(mid,o,e-np.where(a<67,1,1+np.clip(a-67,0,3))),cbox(x,y,0,0,w,w,10))
        hh=sm(0,2.,o)*1.6+sm(0,6.,d)*2.6; alb=np.broadcast_to(navy,(*x.shape,3))*(1+.035*N)[...,None]
        # one long plate in each side, in three parts
        up=np.where(mid,np.minimum(np.minimum(ph-54,138-ph),np.minimum(e-3.,np.where(hor,12.5,8.6)-e)),-9); hh=hh+1.*sm(0,1.2,up)-1.*np.maximum(bump(ph,82,.45),bump(ph,110,.45))*(up>0)
        # the corner: a striped panel along the top, a bolt
        pan=np.where(~mid&hor,np.minimum(np.minimum(a-23-(e-4)*.45,62-a-(e-4)*.45),np.minimum(e-4.,14.-e)),-9); hh=hh-1.4*sm(-.3,.6,pan); b=np.hypot(dx-8.5,dy-9.); hh=hh+1.4*dome(b,2.7)-.9*bump(b,3.4,.6)
        c=metal(hh,alb,x,y); c=mix(c,stripes(al,np.where(y<w/2,e,TV-e)),sm(.5,1.1,pan)); c=mix(c,lit*.7,bump(o,1.2,.4)*.45); c=edge(c,o); c=mix(c,C(5,5,9),bump(d,1.8,.5)*.55); c=mix(c,lit*.92,hard(0,1-d)); return c,sm(0,.5,o)*(d>0)
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):                             # a housing with two lamps
        w=104; x,y=grid(w,TV); y=y if side=='t' else TV-y; cx=np.abs(x-w/2); d=TV-y; N=per(en,x,y); o=np.minimum(y-.4,(51-cx-np.maximum(9-y,0)*1.1)/1.2); slot=np.minimum(np.minimum(y-5.4,14.-y),20-cx-(14.-y)*.45)
        c=metal(sm(0,2.2,o)*2.4-2.2*sm(-.3,.6,slot),np.broadcast_to(navy*1.06,(*x.shape,3))*(1+.035*N)[...,None],x,y); c=mix(c,C(6,6,10),sm(.2,.8,slot)); c=mix(c,lit*.7,bump(o,1.2,.4)*.55); lm=np.zeros_like(x)
        for k in(-6.5,6.5): c,m=lamp(c,x,y,w/2+k,9.7); lm=np.maximum(lm,m)
        c=edge(glow(c,lm,red,1.4,.15),o); c=mix(c,C(5,5,9),bump(d,1.8,.5)*.55); return mix(c,lit*.92,hard(0,1-d)),sm(0,.5,o)
    R.crest=crest
    R.frame=lambda w,h,T,orn,cut,quiet=False: gunFrame(en,navy,w,h,T,orn,cut*.8,quiet,bool(orn))
    R.shape=lambda x,y,w,h_,r: rbox(x,y,0,0,w,h_,r)
    R.face=dict(line=C(134,135,149),sel=A(140,160,220)); R.led=C(236,212,88); R.steel=C(108,109,122); R.r=2.
    R.metal=lambda hh,x,y: metal(hh,np.broadcast_to(navy,(*x.shape,3))*(1+.07*per(en,x,y))[...,None],x,y); R.rim=lit
    return R

def protoss():
    R=Race(); gold=C(164,140,70); goldL=C(216,200,156); goldD=C(100,80,36); slate=C(40,50,60); line=C(88,104,116); blue=A(50,84,118); cyan=A(52,146,168); cyanL=A(92,208,220)
    R.tok=dict(COMMON,symbol=(230,204,104),accent=(238,216,116),accentBright=(246,230,156),bg=(9,10,12),panel=(16,18,22),ctl=(24,29,36),ctlHot=(42,52,62),ctlDown=(4,7,11),field=(4,5,8),dim=(168,180,190),border=(48,58,68),borderHot=(136,158,172),borderStrong=(92,108,120),
     accentLine=(56,132,160),accentFill=(30,84,118),sel=(16,48,74),selHot=(22,66,98),thumb=(80,92,104),thumbHot=(122,138,152),rowLine=(30,37,44),gripDot=(112,128,142),rowHot=(28,37,46),hot=(24,29,36),rail=(12,13,16),readOnly=(13,15,19),readOnlyLine=(42,51,60),chip=(16,38,54),chipLine=(46,100,126))
    R.panel=surface(R.tok['panel'],.02); R.rail=surface(R.tok['rail'],.02); R.menu=R.rail; R.bg=surface(R.tok['bg'],.02); R.ground=surface((4,5,8),.02)
    en=noise(96,2.,45,lo=1); sheen=noise(192,3.4,46,ay=.5,lo=1); TV,TH=20,15
    def lacquer(hh,x,y,u):                       # smooth yellow plates: wide soft lights along the plate (u), a few dark pits
        g=np.clip(.42+.20*per(sheen,x,y)+.20*np.sin(u*2*np.pi/96+.6),0,1); alb=mix(np.broadcast_to(gold*.86,(*x.shape,3)),goldL*.94,sm(.5,1.1,g)); alb=mix(alb,goldD*1.15,sm(.32,0.,g)*.75)
        n=192; r=np.random.default_rng(49); pit=np.zeros_like(x)
        for px,py,pr in zip(r.random(26)*n,r.random(26)*n,.5+r.random(26)*.7):
            d=np.hypot((x-px+n/2)%n-n/2,(y-py+n/2)%n-n/2); pit=np.maximum(pit,sm(pr*2.4,pr*.2,d))
        c=shade(hh,mix(alb,goldD*.6,pit*.6),metal=.12,spec=.30,p=18,ao=.35,sc=C(255,246,214)); return speck(c,47,.018,x,y)
    def trim(c,d,k=1.):                          # what follows a plate's edge: a dark line, a slate bevel, a thin line; d: from the plate outward
        c=np.where((d>0)[...,None],mix(np.broadcast_to(slate*1.12,c.shape),slate*.78,sm(.6,3.2,d)),c); c=mix(c,line*.8,sm(2.9,3.1,d)*k); return mix(c,C(6,10,14),bump(d,.1,.42)*.9)
    def capsule(c,a,q,k=1.):                     # a small slot that glows in the accent
        c=mix(c,blue*.9,sm(-.1,.2,q)); c=mix(c,cyan,bump(q,.55,.42)*k); return c,np.maximum(a,sm(-.1,.3,q))
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); o=rbox(x,y,.2,.2,w-.2,w-.2,13); gt,gs=TV-4.,TH-4.
        ins=cbox(x,y,gs,gt,w-gs,w-gt,0); d=np.where(ins>0,ins,-np.hypot(np.maximum(np.maximum(gs-x,x-w+gs),0),np.maximum(np.maximum(gt-y,y-w+gt),0)))     # the plate's inner edge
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
        c=trim(c,d); a_=(d<4.)*1.
        # capsules on the inner line, in pairs
        ee=e-T-1.6; q=np.full_like(x,-9.)
        for p0,p1 in((58,86),(92,120)): q=np.maximum(q,np.minimum(1.1-np.abs(ee),np.minimum(ph-p0,p1-ph))*mid-9*(~mid))
        c,a_=capsule(c,a_,q); return c,np.minimum(a_,sm(0,.5,o))
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):                             # a yellow handle around a black window with three stones
        w=128; x,y=grid(w,TV); y=y if side=='t' else TV-y; o=rbox(x,y,.3,-9,w-.3,TV-.4,7); win=rbox(x,y,20,4.,w-20,TV-4.6,3.4); hh=sm(0,2.4,o)*1.9+sm(0,1.6,-win)*1.
        hh=hh-1.3*bump(np.abs(x-w/2)-54,0,.6); c=lacquer(hh,x,y,x); c=mix(c,C(8,8,4),bump(np.abs(x-w/2)-54,0,.45)*.9); c=edge(c,o,1.1); c=mix(c,C(10,12,8),bump(win,-.3,.5)*.8)
        c=np.where((win>0)[...,None],C(2,4,8),c); c=mix(c,blue,sm(0,.2,win)*sm(1.5,1.3,win)); c=mix(c,cyan,sm(1.3,1.5,win)*sm(2.3,2.1,win)); lm=np.zeros_like(x)
        for k in(-15,0,15): g=rbox(x,y,w/2+k-4.4,7.2,w/2+k+4.4,TV-7.8,1.2); c=mix(c,A(52,140,216),sm(0,.3,g)); c=mix(c,cyanL,sm(0,.3,g)*sm(1.3,1.,g)); lm=np.maximum(lm,sm(0,.4,g))
        return glow(c,lm,A(20,140,200),1.3,.30),sm(0,.5,o)
    R.crest=crest
    def frame(w,h_,T,orn,cut,quiet=False):
        x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); o=rbox(x,y,.2,.2,w-.2,h_-.2,cut); ins=rbox(x,y,T,T,w-T,h_-T,max(1.5,cut-T*.5)); t=np.minimum(o,-ins)
        b=-ins; c=np.broadcast_to(C(4,8,14),(*x.shape,3))*1.; k=.62 if quiet else 1.
        if T<3.5: c=mix(c,slate*(.6+.4*k),hard(1,o)); c=mix(c,line*k,hard(0,1-b))
        else:
            m=np.maximum(dx,dy); c=lacquer(np.zeros_like(x),x,y,np.where(dy<dx,x,y))*1.02; c=mix(c,goldL,hard(1,o)*hard(0,2-o)*.55); c=mix(c,C(8,8,4),hard(0,1-o))
            if orn: c=mix(c,C(8,8,4),hard(0,.5-np.abs(m-21.5))*.9)
            c=mix(c,slate,hard(0,2-b)); c=mix(c,line*.8,hard(0,1-b))
        return c,hard(0,o)*hard(0,b)
    R.frame=frame
    R.shape=lambda x,y,w,h_,r: rbox(x,y,0,0,w,h_,r)
    R.face=dict(line=C(84,100,114),sel=A(88,196,212)); R.led=A(92,196,212); R.steel=C(80,96,110); R.r=3
    R.metal=lambda hh,x,y: speck(shade(hh,np.broadcast_to(C(38,48,60),(*x.shape,3))*1.,metal=.2,spec=.3,p=20,ao=.5,sc=C(190,220,240)),47,.018,x,y); R.rim=gold
    return R

BANDW,TABH=192,30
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
    def tube_rail(e2,x,y,T):                     # a dark rail under the flesh: two thin, dull lines
        c=mix(np.broadcast_to(C(40,34,32),(*x.shape,3)),C(13,10,10),sm(0,T*.8,e2)); N=per(en,x,y); L=np.clip(.62+.22*N,.3,1)
        c=mix(c,C(132,120,114),hard(0,1-e2)*L); c=mix(c,C(86,77,73),bump(e2,6.2,.4)*L*.8); return mix(c,C(3,3,4),bump(e2,3.2,.6)*.6)
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); T=np.where(hor,TV,TH)*1.; k_=np.where(hor,1.,.80); s_=2*np.pi/BP; q=(al-BL); v=e/k_; S=Skin_(x,y)
        bell=lambda t,c,wd: np.exp(-((((t-c+96)%192)-96)/wd)**2)
        c1=lambda t: 9.6+1.7*np.sin(s_*t+.4)+1.0*np.sin(2*s_*t+1.7); c2=lambda t: 11.5+4.9*np.sin(s_*t+2.5)+1.3*np.sin(3*s_*t+.4); c3=lambda t: 9.+5.6*np.sin(2*s_*t+5.4)
        r1=lambda t: 3.0+5.6*bell(t,104,27)+5.2*bell(t,18,22)+2.2*bell(t,60,12); r2=lambda t: 1.5+3.0*bell(t,56,16)+2.6*bell(t,160,15)
        rib1=lambda t: np.clip(sm(.35,.6,bell(t,72,15))+sm(.35,.6,bell(t,142,20))+sm(.4,.6,bell(t,188,9)),0,1); rib2=lambda t: np.clip(sm(.3,.6,bell(t,56,15))+sm(.3,.6,bell(t,160,14)),0,1)
        S.strand(q,v,c2,r2,rib2,.6,2.2,pitch=4.); S.strand(q,v,c1,r1,rib1,1.6,pitch=4.); S.strand(q,v,c3,lambda t: 1.0+.5*np.sin(3*s_*t),0,4.2)
        S.strand(q,v,lambda t: 12.2+3.4*np.sin(s_*t+3.9),lambda t: .9+.5*bell(t,120,40),0,4.8)
        for p0,p1,sg in((36,44,1),(126,119,-1)):                       # short legs that reach over the rail's lines
            f=np.clip((v-12)/(TV-2.5-12),0,1); S.strand(v,((q-p0+96)%192)-96,lambda t: (p1-p0)*np.clip((t-12)/10.5,0,1)**1.4,lambda t: 1.7*np.clip(1-(t-11)/11.8,0,1)**.8,0,1.5,where=mid&(v>11))
        for px,py,pr in((97,8.6,1.7),(106,10.,2.5),(18,9.4,2.0)): S.pore(np.hypot(((ph-px+96)%192)-96,(v-py)*1.15),pr)
        # the corner: a knot where the strands meet, two thick ribbed ones out of it
        ln=np.hypot(dx-13,dy-14); an=np.arctan2(dy-14,dx-13); d=ln/(13.4+1.2*np.cos(3*an+1.)+.5*per(en,x,y)); H=np.sqrt(np.clip(1-d*d,0,1)); h=H*8+2.6; m=(d<1)&(h>S.h)
        S.h=np.where(m,h,S.h); S.a=np.where(m[...,None],flesh(.18+.66*H-.12*np.sin(an),x,y),S.a); S.m|=m; S.strand(an*13,ln,lambda t: 10.4+0*t,1.5,1,5.6,1.,where=ln<14); S.strand(dx-dy,dx+dy-27,lambda t: 3.6*np.sin(t/6.),1.3,0,9.,where=ln<13)
        for px,py,pr in((11,11.4,2.5),(16.6,15.6,1.5)): S.pore(np.hypot(dx-px,dy-py),pr)
        e2=T-e; solid=blur(S.m*1.,.2); under=np.exp(-np.clip(blur(S.m*1.,1.6),0,1)*1.3)[...,None]; back=edge(tube_rail(e2*np.where(hor,1.,1.15),x,y,T),rbox(x,y,0,0,w,w,7))*under
        o=rbox(x,y,.2,.2,w-.2,w-.2,9); return mix(back,edge(S.color(.42),np.where(S.m,9,0)),np.clip(solid*1.15,0,1)),np.maximum(sm(0,.5,o)*(e>1.6),solid)*(e2>0)
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):
        w=190; x,y=grid(w,TV); y=y if side=='t' else TV-y; u=x-w/2; S=Skin_(x,y); b=lambda t,c,wd: np.exp(-((t-c)/wd)**2)
        body=lambda t: np.maximum(9.*np.exp(-(np.abs(t)/44)**2.6)+3.4*np.exp(-(np.abs(t)/76)**6)*np.clip((93-np.abs(t))/22,0,1)**.6,.05)
        S.strand(u,y,lambda t: 10.4+1.2*np.sin(t/17),lambda t: .84*body(t),lambda t: sm(.3,.7,b(np.abs(t),57,17)),2.); S.strand(u,y,lambda t: 11+4.*np.sin(t/21+1.),lambda t: 1.2*np.clip((86-np.abs(t))/20,0,1)**.6,0,8.2)
        for px,py,pr in((-13,8.8,2.2),(0,10.4,3.),(13,9.2,2.)): S.pore(np.hypot(u-px,(y-py)*1.15),pr)
        return S.color(.45),blur(np.pad(S.m*1.,0),.2)*sm(0,.4,y)
    R.crest=crest
    def frame(w,h_,T,orn,cut,quiet=False):
        x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); hor=dy<dx; al=np.where(hor,x,y); e=np.minimum(dx,dy); o=rbox(x,y,.2,.2,w-.2,h_-.2,cut); ins=rbox(x,y,T,T,w-T,h_-T,cut*.6); t=np.minimum(o,-ins); N=per(en,x,y)
        c=np.broadcast_to(C(34,31,31),(*x.shape,3))*1.; c=mix(c,C(5,4,4),hard(0,2+ins)); c=mix(c,C(132,118,111)*(.55 if quiet else .8),hard(0,1+ins)); c=mix(c,C(4,3,3),hard(0,1-o)); a=hard(0,o)*hard(0,-ins)
        if T>=4 and not quiet:
            q=al-24; S=Skin_(x,y); f=2*np.pi/48; S.strand(q,e,lambda t: T*.44+T*.10*np.sin(f*t),lambda t: T*.26+T*.13*np.sin(f*t+1.2),lambda t: sm(-.3,.3,np.sin(f*t+4.4)),.8,1.2); S.strand(q,e,lambda t: T*.46+T*.24*np.sin(f*t+2.6),.75,0,2.2)
            if orn:
                d=np.hypot(dx-5.8,dy-5.8)/(6.+.3*N); H=np.sqrt(np.clip(1-d*d,0,1)); h=H*4.2+1.4; m=(d<1)&(h>S.h); S.h=np.where(m,h,S.h); S.a=np.where(m[...,None],flesh(.2+.66*H,x,y),S.a); S.m|=m
                S.pore(np.hypot(dx-5.2,dy-5.2),1.5)
            k=np.clip(blur(S.m*1.,.2)*1.15,0,1)*sm(0,.4,o); c=mix(c,S.color(.35),k); a=np.maximum(a,k)
        return c,a
    R.frame=frame
    R.shape=lambda x,y,w,h_,r: rbox(x,y,0,0,w,h_,r)
    R.face=dict(line=C(142,136,133),sel=A(206,146,120)); R.led=C(230,204,104); R.steel=C(120,110,106); R.r=3
    R.metal=lambda hh,x,y: gunmetal(hh,np.broadcast_to(iron,(*x.shape,3))*(1+.08*per(en,x,y))[...,None],x,y,en); R.rim=EDGE
    vn=noise(BANDW,7.,61,lo=2); vm=noise(BANDW,4.,62,lo=3)
    def hide(x,y):                               # behind the document tabs: dark hide, soft folds and a few faint veins
        big=per(vn,x,y*1.6); f=per(vm,x+5*big,y*1.3); v=np.exp(-(f/.10)**2); hh=.9*np.tanh(big)+.8*v; g,k=(per(en,x,y)),sm(0,TABH,y)
        c=wet(hh,mix(np.broadcast_to(C(40,27,23),(*x.shape,3)),C(66,40,32),np.clip(.35+.25*big+.35*v,0,1))*(1+.05*g)[...,None],x,y,.12); return c*(.78-.18*k)[...,None]
    R.hide=hide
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
def recess(x,y,x0,x1,t,b): return np.minimum(np.minimum(x-x0-(b-y)*.5,x1-x-(b-y)*.5),np.minimum(y-t,b-y))
def band(R):                         # behind the document tabs: a dark, quiet plate with one long shallow panel and an edge
    x,y=grid(BANDW,TABH); q=recess(x,y,6,146,7,23); hh=-1.1*sm(-.4,.4,q)+.7*sm(.9,1.6,q)
    for k in(158,166,174): hh=hh-1.2*sm(1.2,.6,np.abs(x-k-(15-y)*.5))*sm(8.,7.,np.abs(y-15))
    if hasattr(R,'hide'): c=R.hide(x,y)
    else: c=R.metal(hh,x,y)*.62; c=mix(c,c*.72,sm(.6,1.4,q))
    c=mix(c,C(3,3,5),hard(0,1-y)); c=mix(c,R.rim*.42,hard(0,1-np.abs(y-1.5)*2)); c=mix(c,C(3,3,5),hard(0,3-(TABH-y))); c=mix(c,R.rim*.75,hard(0,1-(TABH-y))); return c,np.ones_like(x)
def docTab(R,on=False,hot=False):    # a document's tab, open below. The active one: a plate as the tool bar under it, in a thin frame of the theme's metal; another one: lower, a dark plate in one line
    w,T=60,4; d=2 if on else 5; x,y=grid(w,TABH); v=y-d; n=(TABH-d)*SS; c=np.zeros((*x.shape,3)); a=np.zeros_like(x)
    if on: c0,a0=R.frame(w,TABH+30,T,0,6); f=C(*R.tok['rail']); g=hard(0,np.minimum(np.minimum(x-T,w-T-x),v-T))
    else: c0,a0=plate(R,C(*R.tok['ctl' if hot else 'readOnly'])*(1 if hot else .8),R.face['line']*(.8 if hot else .42),w,TABH,5,top=True); g=0*x
    c[d*SS:]=c0[:n]; a[d*SS:]=a0[:n]
    if on: c=mix(c,f,g*(1-a)); a=np.maximum(a,g)
    else: c=mix(c,C(3,3,5),hard(0,2-(TABH-y))); c=mix(c,R.rim*.75,hard(0,1-(TABH-y)))
    return c,a
def bottom(R):                       # along the window's lower edge: the lower side of the map's frame, from window side to window side (no corners)
    c,a=R.bezel(); n,u,v=R.inset[1]*SS,BL*SS,(BL+BP)*SS; return c[-n:,u:v],a[-n:,u:v]
def draw(name,race,quiet,tint):      # the atlas, skin.txt's lines, the accent's swatch and its tokens
    global TINT
    TINT=tint; R=race(); tok=R.tok; tok.update({k:tuple(int(v) for v in A(*tok[k])) for k in ACCENTED})
    while tok['chip'] in(tok['sel'],tok['selHot']): tok['chip']=tuple(v+2 for v in tok['chip'])     # (a chip is not a selected button: see the check below)
    L=['density 2']+['token %s %d %d %d'%(a,*c) for a,c in tok.items()]; items=[]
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
        m4=(18,16,18,6); P('doc',docTab(R),m4); P('docHot',docTab(R,hot=True),m4); P('docOn',docTab(R,on=True),m4)
        P('tabStrip',band(R),(0,14,0,14),0,1); P('bottomStrip',bottom(R),(0,R.inset[1]//2-1,0,R.inset[1]//2-1),0,1); items.append(('stamp','bottomStrip b',out(*R.crest('b')),(0,)*4,0,0))
    P('title',raised(R,'ctl',h=28,top=True),m)
    for k,o,h in(('check',0,0),('checkHot',0,1),('checkOn',1,0)): P(k,check(R,o,h),(8,)*4); P(k.replace('check','radio'),check(R,o,h,True),(8,)*4)
    P('track',sunk(R,'field',24,8,2.),(4,3,4,3)); P('trackFill',plate(R,R.led*.86,R.led,24,8,2.),(4,3,4,3))
    P('knob',grip(R,'thumb',14,16,False,1),(6,7,6,7)); P('knobHot',grip(R,'thumbHot',14,16,False,1),(6,7,6,7))
    flat=lambda k,w,h: plate(R,tok[k],tok[k],w,h,3.)          # the scroll bars: one color, no line
    P('scrollTrack',plate(R,tok['field'],tok['field'],16,16,2.),(5,)*4)
    for h in('','Hot'): P('handle'+h,flat('thumb'+h,8,24),(3,6,3,6)); P('handleH'+h,flat('thumb'+h,24,8),(6,3,6,3)); P('thumb'+h,flat('thumb'+h,8,24),(3,6,3,6))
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
    P_=np.zeros((at[1]+at[2],W,4),np.uint8)
    for it,X,Y in pos:
        im=it[2]; h,w=im.shape[:2]; P_[Y-pad:Y+h+pad,X-pad:X+w+pad]=np.pad(im,((pad,pad),(pad,pad),(0,0)),'wrap' if it[0]=='tile' else 'edge')
        L.append('%s %s %d %d %d %d'%(it[0],it[1],X,Y,w,h)+('' if it[0]=='stamp' else '  %d %d %d %d  %d %d'%(*it[3],it[4],it[5])))
    own={r for k,r,*_ in items if k in('patch','tile')}; assert tok['sel']!=tok['selHot'] and not {tok['sel'],tok['selHot']}&{c for k,c in tok.items() if k not in('sel','selHot')},name     # (the editor finds a picture by its token's color)
    return P_,L,tuple(int(v) for v in np.clip(R.face['sel'],0,255)),{k:tok[k] for k in ACCENTED}
def build(name,race,quiet,dst):
    os.makedirs(dst,exist_ok=True); base,L,swatch,_=draw(name,race,quiet,None); acc=ACCENTS[name][:1 if quiet else None]; L.append('accent %s %d %d %d'%(acc[0][0],*swatch))
    for i,(n,tint) in enumerate(acc[1:],1):      # another accent: only the pixels that it changes
        o,_,swatch,tok=draw(name,race,quiet,tint); assert (o[...,3]==base[...,3]).all(); m=(o[...,:3]!=base[...,:3]).any(-1)&(base[...,3]>0); d=np.zeros_like(o); d[m]=o[m]; d[m,3]=255
        Image.fromarray(d).save(f'{dst}/accent{i}.png',optimize=True); L.append('accent %s %d %d %d'%(n,*swatch)); L+=['accentToken %d %s %d %d %d'%(i,k,*c) for k,c in tok.items()]
    Image.fromarray(base).save(dst+'/atlas.png'); open(dst+'/skin.txt','w',newline='\n').write('\n'.join(L)); print(dst,base.shape)
# --- the Start screen's wall: calm, one quiet surface with hardly visible large seams ---------
WP=256
WALL=dict(general=(15,15,15),terran=(17,17,24),protoss=(11,13,17),zerg=(20,17,16))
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
