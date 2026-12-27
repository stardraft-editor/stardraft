# Draws the themes' pictures (Dominion, Templar, Swarm) and writes each as a skin folder: atlas.png and skin.txt
# (apps/kit_sdl/skin.h). All of the art is computed here from height fields, noise and light; no game file is read.
# usage: make_themes.py [out folder [theme ...]]   (default: all themes, in skins beside this script; needs numpy and Pillow)
#   <theme>-full: the ornate frames, with accent1.png... for its other accent colors; <theme>-plated: the same skin with quiet frames
import sys, os, functools, colorsys, numpy as np
from PIL import Image
SS=4; D=2                       # working px and output px for each logical px
def C(*c): return np.array(c,float)
# The accent colors that a theme offers, its own first: a name (the editor's: theme.inc, kAccents) and a hue, saturation and lightness factor
ACCENTS=dict(dominion=[('Red',None),('Orange',(24,.58,1.)),('Yellow',(47,.52,.9)),('Green',(140,.38,.95)),('Turquoise',(178,.42,.9)),('Blue',(214,.52,1.)),('Purple',(272,.40,1.05)),('Pink',(328,.42,1.05))],
 templar=[('Blue',None),('Turquoise',(172,.50,.92)),('Green',(130,.38,.95)),('Yellow',(47,.50,.9)),('Orange',(24,.55,.98)),('Red',(4,.50,1.)),('Pink',(328,.40,1.05)),('Purple',(272,.40,1.05))],
 swarm=[('Red',None),('Orange',(34,.60,.95)),('Yellow',(50,.46,.88)),('Green',(84,.40,.9)),('Turquoise',(172,.30,.9)),('Blue',(212,.34,1.)),('Purple',(285,.30,1.)),('Pink',(332,.34,1.03))])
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
BL,BP=72,192                  # a frame's corner, and the part of a side that repeats (a race can have its own: R.bp)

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
STEEL=C(60,61,65); EDGE=C(206,206,210)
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
    N=per(noise(BP,3.2,66,lo=2),x,y); c=mix(c,C(5,5,7),sm(1.5,1.9,d)*sm(3.0,2.5,d)*.75); c=mix(c,EDGE*.62,bump(d,4.5,.32)*.42*k)
    return mix(c,EDGE,sm(.35,.65,d)*sm(1.65,1.35,d)*np.clip(.70+.24*N,.38,1.)*k)
def flush(bezel,inset,floor,line):
    """The frame `bezel` with its steps filled down to the map: a lower, dark lip that ends exactly at the map (which has
    straight edges and is painted over the frame)."""
    def f():
        c,a=bezel(); w=c.shape[0]//SS; TH,TV=inset[:2]; x,y=grid(w,w); d=-cbox(x,y,TH,TV,w-TH,w-TV,0); dx=np.minimum(x,w-x); dy=np.minimum(y,w-y); m=(d<np.where(dy*TH<dx*TV,TV,TH)*.62)&(d>0)&(cbox(x,y,0,0,w,w,13)>1)
        low=floor*(1.12-.62*np.clip(blur((a>.5)*1.,1.1)*1.6,0,1)+.05*per(noise(96,1.6,64,ax=.4),x,y))[...,None]; low=mix(low,line,hard(0,1-d)*.9)      # in the steps' shadow
        return np.where(m[...,None],mix(low,c,np.clip(a,0,1)),c),np.where(m,1.,a)*(d>0)
    return f
def gunFrame(en,base,w,h_,T,orn,cut,quiet,bolts):    # a flat bar, a dark cut and a light line inside
    x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); o=cbox(x,y,0,0,w,h_,cut); N=per(en,x,y); b=-cbox(x,y,T,T,w-T,h_-T,max(1.,cut if orn else cut*.45))
    c=speck(np.broadcast_to(base*(.62 if quiet else .74),(*x.shape,3))*(1+.06*N)[...,None],36,.03,x,y)
    if bolts: d=np.hypot(dx-6.5,dy-6.5); c=mix(c,C(8,8,10),hard(0,2.6-d)); c=mix(c,base*1.5,hard(0,1.7-d))
    c=mix(c,C(6,6,8),hard(0,2-b)); c=mix(c,EDGE*(.5 if quiet else .86),hard(0,1-b)); c=mix(c,C(4,4,5),hard(0,1-o)); return c,hard(0,o)*hard(0,b)

