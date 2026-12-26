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
    return R

def terran():
    R=Race(); slate=C(76,79,86); lit=C(206,206,210); red=C(255,30,14)
    R.tok=dict(COMMON,bg=(17,18,23),panel=(26,27,34),ctl=(50,52,61),ctlHot=(70,73,85),ctlDown=(2,2,24),field=(4,5,12),dim=(172,176,188),border=(66,70,88),borderHot=(130,146,220),borderStrong=(140,146,180),
     accentLine=(66,86,214),accentFill=(34,48,170),sel=(10,14,62),selHot=(16,23,88),thumb=(104,108,128),thumbHot=(150,156,190),rowLine=(40,42,54),gripDot=(126,130,150),rowHot=(36,40,62),hot=(50,52,61),rail=(20,21,27))
    R.panel=surface(R.tok['panel'],.03); R.rail=surface(R.tok['rail'],.03); R.menu=R.rail; R.bg=surface(R.tok['bg'],.03); R.ground=surface((9,10,14),.03)
    en=noise(96,1.4,35,ax=.2)
    def metal(hh,alb,x,y,ao=.6,spec=.32): return speck(tone(shade(hh,alb,metal=.38,spec=spec,p=34,ao=ao,sc=C(225,222,235)),C(56,58,67),C(152,149,148)),36,.06,x,y)
    def lamp(c,d,r): m=sm(r+.3,r-.3,d); c=mix(c,C(255,40,20),m); c=mix(c,C(255,190,160),sm(r*.6,0,d)*.7); return c,m
    TV,TH=22,16
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); T=np.where(hor,TV,TH); e2=contour(w,TV,TH,((0,22),(68,22),(72,17.6),(176,17.6),(181,21.4),(226,21.4),(231,17.6),(264,17.6)),((0,16),(66,16),(70,13.4),(150,13.4),(154,16),(216,16),(220,13.4),(264,13.4)),30); N=per(en,x,y); alb=np.broadcast_to(slate,(*x.shape,3))*(1+.07*N)[...,None]
        hh=np.full_like(x,2.); o=cbox(x,y,0,0,w,w,12)
        H=hor; up=H&(e<13); hh=np.where(up,.2,hh); alb=np.where(up[...,None],C(20,22,38)*(1+.1*N)[...,None],alb)      # the recess behind the blocks
        def block(x0,x1,t,b,sl):                                   # a plate with slanted ends
            return np.minimum(np.minimum(ph-x0-(b-e)*sl,x1-ph-(b-e)*sl),np.minimum(e-t,b-e))
        k=block(6,86,1.5,13.4,.8); kk=k>0; key=np.abs((ph-46+80)%20-10)
        kh=1.2+sm(0,1.6,k)*2.2-1.6*sm(8.4,9.4,e); kh=kh-1.7*bump(key,0,.6)*sm(8.8,8.4,e); hh=np.where(H&mid&kk,kh,hh); alb=np.where((H&mid&kk)[...,None],slate*(1.22-.35*sm(8.6,9.2,e))[...,None],alb)
        m=H&mid&(ph>90)&(ph<112)&(e>5)&(e<12.6); hh=np.where(m,.4-.9*dome(np.hypot(((ph)%3)-1.5,(e%3)-1.5),1.1),hh)
        q=block(114,150,2.2,13.,.75); hh=np.where(H&mid&(q>0),1.+sm(0,1.,q)*2.6-sm(1.6,2.4,q)*3.2,hh); inside=H&mid&(q>2.4); alb=np.where((H&mid&(q>0))[...,None],np.where(inside[...,None],C(10,11,20),C(150,144,146)),alb)
        for c0,r0 in((4.6,2.1),(9.4,2.3)):                             # ribbed hoses
            d=np.abs(e-c0); h1=H&mid&(ph>152)&(ph<190)&(d<r0); rb=np.sqrt(np.clip(1-(d/r0)**2,0,1))*r0*1.1+.55*np.cos(ph*np.pi/1.5); hh=np.where(h1,rb+.6,hh); alb=np.where(h1[...,None],C(140,132,126),alb)
        # the sides: a channel with lit slots and a striped panel
        V=~hor; hh=hh-1.2*bump(e,4.,.5)*V-1.2*bump(e,11.5,.5)*V
        for c_ in(20,28,36,44): sl=sm(2.2,1.4,np.abs(ph-c_))*sm(3.2,2.6,np.abs(e-7.8))*V*mid; hh=hh-2.*sl; alb=mix(alb,C(200,196,206),sm(1.1,.4,np.abs(ph-c_-1.9))*sm(3.2,2.6,np.abs(e-7.8))*V*mid*.8)
        hz=sm(0,.6,np.minimum(np.minimum(ph-84,140-ph)-np.abs(e-7.8)*.6,3.2-np.abs(e-7.8)))*V*mid; hh=hh-1.6*hz
        # the corners: a chamfered block with two striped panels
        ca=sm(0,1.,66-a-np.maximum(8-e,0)*.8*hor)*~mid; hh=np.where(~mid,np.where(ca>0,sm(0,2.2,np.minimum(np.minimum(o,66-a),e2))*3.4,hh),hh); alb=mix(alb,slate*1.02,(~mid)*ca)
        pan=np.where(hor,np.minimum(np.minimum(a-22-(e-4)*.5,62-a-(e-4)*.5),np.minimum(e-3.6,15.4-e)),np.minimum(np.minimum(a-26,62-a),np.minimum(e-3.2,11.6-e)))*np.where(~mid,1,-1.); pan=np.where(mid,-1,pan); hh=hh-2.2*sm(-.3,.6,pan)
        for bx,by in((9,9),): d=np.hypot(dx-bx,dy-by); hh=hh+1.5*dome(d,2.6)-1.*bump(d,3.3,.55)
        c=metal(hh,alb,x,y)
        ha=hazard(np.where(hor,al,al),np.where(hor,np.where(y<w/2,e,TV-e),e),2,14); c=mix(c,ha,np.maximum(sm(.6,1.2,pan),hz*.98))
        c=lip(c,e2,x,y)
        c=mix(c,lit,bump(pan,.35,.35)*(np.where(hor,e,e)>9)*.6)
        lm=np.zeros_like(x)
        for c_ in(127,137): c,m=lamp(c,np.where(H&mid,np.hypot(ph-c_,e-8.6),99.),1.7); lm=np.maximum(lm,m)
        for c_ in(20,26,60,72): m=sm(1.9,1.3,np.abs(ph-c_))*sm(1.,.5,np.abs(e-3.2))*H*mid; c=mix(c,red,m); lm=np.maximum(lm,m)
        c=glow(c,lm,red,1.7,.5); t=np.minimum(o,e2); return edge(c,t),sm(0,.5,o)*sm(0,.4,e2)
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):
        w=212; x,y=grid(w,TV); y=y if side=='t' else TV-y; cx=np.abs(x-w/2); ed=np.minimum(np.minimum(y,TV-y),(w/2-1-cx-(TV-y)*.8)/1.28); N=per(en,x,y); hh=sm(0,2.2,ed)*3.4
        p=np.minimum(np.minimum(cx-34-(y-4)*-.35,82-cx-(y-4)*-.35-3),np.minimum(y-3.6,15.4-y)); hh=hh-2.2*sm(-.3,.6,p)
        q=np.minimum(28-cx-(14.6-y)*.7+4,np.minimum(y-2.6,15.6-y)); hh=hh+sm(0,.9,q)*1.6-sm(1.6,2.4,q)*3.4; alb=np.broadcast_to(slate*1.06,(*x.shape,3))*(1+.07*N)[...,None]; alb=mix(alb,C(158,152,154),sm(0,.4,q)*sm(2.2,1.7,q)); alb=mix(alb,C(8,9,18),sm(1.8,2.3,q))
        c=metal(hh,alb,x,y); c=mix(c,hazard(x,y,2,15,3),sm(.6,1.2,p)); c=mix(c,lit,bump(p,.35,.35)*(y>9)*.6); lm=np.zeros_like(x)
        for k in(-12,0,12): c,m=lamp(c,np.hypot(x-w/2-k,y-9.4),2.2); lm=np.maximum(lm,m)
        c=glow(c,lm,red,2.,.55); return edge(c,ed),sm(0,.5,ed)
    R.crest=crest
    R.frame=lambda w,h,T,orn,cut,quiet=False: gunFrame(en,slate,w,h,T,orn,cut,quiet,bool(orn))
    R.shape=lambda x,y,w,h_,r: cbox(x,y,0,0,w,h_,r)
    R.face=dict(line=C(150,150,168),sel=C(150,178,255)); R.led=C(255,226,60); R.steel=C(116,118,142); R.r=3
    return R