def dominion():                   # gunmetal in steps with a worn bright edge, stripes at the corners, two red lamps, a thin line in the accent
    R=Race(); R.bp=288; thread=A(158,20,16); red=C(214,58,42)
    def stripes(u,v): c=hazard(u,v,2,14); g=c.mean(-1)[...,None]; return (g+(c-g)*.62)*.80         # worn and dusty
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
        pan=np.where(~mid&hor,np.minimum(np.minimum(a-30-(e-3)*.5,58-a-(e-3)*.5),np.minimum(e-2.6,9.4-e)),-9); hh=hh-1.4*sm(-.3,.6,pan)      # the corner's striped panel
        joint=np.where(mid,np.maximum(bump(ph,62,.4),bump(ph,158,.4)),bump(a,60,.4)); hh=hh-.8*joint
        c=mix(gunmetal(hh,alb,x,y,en),stripes(al,np.where(y<w/2,e,TV-e)),sm(.5,1.1,pan)); c=lip(c,d,x,y); c=mix(c,EDGE*.5,bump(q,.2,.3)*.5); c=edge(c,t); m=sm(0,.5,o)*sm(0,.45,d)
        # the thin wire that follows the outline in the dark
        on=np.where(hor,np.where(mid,(ph<8)|(ph>66),a>52),np.where(mid,(ph<18)|((ph>58)&(ph<98)),a>58)); wire=bump(d,-2.2,.42)*on*(np.where(hor,TV,TH)-e>.8)
        c=np.where((d<-.6)[...,None],thread,c); return c,np.maximum(m,np.clip(wire*1.1,0,1)*.95)
    R.inset=(TH,TV,TH,TV); R.bezel=flush(bezel,R.inset,C(26,26,28),C(84,84,88))
    def crest(side):
        w=196; x,y=grid(w,TV); y=y if side=='t' else TV-y; cx=np.abs(x-w/2); N=per(en,x,y); T=np.interp(cx,(0,46,51,72,80,98),(19,19,14.5,14.5,8,8)); sl=np.interp(cx+.2,(0,46,51,72,80,98),(19,19,14.5,14.5,8,8))-np.interp(cx-.2,(0,46,51,72,80,98),(19,19,14.5,14.5,8,8))
        d=np.minimum((T-y)/np.sqrt(1+(sl/.4)**2),97-cx-.0*y); t=np.minimum(d,y); q=np.minimum(np.minimum(40-cx-(9-y)*.5,y-3.6),13.6-y); hh=sm(0,2.4,y)*1.8+sm(0,2.2,d)*1.5-1.8*sm(-.3,.5,q)
        c=gunmetal(hh,np.broadcast_to(STEEL*1.04,(*x.shape,3))*(1+.08*N)[...,None],x,y,en); c=lip(c,d,x,y); c=mix(c,C(4,4,6),sm(.3,.9,q)); lm=np.zeros_like(x)
        for k in(-8,8): m=sm(4.2,3.7,np.abs(x-w/2-k))*sm(1.1,.6,np.abs(y-8.6)); c=mix(c,red,m*.95); lm=np.maximum(lm,m)
        return edge(glow(c,lm,red,1.4,.2),t),sm(0,.5,y)*sm(0,.45,d)*sm(98,97.4,cx)
    R.crest=crest; R.frame=lambda w,h,T,orn,cut,quiet=False: gunFrame(en,STEEL,w,h,T,orn,cut,quiet,False)
    R.shape=lambda x,y,w,h_,r: cbox(x,y,0,0,w,h_,r)
    def base(x,y,u,mid):                         # flat dark armor: one long row of slanted slots; the middle has the worn stripes
        if mid: k=np.abs(u); o=np.minimum(y+2,(92-k-y*.8)/1.28); q=np.minimum(np.minimum(66-k-(TV-y)*.5,y-6.),15.5-y); hh=1.6*sm(0,1.8,o)-1.6*sm(-.3,.6,q)
        else: k=np.minimum(u,576-u); o=9+0*x; q=np.minimum(y-7,14.6-y); q=np.where((k>109)&(k<179),np.minimum(q,1.5-np.abs((u+y*.6)%7-3.5)),-9); hh=-1.5*sm(-.3,.5,q)-1.1*(bump(k,0,.5)+bump(k,101,.5)+bump(k,187,.5)+bump(k,288,.5))
        c=gunmetal(hh,np.broadcast_to(STEEL*.62,(*x.shape,3))*(1+.08*per(en,x,y))[...,None],x,y,en); c=mix(c,stripes(u+400,y),sm(.5,1.,q)) if mid else mix(c,C(4,4,5),sm(.1,.7,q)*.9)
        return mix(c,EDGE*.42,bump(o,.9,.5)*.8) if mid else c,sm(0,.5,o)
    R.base,R.baseW,R.midW,R.ledge=base,576,196,EDGE*.42     # the window's middle is at u=0 or 288: no slot goes under the middle piece
    R.face=dict(line=C(142,142,147),sel=A(214,48,38)); R.led=C(238,214,60); R.steel=C(122,122,127); R.r=2.5
    R.metal=lambda hh,x,y: gunmetal(hh,np.broadcast_to(STEEL,(*x.shape,3))*(1+.08*per(en,x,y))[...,None],x,y,en); R.rim=EDGE
    return R

def templar():
    R=Race(); gold=C(164,140,70); goldL=C(216,200,156); goldD=C(100,80,36); blue=A(50,84,118); cyan=A(52,146,168); cyanL=A(92,208,220)
    R.tok=dict(COMMON,symbol=(230,204,104),accent=(238,216,116),accentBright=(246,230,156),bg=(9,10,12),panel=(16,18,22),ctl=(24,29,36),ctlHot=(34,52,68),ctlDown=(4,7,11),field=(4,5,8),dim=(168,180,190),border=(38,68,86),borderHot=(80,172,190),borderStrong=(56,120,144),
     accentLine=(56,132,160),accentFill=(30,84,118),sel=(16,48,74),selHot=(22,66,98),thumb=(60,94,124),thumbHot=(92,146,176),rowLine=(26,38,48),gripDot=(94,142,168),rowHot=(20,38,52),hot=(24,29,36),rail=(12,13,16),readOnly=(13,15,19),readOnlyLine=(36,54,68),chip=(16,38,54),chipLine=(46,100,126))
    R.follow=('border','borderHot','borderStrong','thumb','thumbHot','rowLine','rowHot','ctlHot','gripDot','readOnlyLine')     # its lines are the accent's too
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
    R.inset=(TH,TV,TH,TV); R.bezel=flush(bezel,R.inset,A(13,20,28),A(40,92,110))
    def crest(side):                             # a yellow handle around a black window with three stones
        w=128; x,y=grid(w,TV); y=y if side=='t' else TV-y; o=rbox(x,y,.3,-9,w-.3,TV-.4,7); win=rbox(x,y,20,5,w-20,TV-5.2,3.4); hh=sm(0,2.4,o)*1.9+sm(0,1.6,-win)*1.
        hh=hh-1.3*bump(np.abs(x-w/2)-54,0,.6); c=lacquer(hh,x,y,x); c=mix(c,C(8,8,4),bump(np.abs(x-w/2)-54,0,.45)*.9); c=edge(c,o,1.1); c=mix(c,C(10,12,8),bump(win,-.3,.5)*.8)
        c=np.where((win>0)[...,None],C(2,4,8),c); c=mix(c,blue,sm(0,.2,win)*sm(1.5,1.3,win)); c=mix(c,cyan,sm(1.3,1.5,win)*sm(2.3,2.1,win)); lm=np.zeros_like(x)
        for k in(-15,0,15): g=rbox(x,y,w/2+k-4.4,8.3,w/2+k+4.4,TV-8.5,1.4); c=mix(c,A(52,140,216),sm(0,.3,g)); c=mix(c,cyanL,sm(0,.3,g)*sm(1.3,1.,g)); lm=np.maximum(lm,sm(0,.4,g))
        return glow(c,lm,A(20,140,200),1.3,.30),sm(0,.5,o)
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
    def base(x,y,u,mid):                         # the frame's yellow plates, but with the blue in a long channel through them; the middle has a wider plate around one long window
        def channel(c,q,k=1.):                   # q: how deep a point is in it
            c=mix(c,C(8,8,4),bump(q,-.3,.5)*.85); c=mix(c,blue*.62,sm(-.1,.2,q)); return mix(c,cyan,bump(q,1.,.42)*.8*k)
        if mid:
            k=np.abs(u); o=(70-k+np.abs(y-11)*-.9)/1.35; w=np.minimum(np.minimum(3.6-np.abs(y-11.5),9),(40-k-np.abs(y-11.5)*.9)/1.35); hh=sm(0,2.2,o)*1.7-1.2*sm(-.4,.6,w)-1.3*bump(k,50,.6)
            c=lacquer(hh,x,y,x); c=mix(c,C(8,8,4),bump(k,50,.45)*.9); c=mix(edge(c,o,1.1),C(250,250,206),bump(o,1.6,.4)*.3); c=channel(c,w); return mix(c,A(52,140,216),sm(1.8,2.3,w)*sm(30,10,k)*.55),sm(0,.5,o)
        k=np.minimum(u,576-u); d=np.full_like(x,99.)           # (the window's middle is at u=0 or 288: the channel is level there)
        for ax,ay,bx,by in((-9,11.5,100,11.5),(100,11.5,104,15.,),(104,15.,184,15.),(184,15.,188,11.5),(188,11.5,300,11.5)):
            t=np.clip(((k-ax)*(bx-ax)+(y-ay)*(by-ay))/((bx-ax)**2+(by-ay)**2),0,1); d=np.minimum(d,np.hypot(k-ax-t*(bx-ax),y-ay-t*(by-ay)))
        q=2.7-d; hh=1.4*sm(.5,2.6,y)+1.4*sm(0,2.2,TV-y)-1.2*sm(-.4,.6,q); sd=np.minimum(np.minimum(np.abs(k-92),np.abs(k-196)),9.); hh=hh-1.3*bump(sd,0,.6)
        c=lacquer(hh,x,y,x); return channel(mix(c,C(8,8,4),bump(sd,0,.45)*.9),q),1+0*x
    R.base,R.baseW,R.midW,R.ledge=base,576,160,goldL*.62
    R.face=dict(line=A(58,102,132),sel=A(88,196,212)); R.led=A(92,196,212); R.steel=A(52,108,136); R.r=3
    def bronze(x,y):                             # behind the document tabs: dark bronze plates, one laid over the next in a stepped seam
        s=np.full_like(x,9.); lo=np.where((x>40)&(x<136),20.,10.); s=y-lo
        for k in(40,136): s=np.where((y>9.5)&(y<20.5)&(np.abs(x-k)<np.abs(s)),x-k,s)
        c=lacquer(-1.2*bump(s,0,.7),x,y,x); g=c.mean(-1)[...,None]; c=(g+(c-g)*.62)*.30; c=mix(c,C(5,6,6),sm(.75,.35,np.abs(s))); return mix(c,gold*.62,bump(s,1.2,.4)*.45)
    R.hide=bronze
    R.metal=lambda hh,x,y: speck(shade(hh,np.broadcast_to(C(38,48,60),(*x.shape,3))*1.,metal=.2,spec=.3,p=20,ao=.5,sc=C(190,220,240)),47,.018,x,y); R.rim=gold
    return R