def protoss():
    R=Race(); gold=C(178,182,58); goldL=C(228,230,160); goldD=C(112,108,30); blue=C(48,92,138); cyan=C(38,166,196); cyanL=C(60,240,255)
    R.tok=dict(COMMON,bg=(7,8,10),panel=(14,16,20),ctl=(20,26,34),ctlHot=(24,50,72),ctlDown=(3,6,11),field=(2,3,6),dim=(166,182,194),border=(30,72,98),borderHot=(60,196,220),borderStrong=(44,132,164),
     accentLine=(38,150,190),accentFill=(22,96,146),sel=(10,54,92),selHot=(14,74,122),thumb=(52,98,142),thumbHot=(84,156,198),rowLine=(22,38,50),gripDot=(86,150,184),rowHot=(16,38,56),hot=(20,26,34),rail=(10,11,14),readOnly=(11,13,17),readOnlyLine=(30,54,72),chip=(10,38,60),chipLine=(34,108,146))
    R.panel=surface(R.tok['panel'],.02); R.rail=surface(R.tok['rail'],.02); R.menu=R.rail; R.bg=surface(R.tok['bg'],.02); R.ground=surface((4,5,8),.02)
    en=noise(96,2.,45,lo=1); sheen=noise(192,3.4,46,ay=.5,lo=1); TV,TH=22,17
    def lacquer(hh,x,y,u):                       # smooth yellow plates: wide soft lights along the plate (u), a few dark pits
        g=np.clip(.42+.20*per(sheen,x,y)+.20*np.sin(u*2*np.pi/96+.6),0,1); alb=mix(np.broadcast_to(gold*.86,(*x.shape,3)),goldL*.98,sm(.45,1.,g)); alb=mix(alb,goldD*1.15,sm(.32,0.,g)*.75)
        n=192; r=np.random.default_rng(49); pit=np.zeros_like(x)
        for px,py,pr in zip(r.random(26)*n,r.random(26)*n,.5+r.random(26)*.7):
            d=np.hypot((x-px+n/2)%n-n/2,(y-py+n/2)%n-n/2); pit=np.maximum(pit,sm(pr*2.4,pr*.2,d))
        c=shade(hh,mix(alb,goldD*.6,pit*.6),metal=.12,spec=.30,p=18,ao=.35,sc=C(255,255,214)); return speck(c,47,.018,x,y)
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
    R.face=dict(line=C(48,104,146),sel=C(60,226,244)); R.led=C(40,206,228); R.steel=C(42,118,156); R.r=3
    return R