BANDW,TABH=192,30
def swarm():
    R=Race(); hi=C(198,150,120); midc=C(100,57,41); lo=C(28,13,10); iron=C(56,55,56); thread=A(196,92,66); glow=A(206,92,62)
    R.tok=dict(COMMON,symbol=(230,204,104),accent=(238,216,116),accentBright=(246,230,156),bg=(14,13,13),panel=(24,22,22),ctl=(47,44,44),ctlHot=(70,62,60),ctlDown=(9,7,7),field=(6,5,6),text=(240,237,234),dim=(184,177,173),border=(68,62,60),borderHot=(180,140,122),borderStrong=(136,122,116),
     accentLine=(156,96,74),accentFill=(98,50,38),sel=(50,27,22),selHot=(68,37,30),thumb=(116,92,82),thumbHot=(164,128,112),rowLine=(41,37,36),gripDot=(140,120,112),rowHot=(48,37,34),hot=(47,44,44),rail=(18,16,16),readOnly=(18,16,16),readOnlyLine=(54,49,47),chip=(46,31,27),chipLine=(114,80,68),chipDim=(32,28,27),faint=(122,114,110))
    R.panel=surface(R.tok['panel'],.03); R.rail=surface(R.tok['rail'],.03); R.menu=R.rail; R.bg=surface(R.tok['bg'],.03); R.ground=surface((7,6,6),.03)
    en=noise(192,2.6,55,lo=1); eg=noise(96,1.6,56,lo=3); eb=noise(192,3.,57,lo=9); TV,TH=25,19
    def wet(hh,alb,x,y,spec=.55): return shade(hh,alb,metal=.05,spec=spec,p=40,ao=.7,sc=C(255,224,206))
    def flesh(t,x,y):                            # brown to rose with the light, dark red patches
        G=per(eg,x,y); a=mix(np.broadcast_to(lo,(*x.shape,3)),midc,sm(.05,.55,t)); a=mix(a,hi,sm(.55,1.05,t)); a=a*(.88+.05*G)[...,None]; a=mix(a,C(88,24,16),sm(.3,1.5,per(eb,x,y))*.4); return mix(a,lo*.7,sm(1.3,2.4,G)*.35)
    class Skin_:                                 # what grows over the rail: heights, colors and what is covered
        def __init__(S,x,y): S.x,S.y=x,y; S.h=np.zeros_like(x); S.a=np.zeros((*x.shape,3)); S.m=np.zeros(x.shape,bool); S.hole=np.zeros_like(x); S.lit=np.zeros_like(x)
        def strand(S,u,v,c0,rad,rib=0.,lift=0.,lean=1.6,where=True,pitch=3.):   # along u at v=c0(u), as thick as rad(u); rib(u): 0 smooth, 1 ribbed
            f=lambda g,t: g(t) if callable(g) else np.full_like(t,float(g))
            c=f(c0,u); sl=(f(c0,u+.5)-f(c0,u-.5)); rr=np.maximum(f(rad,u),.05); d=(v-c)/np.sqrt(1+sl*sl)/rr; H=np.sqrt(np.clip(1-d*d,0,1)); k=f(rib,u)
            w=.5+.5*np.cos((u+lean*d+sl*(v-c)*.5)*2*np.pi/pitch); w=w**.7; h=H*rr*.80+lift-k*(1-w)*1.15*sm(.0,.5,H); t=.06+.62*H-.26*d+k*(.34*w-.30)
            m=(np.abs(d)<1)&(h>S.h)&where; S.h=np.where(m,h,S.h); S.a=np.where(m[...,None],flesh(t,S.x,S.y),S.a); S.m|=m
        def pore(S,d,r,lit=False): S.h=S.h+.9*bump(d,r+.8,.7)*S.m-2.6*sm(r+.3,r-.6,d)*S.m; S.hole=np.maximum(S.hole,sm(r+.3,r-.4,d)*S.m); S.lit=np.maximum(S.lit,lit*np.exp(-(d/(r*.5))**2)*S.m)       # lit: a dim light deep in it
        def color(S,spec=.55):
            c=wet(S.h+S.m*.22*per(eb,S.x,S.y),S.a,S.x,S.y,spec); return speck(mix(mix(c,C(6,4,4),S.hole*.96),glow,S.lit*.85),58,.018,S.x,S.y)
    def tube_rail(e2,x,y,T):                     # a dark rail under the flesh: two thin, dull lines, the one at the map in the accent with a faint shine beside it
        c=mix(np.broadcast_to(C(40,34,32),(*x.shape,3)),C(13,10,10),sm(0,T*.8,e2)); N=per(en,x,y); L=np.clip(.62+.22*N,.3,1)
        c=mix(c,thread,np.exp(-np.maximum(e2-1,0)/3.4)*.42*L); c=mix(c,thread,hard(0,1-e2)*(.55+.45*L)); c=mix(c,C(86,77,73),bump(e2,6.2,.4)*L*.8); return mix(c,C(3,3,4),bump(e2,3.2,.6)*.6)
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
        for px,py,pr in((-13,8.8,2.2),(0,10.4,3.),(13,9.2,2.)): S.pore(np.hypot(u-px,(y-py)*1.15),pr,True)
        return S.color(.45),blur(np.pad(S.m*1.,0),.2)*sm(0,.4,y)
    R.crest=crest
    def frame(w,h_,T,orn,cut,quiet=False):
        x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); hor=dy<dx; al=np.where(hor,x,y); e=np.minimum(dx,dy); o=rbox(x,y,.2,.2,w-.2,h_-.2,cut); ins=rbox(x,y,T,T,w-T,h_-T,cut*.6); t=np.minimum(o,-ins); N=per(en,x,y)
        c=np.broadcast_to(C(34,31,31),(*x.shape,3))*1.; c=mix(c,C(5,4,4),hard(0,2+ins)); c=mix(c,C(132,118,111)*.55 if quiet else mix(C(100,88,83),thread,.5),hard(0,1+ins)); c=mix(c,C(4,3,3),hard(0,1-o)); a=hard(0,o)*hard(0,-ins)
        if T>=4 and not quiet:
            q=al-24; S=Skin_(x,y); f=2*np.pi/48; S.strand(q,e,lambda t: T*.44+T*.10*np.sin(f*t),lambda t: T*.26+T*.13*np.sin(f*t+1.2),lambda t: sm(-.3,.3,np.sin(f*t+4.4)),.8,1.2); S.strand(q,e,lambda t: T*.46+T*.24*np.sin(f*t+2.6),.75,0,2.2)
            if orn:
                d=np.hypot(dx-5.8,dy-5.8)/(6.+.3*N); H=np.sqrt(np.clip(1-d*d,0,1)); h=H*4.2+1.4; m=(d<1)&(h>S.h); S.h=np.where(m,h,S.h); S.a=np.where(m[...,None],flesh(.2+.66*H,x,y),S.a); S.m|=m
                S.pore(np.hypot(dx-5.2,dy-5.2),1.5)
            k=np.clip(blur(S.m*1.,.2)*1.15,0,1)*sm(0,.4,o); c=mix(c,S.color(.35),k); a=np.maximum(a,k)
        return c,a
    R.frame=frame
    R.shape=lambda x,y,w,h_,r: rbox(x,y,0,0,w,h_,r)
    def base(x,y,u,mid):                         # the frame's flesh, but as a low, closed bed: a ribbed cord on top, smooth muscle under it, thin sinews over both; the middle swells around one long slit
        S=Skin_(x,y); f=2*np.pi/192
        if mid:
            b=lambda t: np.clip(1-(np.abs(t)/84)**2.4,0,1)**.7; S.strand(u,y,lambda t: 13+.6*np.sin(t/19),lambda t: 12.6*b(t)+.05,lambda t: .75*sm(38,48,np.abs(t))*sm(74,64,np.abs(t)),2.4,pitch=4.5)
            for v,g in((5.5,1),(19.5,-1)): S.strand(u,y,lambda t: v+g*1.6*np.cos(t/24),lambda t: 1.5*np.clip((66-np.abs(t))/24,0,1)**.6,0,9.)
            d=(np.abs(y-12.6)-2.6*np.sqrt(np.clip(1-(u/31)**2,0,1))); q=np.where(np.abs(u)<31,-d,-9.); S.h=S.h+1.1*bump(d,.9,.8)*sm(33,26,np.abs(u))-2.4*sm(-.4,.8,q); S.hole=sm(-.2,.7,q); S.lit=.5*np.exp(-((y-12.6)/.9)**2)*sm(26,6,np.abs(u)); return S.color(.42),blur(S.m*1.,.2)
        S.strand(u,y,lambda t: 17.6+1.1*np.sin(f*t+1.),lambda t: 7.6+1.*np.sin(2*f*t+.4),0,1.); S.strand(u,y,lambda t: 6.4+1.2*np.sin(f*t+3.6),lambda t: 4.9+.9*np.sin(2*f*t+2.2),lambda t: sm(-.5,.1,np.sin(f*t+.3)),1.4,pitch=4.8)
        S.strand(u,y,lambda t: 12.6+5.4*np.sin(f*t+5.),lambda t: 1.3+.4*np.sin(2*f*t),0,5.4); S.strand(u,y,lambda t: 14.+6.*np.sin(f*t+2.2),lambda t: .9+.2*np.sin(3*f*t),0,6.)
        c=S.color(.42); k=np.clip(blur(S.m*1.,.2)*1.15,0,1); return mix(np.broadcast_to(C(13,9,8),c.shape),c,k),1+0*x
    R.base,R.baseW,R.midW,R.ledge=base,192,176,C(74,50,42)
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
def bottom(R,mid=False):             # along the window's lower edge: a low plinth (R.base) of the material of the map's frame, straight on top, with a layout of its own; mid: its middle piece
    n=R.midW if mid else R.baseW; h=R.inset[1]; p=0 if mid else 96; x,y=grid(n+2*p,h); u=x-n/2 if mid else (x-p)%n; c,a=R.base(x,y,u,mid)      # (drawn wider, so that the light goes on over the repeat)
    c=mix(c,C(3,3,4),sm(h-3,h,y)*.6); c=mix(c,R.ledge,hard(0,1-np.abs(y-1.5)*2)); c=mix(c,C(3,3,4),hard(0,1-y)); k=slice(p*SS,(p+n)*SS); return c[:,k],(a*np.ones_like(x))[:,k]
def draw(name,race,quiet,tint):      # the atlas, skin.txt's lines, the accent's swatch and its tokens
    global TINT,BP
    TINT=tint; R=race(); BP=getattr(R,'bp',192); tok=R.tok; follow=ACCENTED+getattr(R,'follow',()); tok.update({k:tuple(int(v) for v in A(*tok[k])) for k in follow})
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
        P('tabStrip',band(R),(0,14,0,14),0,1); P('bottomStrip',bottom(R),(0,R.inset[1]//2-1,0,R.inset[1]//2-1),0,1); items.append(('stamp','bottomStrip b',out(*bottom(R,True)),(0,)*4,0,0))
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
    return P_,L,tuple(int(v) for v in np.clip(R.face['sel'],0,255)),{k:tok[k] for k in follow}
def build(name,quiet,dst,pics):          # pics: what draw made for each accent
    os.makedirs(dst,exist_ok=True); base,L,swatch,_=pics[0]; acc=ACCENTS[name][:1 if quiet else None]; L.append('accent %s %d %d %d'%(acc[0][0],*swatch))
    for i,(n,_) in enumerate(acc[1:],1):      # another accent: only the pixels that it changes
        o,_,swatch,tok=pics[i]; assert (o[...,3]==base[...,3]).all(); m=(o[...,:3]!=base[...,:3]).any(-1)&(base[...,3]>0); d=np.zeros_like(o); d[m]=o[m]; d[m,3]=255
        Image.fromarray(d).save(f'{dst}/accent{i}.png',optimize=True); L.append('accent %s %d %d %d'%(n,*swatch)); L+=['accentToken %d %s %d %d %d'%(i,k,*c) for k,c in tok.items()]
    Image.fromarray(base).save(dst+'/atlas.png'); open(dst+'/skin.txt','w',newline='\n').write('\n'.join(L)); print(dst,base.shape)
# --- the Start screen's wall: calm, one quiet surface with hardly visible large seams ---------
WP=256
WALL=dict(dominion=(19,19,20),templar=(11,13,17),swarm=(20,17,16))
def wall(name):
    x,y=grid(WP,WP); big=per(noise(256,3.4,301,lo=1),x,y); fine=per(noise(128,.4,300),x,y); c=np.broadcast_to(C(*WALL[name]),(*x.shape,3))
    if name=='swarm': f=per(noise(256,5.,303,lo=2),x,y); q=.10*big+.10*np.tanh(f)-.16*np.exp(-(f/.10)**2)
    else:
        d=np.minimum(np.minimum(x,WP-x),np.minimum(y,WP-y)) if name!='templar' else np.abs(rbox(x,y,10,10,WP-10,WP-10,40))
        q=.05*big-.30*bump(d,0,.8)+.12*bump(d,1.9,.7)
    return np.clip(c*(1+q+.025*fine)[...,None],0,255)
THEMES=dict(dominion=dominion,templar=templar,swarm=swarm)
if __name__=='__main__':
    from concurrent.futures import ProcessPoolExecutor as E
    base=sys.argv[1] if len(sys.argv)>1 else os.path.join(os.path.dirname(os.path.abspath(__file__)),'skins')
    only=sys.argv[2:] or list(THEMES)
    with E(min(8,os.cpu_count() or 4)) as ex:
        jobs=[(n,q,[ex.submit(draw,n,THEMES[n],q,t) for _,t in ACCENTS[n][:1 if q else None]]) for q in(False,True) for n in only]
        for n,q,f in jobs: build(n,q,f'{base}/{n}-{"plated" if q else "full"}',[p.result() for p in f])