def zerg():
    R=Race(); hi=C(212,158,122); midc=C(108,56,35); lo=C(30,11,8)
    R.tok=dict(COMMON,bg=(12,10,10),panel=(24,18,17),ctl=(47,40,39),ctlHot=(76,56,50),ctlDown=(6,4,5),field=(3,3,4),text=(240,236,232),dim=(192,178,170),border=(74,58,53),borderHot=(200,132,104),borderStrong=(150,108,90),
     accentLine=(188,92,60),accentFill=(122,44,26),sel=(66,20,11),selHot=(94,32,18),thumb=(138,78,56),thumbHot=(192,120,90),rowLine=(42,32,29),gripDot=(164,108,86),rowHot=(54,31,25),hot=(47,40,39),rail=(18,14,14),readOnly=(18,14,14),readOnlyLine=(56,44,40),chip=(54,26,18),chipLine=(128,72,52),chipDim=(34,26,24),faint=(126,110,104))
    R.panel=surface(R.tok['panel'],.03); R.rail=surface(R.tok['rail'],.03); R.menu=R.rail; R.bg=surface(R.tok['bg'],.03); R.ground=surface((7,5,5),.03)
    en=noise(192,2.6,55,lo=1); eg=noise(96,1.6,56,lo=3); eb=noise(192,3.,57,lo=9); TV,TH=25,19
    def wet(hh,alb,x,y,spec=.55): return shade(hh,alb,metal=.05,spec=spec,p=40,ao=.7,sc=C(255,224,206))
    def flesh(t,x,y):                            # brown to rose with the light, dark red patches
        G=per(eg,x,y); a=mix(np.broadcast_to(lo,(*x.shape,3)),midc,sm(.05,.55,t)); a=mix(a,hi,sm(.55,1.05,t)); a=a*(.88+.05*G)[...,None]; a=mix(a,C(104,16,10),sm(.3,1.5,per(eb,x,y))*.6); return mix(a,lo*.7,sm(1.3,2.4,G)*.35)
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
    def tube_rail(e2,x,y,T):                     # the gray rail under the flesh: two thin light lines
        c=mix(np.broadcast_to(C(40,40,42),(*x.shape,3)),C(12,12,13),sm(0,T*.8,e2)); N=per(en,x,y); L=np.clip(.62+.22*N,.3,1)
        c=mix(c,C(168,168,172),bump(e2,2.,.42)*L); c=mix(c,C(118,118,122),bump(e2,6.2,.4)*L*.8); return mix(c,C(3,3,4),bump(e2,3.2,.6)*.6)
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); T=np.where(hor,TV,TH)*1.; k_=np.where(hor,1.,.80); s_=2*np.pi/BP; q=(al-BL); v=e/k_; S=Skin_(x,y)
        bell=lambda t,c,wd: np.exp(-((((t-c+96)%192)-96)/wd)**2)
        c1=lambda t: 9.6+1.7*np.sin(s_*t+.4)+1.0*np.sin(2*s_*t+1.7); c2=lambda t: 11.5+4.9*np.sin(s_*t+2.5)+1.3*np.sin(3*s_*t+.4); c3=lambda t: 9.+5.6*np.sin(2*s_*t+5.4)
        r1=lambda t: 3.0+5.6*bell(t,104,27)+5.2*bell(t,18,22)+2.2*bell(t,60,12); r2=lambda t: 1.5+3.0*bell(t,56,16)+2.6*bell(t,160,15)
        rib1=lambda t: np.clip(sm(.35,.6,bell(t,72,15))+sm(.35,.6,bell(t,142,20))+sm(.4,.6,bell(t,188,9)),0,1); rib2=lambda t: np.clip(sm(.3,.6,bell(t,56,15))+sm(.3,.6,bell(t,160,14)),0,1)
        S.strand(q,v,c2,r2,rib2,.6,2.2); S.strand(q,v,c1,r1,rib1,1.6); S.strand(q,v,c3,lambda t: 1.0+.5*np.sin(3*s_*t),0,4.2)
        S.strand(q,v,lambda t: 12.2+3.4*np.sin(s_*t+3.9),lambda t: .9+.5*bell(t,120,40),0,4.8)
        for p0,p1,sg in((36,44,1),(126,119,-1),(168,176,1)):                       # short legs that reach over the rail's lines
            f=np.clip((v-12)/(TV-2.5-12),0,1); S.strand(v,((q-p0+96)%192)-96,lambda t: (p1-p0)*np.clip((t-12)/10.5,0,1)**1.4,lambda t: 1.7*np.clip(1-(t-11)/11.8,0,1)**.8,0,1.5,where=mid&(v>11))
        for px,py,pr in((95,8.4,1.7),(103,10.,2.6),(111,8.6,2.0),(14,9.6,2.3),(22,8.2,1.5)): S.pore(np.hypot(((ph-px+96)%192)-96,(v-py)*1.15),pr)
        # the corner: a knot where the strands meet, two thick ribbed ones out of it
        ln=np.hypot(dx-13,dy-14); an=np.arctan2(dy-14,dx-13); d=ln/(13.4+1.2*np.cos(3*an+1.)+.5*per(en,x,y)); H=np.sqrt(np.clip(1-d*d,0,1)); h=H*8+2.6; m=(d<1)&(h>S.h)
        S.h=np.where(m,h,S.h); S.a=np.where(m[...,None],flesh(.18+.66*H-.12*np.sin(an),x,y),S.a); S.m|=m; S.strand(an*13,ln,lambda t: 10.4+0*t,1.5,1,5.6,1.,where=ln<14); S.strand(dx-dy,dx+dy-27,lambda t: 3.6*np.sin(t/6.),1.3,0,9.,where=ln<13)
        for px,py,pr in((10,10.5,2.7),(16.4,11.,1.9),(11.6,16.8,1.9),(17.,16.6,1.3)): S.pore(np.hypot(dx-px,dy-py),pr)
        e2=T-e; solid=blur(S.m*1.,.2); under=np.exp(-np.clip(blur(S.m*1.,1.6),0,1)*1.3)[...,None]; back=edge(tube_rail(e2*np.where(hor,1.,1.15),x,y,T),np.minimum(e2,rbox(x,y,0,0,w,w,7)))*under
        o=rbox(x,y,.2,.2,w-.2,w-.2,9); return mix(back,edge(S.color(),np.minimum(e2,np.where(S.m,9,0))),np.clip(solid*1.15,0,1)),np.maximum(sm(0,.5,o)*(e>1.6),solid)*sm(0,.4,e2)
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):
        w=190; x,y=grid(w,TV); y=y if side=='t' else TV-y; u=x-w/2; S=Skin_(x,y); b=lambda t,c,wd: np.exp(-((t-c)/wd)**2)
        body=lambda t: np.maximum(9.*np.exp(-(np.abs(t)/44)**2.6)+3.4*np.exp(-(np.abs(t)/76)**6)*np.clip((93-np.abs(t))/22,0,1)**.6,.05)
        S.strand(u,y,lambda t: 11.2+1.2*np.sin(t/17),body,lambda t: sm(.3,.7,b(np.abs(t),57,17)),1.); S.strand(u,y,lambda t: 12+5.*np.sin(t/21+1.),lambda t: 1.4*np.clip((86-np.abs(t))/20,0,1)**.6,0,7.9); S.strand(u,y,lambda t: 9.5+5.*np.sin(t/16+3.6),lambda t: 1.1*np.clip((80-np.abs(t))/20,0,1)**.6,0,8.3)
        for px,py,pr in((-20,10.4,1.8),(-11,8.8,2.6),(0,10.6,3.3),(12,8.8,2.4),(20,11.4,1.6)): S.pore(np.hypot(u-px,(y-py)*1.15),pr)
        return S.color(),blur(np.pad(S.m*1.,0),.2)*sm(0,.4,y)
    R.crest=crest
    def frame(w,h_,T,orn,cut,quiet=False):
        x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); hor=dy<dx; al=np.where(hor,x,y); e=np.minimum(dx,dy); o=rbox(x,y,.2,.2,w-.2,h_-.2,cut); ins=rbox(x,y,T,T,w-T,h_-T,cut*.6); t=np.minimum(o,-ins); N=per(en,x,y)
        c=np.broadcast_to(C(34,31,31),(*x.shape,3))*1.; c=mix(c,C(5,4,4),hard(0,2+ins)); c=mix(c,C(160,142,134)*(.55 if quiet else .8),hard(0,1+ins)); c=mix(c,C(4,3,3),hard(0,1-o)); a=hard(0,o)*hard(0,-ins)
        if T>=4 and not quiet:
            q=al-24; S=Skin_(x,y); f=2*np.pi/48; S.strand(q,e,lambda t: T*.44+T*.10*np.sin(f*t),lambda t: T*.26+T*.13*np.sin(f*t+1.2),lambda t: sm(-.3,.3,np.sin(f*t+4.4)),.8,1.2); S.strand(q,e,lambda t: T*.46+T*.24*np.sin(f*t+2.6),.75,0,2.2)
            if orn:
                d=np.hypot(dx-5.8,dy-5.8)/(6.+.3*N); H=np.sqrt(np.clip(1-d*d,0,1)); h=H*4.2+1.4; m=(d<1)&(h>S.h); S.h=np.where(m,h,S.h); S.a=np.where(m[...,None],flesh(.2+.66*H,x,y),S.a); S.m|=m
                S.pore(np.hypot(dx-5.2,dy-5.2),1.5); S.pore(np.hypot(dx-8.4,dy-7.),.9)
            k=np.clip(blur(S.m*1.,.2)*1.15,0,1)*sm(0,.4,o); c=mix(c,S.color(.45),k); a=np.maximum(a,k)
        return c,a
    R.frame=frame
    R.shape=lambda x,y,w,h_,r: rbox(x,y,0,0,w,h_,r)
    R.face=dict(line=C(140,126,120),sel=C(232,140,104)); R.led=C(255,176,60); R.steel=C(130,104,94); R.r=3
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
    P('doc',raised(R,'readOnly',h=30,top=True),m); P('docHot',raised(R,'ctl',h=30,top=True),m); P('docOn',raised(R,'ctl',h=30,top=True,hot=True),m)
    P('title',raised(R,'ctl',h=28,top=True),m)
    for k,o,h in(('check',0,0),('checkHot',0,1),('checkOn',1,0)): P(k,check(R,o,h),(8,)*4); P(k.replace('check','radio'),check(R,o,h,True),(8,)*4)
    P('track',sunk(R,'field',24,8,2.),(4,3,4,3)); P('trackFill',plate(R,R.led*.86,R.led,24,8,2.),(4,3,4,3))
    P('knob',grip(R,'thumb',14,16,False,1),(6,7,6,7)); P('knobHot',grip(R,'thumbHot',14,16,False,1),(6,7,6,7))
    P('scrollTrack',plate(R,C(*tok['field']),C(*tok['field']),16,16,2.),(5,)*4)
    P('handle',grip(R,'thumb',12,30,True,0),(4,12,4,12)); P('handleHot',grip(R,'thumbHot',12,30,True,0),(4,12,4,12)); P('handleH',grip(R,'thumb',30,12,False,0),(12,4,12,4)); P('handleHHot',grip(R,'thumbHot',30,12,False,0),(12,4,12,4))
    P('thumb',grip(R,'thumb',12,24,True,0),(4,6,4,6)); P('thumbHot',grip(R,'thumbHot',12,24,True,0),(4,6,4,6))
    P('barTop',strip(R,44,False,True),(4,4,4,4)); P('barStatus',strip(R,24,True,False),(4,4,4,4))
    q=strip(R,60,False,True); P('barRail',(q[0].transpose(1,0,2),q[1].T),(4,4,4,4))
    pl=24
    if quiet: P('panelFrame',R.frame(48+2*pl,48+2*pl,3,0,5,True),(pl,)*4,1,0)
    else: P('panelFrame',R.frame(48+2*pl,48+2*pl,6,14,7),(pl,)*4,3,0)
    P('popup',R.frame(48+2*pl,48+2*pl,3,0,4),(pl,)*4,0,0); P('floatFrame',R.frame(48+2*pl,48+2*pl,4,0 if quiet else 10,5),(pl,)*4,0 if quiet else 2,0)
    if not quiet:
        P('bezel',R.bezel(),(BL,)*4,0,0); L.append('inset bezel %d %d %d %d'%R.inset)
        for s in 'tb': items.append(('stamp','bezel '+s,out(*R.crest(s)),(0,)*4,0,0))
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
# --- the Start screen's wall: each theme's material in relief, dark, one tile (its edges meet) --------------------------
WP=256
def wall(name):
    x,y=grid(WP,WP); N=noise(128,1.6,300,ax=.4); N=per(N,x,y); big=per(noise(256,3.,301),x,y); r=np.random.default_rng(302)
    def seat(d,w): return sm(0,w,d)
    if name in('general','terran'):
        rows=(y//64).astype(int); u=(x+64*(rows%2))%128; v=y%64; col=((x+64*(rows%2))//128).astype(int)%2; dx=np.minimum(u,128-u); dy=np.minimum(v,64-v); d=np.minimum(np.minimum(dx,dy),(dx+dy-9)/1.4142); base=STEEL if name=='general' else C(76,79,92)
        pick=(rows*2+col)%8; shadev=np.array([1.,.86,1.08,.94,.9,1.12,.97,1.04])[pick]
        hh=seat(d,2.6)*2.6-.9*bump(d,7.5,.7); rv=np.hypot(dx-14,dy-14); hh=hh+1.5*dome(rv,2.5)-.8*bump(rv,3.2,.5)
        vent=np.isin(pick,(2,5))&(np.abs(u-64)<26); g=np.abs(((v-14)%9)-4.5); hh=np.where(vent&(v>14)&(v<50),hh-2.2*sm(3.2,2.2,g),hh)
        tray=np.isin(pick,(0,7)); q=np.where(tray,np.minimum(30-np.abs(u-64),13-np.abs(v-32)),-9.); hh=hh-1.8*sm(-.4,1.2,q)
        c=shade(hh*1.25,np.broadcast_to(base,(*x.shape,3))*((1+.09*N+.05*big)*shadev)[...,None],metal=.35,spec=.3,p=30,ao=.75,sc=C(225,225,232),wrap=True); c=mix(c,C(210,210,216),bump(d,1.7,.4)*np.clip(.28+.2*N,0,.6))
        if name=='terran':
            c=mix(c,hazard(u*1.,v*1.,20,44,3),sm(1.4,2.,q));
            for k in(-9,0,9): m=sm(1.7,1.2,np.abs(u-64-k))*sm(3.4,2.8,np.abs(v-55))*np.isin(pick,(5,)); c=glow(mix(c,C(255,60,30),m),m,C(255,40,16),1.8,.5)
        else: m=sm(1.6,2.2,q); c=mix(c,C(8,8,10),m); w=bump(q,4.2,.5); c=glow(mix(c,WIRE*1.2,w),w,WIRE,1.6,.5)
        return np.clip(c*.50,0,255)
    if name=='protoss':        # rounded dark plates in yellow frames, a stone where four of them meet
        u=(x%128); v=(y%128); o=rbox(u,v,4,4,124,124,26); i=rbox(u,v,18,18,110,110,15); cx=np.minimum(x%128,128-x%128); cy=np.minimum(y%128,128-y%128); dd=cx+cy
        gold=C(178,182,58); goldL=C(228,230,160); hh=seat(o,3)*2.6-seat(i,3)*2.2-1.2*bump(np.abs(u-64),0,.6)*(i<0)-1.2*bump(np.abs(v-64),0,.6)*(i<0)
        alb=np.broadcast_to(gold*.42,(*x.shape,3))*(1+.10*big+.05*N)[...,None]; alb=mix(alb,goldL*.6,sm(.2,1.6,big)*.35); alb=mix(alb,C(26,36,50)*(1+.12*big)[...,None],sm(0,.6,i)); alb=mix(alb,C(14,20,30),sm(.6,0,o))
        c=shade(hh,alb,metal=.15,spec=.3,p=20,ao=.6,sc=C(255,255,220),wrap=True); ln=bump(i,3.4,.55)+.6*bump(i,16,.5); c=glow(mix(c,C(38,166,196),np.clip(ln,0,1)*.9),np.clip(ln,0,1),C(20,110,150),1.8,.35)
        s=11-dd; c=mix(c,C(10,12,8),sm(-1.8,-1.,s)); c=mix(c,C(44,120,190),sm(0,.5,s)); c=mix(c,C(120,240,255),sm(4.5,7,s)*.9); return np.clip(c*.50,0,255)
    # Zerg: flesh in folds, ribbed on the crests, with holes
    f=per(noise(256,6.,303,lo=4),x,y); f2=per(noise(256,6.,304,lo=7),x,y); q=np.abs(f+.25*f2); fold=1-np.exp(-(q/.6)**1.2); gy=(np.roll(f,-1,0)-np.roll(f,1,0)); gx=(np.roll(f,-1,1)-np.roll(f,1,1)); an=np.arctan2(gy,gx)
    ph=per(noise(256,6.,305,lo=1),x,y)*9+an*3; rib=(.5+.5*np.cos(ph*3))**.7*sm(.45,1.1,q); hh=fold*11+rib*1.5+.25*N; hole=np.zeros_like(x)
    for a,b,s in zip(r.random(16)*WP,r.random(16)*WP,1.6+r.random(16)*3.4): dq=np.hypot((x-a+WP/2)%WP-WP/2,(y-b+WP/2)%WP-WP/2); hh=hh+1.3*bump(dq,s+1.1,.9)-3.4*sm(s+.4,s-.8,dq); hole=np.maximum(hole,sm(s+.2,s-.6,dq))
    t_=.10+.62*fold+.16*rib; alb=mix(mix(np.broadcast_to(C(30,11,8),(*x.shape,3)),C(108,56,35),sm(.05,.6,t_)),C(200,140,108),sm(.6,1.1,t_)); alb=mix(alb,C(104,16,10),sm(.4,1.6,big)*.6)
    c=shade(hh,alb,metal=.05,spec=.5,p=36,ao=.8,sc=C(255,224,206),wrap=True); return np.clip(mix(c,C(6,4,4),hole*.95)*.56,0,255)
THEMES=dict(general=general,terran=terran,protoss=protoss,zerg=zerg)
if __name__=='__main__':
    from concurrent.futures import ProcessPoolExecutor as E
    base=sys.argv[1] if len(sys.argv)>1 else os.path.join(os.path.dirname(os.path.abspath(__file__)),'skins')
    only=sys.argv[2:] or list(THEMES)
    with E(4) as ex:
        [f.result() for f in [ex.submit(build,n,THEMES[n],q,f'{base}/{n}-{"plated" if q else "full"}') for q in(False,True) for n in only]]
