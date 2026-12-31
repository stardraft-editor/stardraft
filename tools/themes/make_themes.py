# Draws the race themes' pictures (Terran, Protoss, Zerg) and writes each as a skin folder: atlas.png and skin.txt
# (apps/kit_sdl/skin.h). All of the art is computed here from height fields, noise and light; no game file is read.
# usage: make_themes.py [out folder]   (default: skins beside this script; needs numpy and Pillow)
#   <race>-full: the ornate frames; <race>-plated: the same skin with quiet frames
import sys, os, numpy as np
from PIL import Image
SS=4; D=2                       # working px and output px for each logical px
def C(*c): return np.array(c,float)
def sm(a,b,x): t=np.clip((x-a)/(b-a),0,1); return t*t*(3-2*t)
def bump(x,c,w): return np.exp(-((x-c)/w)**2)
def dome(d,r): return np.sqrt(np.clip(1-(d/r)**2,0,1))
def blur(a,s):                  # periodic, s in logical px
    s*=SS; fx=np.fft.rfftfreq(a.shape[1]); fy=np.fft.fftfreq(a.shape[0]); g=np.exp(-2*(np.pi*s)**2*(fx[None]**2+fy[:,None]**2))
    return np.fft.irfft2(np.fft.rfft2(a)*g,a.shape)
def noise(P,beta,seed,ax=1.,ay=1.,lo=0):
    n=P*SS; r=np.random.default_rng(seed); f=np.fft.fftfreq(n)*n; k=np.hypot(f[None]*ax,f[:,None]*ay); k[0,0]=1e9
    a=k**(-beta/2); a[k<lo]=0; v=np.fft.ifft2(np.fft.fft2(r.standard_normal((n,n)))*a).real; return v/v.std()
def worley(P,cells,seed):
    n=P*SS//2; r=np.random.default_rng(seed); p=r.random((cells,2))*n; y,x=np.mgrid[0:n,0:n].astype(np.float32); d1=np.full((n,n),1e9,np.float32); d2=d1.copy()
    for cx,cy in p.astype(np.float32):
        dx=np.abs(x-cx); dy=np.abs(y-cy); d=np.hypot(np.minimum(dx,n-dx),np.minimum(dy,n-dy)); d2=np.where(d<d1,d1,np.minimum(d2,d)); d1=np.minimum(d1,d)
    return ((d2-d1)*2/SS).repeat(2,0).repeat(2,1).astype(float)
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
def over(rgb,a,rgb2,a2):
    a2=np.clip(a2,0,1); o=a2+a*(1-a2); return (rgb2*a2[...,None]+rgb*(a*(1-a2))[...,None])/np.maximum(o,1e-6)[...,None],o

COMMON=dict(text=(236,238,242),faint=(112,114,126),readOnly=(20,21,26),readOnlyLine=(52,54,64),accent=(255,236,72),accentBright=(255,246,150),
 onText=(255,250,190),chip=(20,26,58),chipLine=(58,74,150),chipDim=(28,30,36),bad=(255,140,128))
def tone(c,shadow,light,lo=70,hi=170):       # the shades lean to one color, the lights to another
    v=c.mean(-1); t=sm(lo,hi,v)[...,None]; s=c*(shadow/shadow.mean()); l=c*(light/light.mean()); return np.clip(s*(1-t)+l*t,0,255)
def speck(c,seed,amt,x,y):                   # the consoles' colored grain
    n=np.stack([per(noise(96,.5,seed+i),x,y) for i in range(3)],-1); return np.clip(c*(1+amt*.55*n)+amt*9*n,0,255)
def arms(TV,TH):                             # the frame's four sides unrolled: along, depth, which
    w=2*BL+BP; x,y=grid(w,w); dx=np.minimum(x,w-x); dy=np.minimum(y,w-y); hor=dy*TH<dx*TV
    e=np.where(hor,dy,dx); a=np.where(hor,dx,dy); al=np.where(hor,x,y); ph=(al-BL)%BP; return w,x,y,dx,dy,hor,e,a,al,ph,a>=BL
def hazard(u,v,lo,hi,seed=1):                # worn stripes, yellow over navy
    s=((u+v*1.3)%11)<5.6; n=per(noise(96,1.2,seed),u,v); y=mix(np.broadcast_to(C(132,112,44),(*u.shape,3)),C(176,158,88),sm(-.2,1.6,n)); b=mix(np.broadcast_to(C(16,18,40),(*u.shape,3)),C(44,46,92),sm(-.5,1.5,-n))
    return np.where(s[...,None],y,b)*(.50+.62*sm(lo,hi,v))[...,None]
def edge(c,o,w0=.9): return mix(c,C(3,3,5),sm(w0,.1,o)*.92)

def terran():
    R=Race(); slate=C(72,74,78); lit=C(200,197,204); red=C(255,30,14)
    R.tok=dict(COMMON,bg=(17,18,23),panel=(26,27,34),ctl=(50,52,61),ctlHot=(70,73,85),ctlDown=(6,7,15),field=(4,5,12),dim=(172,176,188),border=(66,70,88),borderHot=(130,146,220),borderStrong=(140,146,180),
     accentLine=(66,86,214),accentFill=(34,48,170),sel=(10,14,62),selHot=(16,23,88),thumb=(104,108,128),thumbHot=(150,156,190),rowLine=(40,42,54),gripDot=(126,130,150),rowHot=(36,40,62),hot=(50,52,61),rail=(20,21,27))
    x,y=grid(TP,TP); br=noise(TP,1.3,31,ax=.12); cl=noise(TP,2.4,32,lo=1); f=noise(TP,.5,33); W=lambda v:np.abs((v+128)%256-128)
    seams=-.55*bump(W(y),0,.55)-.55*bump(W(y-128),0,.55)-.5*bump(W(x-70),0,.55)*(y<128)-.5*bump(W(x-190),0,.55)*(y>=128)
    def pl(c,s,h,m=.2):
        t=shade(h*s,C(*c)[None,None]*(1+.05*br+.07*cl+.05*f)[...,None],metal=m,spec=.12,wrap=True); return level(speck(level(t,c),34,.05,x,y),c)
    R.panel=pl(R.tok['panel'],1.,seams); R.rail=pl(R.tok['rail'],1.,seams); R.bg=pl(R.tok['bg'],.6,seams)
    R.menu=pl(R.tok['rail'],1.,seams)
    mesh=-1.1*dome(np.hypot((x%4)-2,((y+((x//4)%2)*0)%4)-2),1.5); R.ground=pl((9,10,14),1.,mesh)
    en=noise(96,1.4,35,ax=.2)
    def metal(hh,alb,x,y,ao=.6,spec=.32): return speck(tone(shade(hh,alb,metal=.38,spec=spec,p=34,ao=ao,sc=C(225,222,235)),C(56,58,67),C(152,149,148)),36,.06,x,y)
    def lamp(c,d,r): m=sm(r+.3,r-.3,d); c=mix(c,C(255,40,20),m); c=mix(c,C(255,190,160),sm(r*.6,0,d)*.7); return c,m
    TV,TH=22,16
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); T=np.where(hor,TV,TH); e2=T-e; N=per(en,x,y); alb=np.broadcast_to(slate,(*x.shape,3))*(1+.07*N)[...,None]
        hh=np.full_like(x,2.); o=cbox(x,y,0,0,w,w,12)
        H=hor; up=H&(e<13); hh=np.where(up,.2,hh); alb=np.where(up[...,None],C(20,22,38)*(1+.1*N)[...,None],alb)      # the recess behind the blocks
        def block(x0,x1,t,b,sl,hgt):                                   # a plate with slanted ends
            return np.minimum(np.minimum(ph-x0-(b-e)*sl,x1-ph-(b-e)*sl),np.minimum(e-t,b-e))
        k=block(6,86,1.5,13.4,.8,0); kk=k>0; key=np.abs((ph-46+80)%20-10)
        kh=1.2+sm(0,1.6,k)*2.2-1.6*sm(8.4,9.4,e); kh=kh-1.7*bump(key,0,.6)*sm(8.8,8.4,e); hh=np.where(H&mid&kk,kh,hh); alb=np.where((H&mid&kk)[...,None],slate*(1.22-.35*sm(8.6,9.2,e))[...,None],alb)
        m=H&mid&(ph>90)&(ph<112)&(e>5)&(e<12.6); hh=np.where(m,.4-.9*dome(np.hypot(((ph)%3)-1.5,(e%3)-1.5),1.1),hh)
        q=block(114,150,2.2,13.,.75,0); hh=np.where(H&mid&(q>0),1.+sm(0,1.,q)*2.6-sm(1.6,2.4,q)*3.2,hh); inside=H&mid&(q>2.4); alb=np.where((H&mid&(q>0))[...,None],np.where(inside[...,None],C(10,11,20),C(150,144,146)),alb)
        for c0,r0 in((4.6,2.1),(9.4,2.3)):                             # ribbed hoses
            d=np.abs(e-c0); h1=H&mid&(ph>152)&(ph<190)&(d<r0); rb=np.sqrt(np.clip(1-(d/r0)**2,0,1))*r0*1.1+.55*np.cos(ph*np.pi/1.5); hh=np.where(h1,rb+.6,hh); alb=np.where(h1[...,None],C(140,132,126),alb)
        # the sides: a channel with lit slots and a striped panel
        V=~hor; hh=hh-1.2*bump(e,4.,.5)*V-1.2*bump(e,11.5,.5)*V
        for c_ in(20,28,36,44): sl=sm(2.2,1.4,np.abs(ph-c_))*sm(3.2,2.6,np.abs(e-7.8))*V*mid; hh=hh-2.*sl; alb=mix(alb,C(200,196,206),sm(1.1,.4,np.abs(ph-c_-1.9))*sm(3.2,2.6,np.abs(e-7.8))*V*mid*.8)
        hz=sm(0,.6,np.minimum(np.minimum(ph-84,140-ph)-np.abs(e-7.8)*.6,3.2-np.abs(e-7.8)))*V*mid; hh=hh-1.6*hz
        # the corners: a chamfered block with two striped panels
        ca=sm(0,1.,66-a-np.maximum(8-e,0)*.8*hor)*~mid; hh=np.where(~mid,np.where(ca>0,sm(0,2.2,np.minimum(np.minimum(o,66-a),e2))*3.4,hh),hh); alb=mix(alb,slate*1.02,(~mid)*ca)
        tc=TV/2-1 ; pan=np.where(hor,np.minimum(np.minimum(a-22-(e-4)*.5,62-a-(e-4)*.5),np.minimum(e-3.6,15.4-e)),np.minimum(np.minimum(a-26,62-a),np.minimum(e-3.2,11.6-e)))*np.where(~mid,1,-1.); pan=np.where(mid,-1,pan); hh=hh-2.2*sm(-.3,.6,pan)
        for bx,by in((9,9),): d=np.hypot(dx-bx,dy-by); hh=hh+1.5*dome(d,2.6)-1.*bump(d,3.3,.55)
        c=metal(hh,alb,x,y)
        ha=hazard(np.where(hor,al,al),np.where(hor,np.where(y<w/2,e,TV-e),e),2,14); c=mix(c,ha,np.maximum(sm(.6,1.2,pan),hz*.98))
        inn=np.where(y<w/2,1.,.8); rim=sm(.5,.8,e2)*sm(2.,1.6,e2); c=mix(c,lit*(.92+.10*N)[...,None],rim*.72*np.where(hor&(y<w/2),1.,.62)); c=mix(c,C(6,7,16),sm(2.,2.3,e2)*sm(3.3,2.9,e2)*.6)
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
    def frame(w,h_,T,orn,cut,quiet=False):
        x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); o=cbox(x,y,0,0,w,h_,cut); ins=rbox(x,y,T,T,w-T,h_-T,max(1,cut*.5)); t=np.minimum(o,-ins); N=per(en,x,y); hh=sm(0,1.6,t)*1.8
        if orn: d=np.hypot(dx-6.,dy-6.); ins=np.minimum(ins,d-5.4); t=np.minimum(o,-ins); hh=np.where(d<5.4,sm(0,1.6,np.minimum(5.4-d,o))*2.6+1.1*dome(d,2.2)-.8*bump(d,2.9,.5),hh)
        c=metal(hh,np.broadcast_to(slate*(.8 if quiet else .96),(*x.shape,3))*(1+.07*N)[...,None],x,y); top=(y<h_/2)&(dy<dx)
        c=mix(c,lit,sm(.3,.6,-ins)*sm(1.5,1.1,-ins)*np.where(top,.75,.4)*(.6 if quiet else 1)); c=edge(c,t)
        a=sm(0,.5,o)*sm(0,.5,-ins); sh=np.exp(-np.maximum(ins,0)/2.2)*.55*(ins>0); return over(np.zeros_like(c),sh,c,a)
    R.frame=frame
    R.shape=lambda x,y,w,h_,r: cbox(x,y,0,0,w,h_,r*.62)
    R.face=dict(metal=.3,spec=.2,rim=C(3,3,6),line=C(150,150,168),glow=C(70,96,255),sel=C(150,178,255)); R.led=C(255,226,60); R.ledHi=C(255,250,190); R.steel=C(116,118,142); R.grain=lambda x,y: .06*per(en,x,y)+.05*per(noise(96,.7,37),x,y); R.r=4.5; R.edgeKind='plate'
    return R

def protoss():
    R=Race(); gold=C(196,182,58); goldL=C(250,240,160); mauve=C(104,86,82); blue=C(46,76,132); blueL=C(104,146,190); cyan=C(28,186,200)
    R.tok=dict(COMMON,bg=(11,12,16),panel=(20,21,25),ctl=(36,38,46),ctlHot=(44,62,86),ctlDown=(5,7,14),field=(4,6,12),dim=(168,180,192),border=(34,92,120),borderHot=(70,190,210),borderStrong=(52,150,176),
     accentLine=(34,140,186),accentFill=(16,86,132),sel=(9,46,78),selHot=(13,64,104),thumb=(70,108,160),thumbHot=(110,160,206),rowLine=(28,42,54),gripDot=(90,150,180),rowHot=(22,40,58),hot=(36,38,46),rail=(16,17,21),readOnlyLine=(34,60,78),chip=(14,40,62),chipLine=(34,110,146))
    x,y=grid(TP,TP); a1=noise(TP,4.2,41,ax=1.7,ay=.5,lo=1); a2=noise(TP,3.9,42,ax=1.6,ay=.5,lo=1); sm1=sm(-.3,2.2,a1); sm2=sm(.2,2.2,a2)
    def pl(c,s):                                 # black glass with smoke in it, gray and a little brown
        b=C(*c); t=b[None,None]*(1-.42*s)+C(66,70,80)*(sm1*.62*s)[...,None]*(b.mean()/21)+C(74,50,34)*(sm2*.42*s)[...,None]*(b.mean()/21); return level(speck(t,43,.03,x,y),c)
    R.panel=pl(R.tok['panel'],.8); R.rail=pl(R.tok['rail'],1.); R.menu=pl(R.tok['rail'],1.1); R.bg=pl(R.tok['bg'],.8); R.ground=pl((8,8,11),1.)
    en=noise(96,2.,45,ax=.3,lo=1); cb=noise(192,2.6,46,lo=1)
    def bar(e,e0,e1,x,y,c,m):                   # a blue bar between two cyan lines
        b=mix(np.broadcast_to(blue*.8,c.shape),blueL,sm(-.9,2.2,per(cb,x,y))*.8)*(1.12-.35*sm(e0,e1,e))[...,None]; k=sm(e0-.2,e0+.3,e)*sm(e1+.2,e1-.3,e)*m; c=mix(c,b,k)
        ln=np.maximum(bump(e,e0,.62),bump(e,e1,.62))*m; c=mix(c,C(4,8,16),np.maximum(bump(e,e0-1.4,.7),bump(e,e1+1.4,.7))*m*.7); return mix(c,cyan*1.02,sm(.25,.8,ln))
    def pod(c,al_,u,v,ru,rv):                   # a yellow dome like an almond, outlined
        q=np.maximum(np.abs(v)/np.maximum(rv*(1-np.abs(u/ru)**2.1),.05),np.abs(u)/ru); dm=np.where(np.abs(u)<ru,(1-q)*rv,-9.); h=np.sqrt(np.clip(1-np.clip(q,0,1)**2,0,1)); t=np.clip(.62-.55*v/rv+.0*u,0,1)
        s=mix(np.broadcast_to(C(116,100,22),c.shape),C(198,184,54),sm(.08,.85,t)); hi=np.exp(-(((u-ru*.22-v*.8)/(ru*.20))**2+((v+rv*.22)/(rv*.42))**2)); s=mix(s,C(255,250,196),hi*.95); s=mix(s,C(236,226,110),bump(u-ru*.22-v*.8,ru*.3,ru*.14)*h*.35)
        c=mix(c,C(4,6,10),sm(-1.7,-.9,dm)); return mix(c,s,sm(-.4,.4,dm)),np.maximum(al_,sm(-1.7,-.9,dm))
    TV,TH=23,16
    def rail(e,al,x,y,c,k=1.):                   # gold tube, mauve band with ticks, a bright line; e from the outer edge
        N=per(en,al,y*0+3.); G=per(en,x,y); t=(e-4.)/6.2; g_=mix(np.broadcast_to(goldL,c.shape),gold,sm(.08,.5,t+.1*N)); g_=mix(g_,C(112,92,30),sm(.55,1.,t)); g_=mix(g_,C(150,124,40),bump(t,.0,.12)*.7)*(1+.09*N+.05*G)[...,None]
        c=mix(c,g_,sm(3.7,4.3,e)*sm(10.4,10.,e)); t2=(e-10.2)/5.; tk=np.zeros_like(e)
        for p in(9,30,36,71,95,99,128,150,155,181): tk=np.maximum(tk,sm(1.3,.6,np.abs(((al-BL)%BP)-p-(e-12)*.25)))
        m_=mix(np.broadcast_to(C(70,56,52),c.shape),C(146,126,126),sm(.0,.75,t2)*sm(-1.2,1.4,per(cb,al,y*0+40.)))*(1+.06*G)[...,None]; m_=mix(m_,C(30,24,24),tk*.75); c=mix(c,m_,sm(10.,10.4,e)*sm(15.6,15.2,e)); c=mix(c,C(20,16,14),bump(e,10.25,.4)*.75)
        L_=sm(-1.,1.4,per(cb,al,y*0+90.)); c=mix(c,mix(np.broadcast_to(C(24,206,228),c.shape),C(206,240,250),L_),sm(15.2,15.6,e)*sm(17.2,16.8,e)); return mix(c,C(24,96,88),sm(16.9,17.2,e)*sm(18.3,17.9,e)*.9)
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); c=np.broadcast_to(C(7,8,12),(*x.shape,3))*1.; al_=np.ones_like(x)
        # the sides: the blue bar, then small lit slots
        V=(dx<TH)*1.; pv=(y-BL)%BP; c=bar(dx,3.4,9.8,x,y,c,V)
        sl=np.maximum.reduce([rbox(dx,pv,12.2,p0,15.,p1,1.4) for p0,p1 in((8,40),(46,62),(100,140),(146,184))]); sv=V*(dy>=BL); c=mix(c,blue*1.1,sm(-.1,.4,sl)*sv); c=mix(c,cyan,bump(sl,.2,.42)*sv)
        # the top and bottom rail; at the corner it bends down and runs out along the side
        rr=30.; ar=(dx<rr)&(dy<rr); d=np.where(ar,rr-np.hypot(rr-dx,rr-dy),np.where(dy<dx,dy,dx)); down=(dy>=dx)|(ar&(dy>dx)); fade=np.clip(1-(dy-26)/40,0,1); ed=np.where(down,np.where(dy>26,e*0+dx,d)/np.maximum(fade,.02)**.8,d); ed=np.where(down&(dy>26),2.6+(dx-2.6)/np.maximum(fade,.02)**.55,ed)
        show=np.where(down,(dy<66)*1.,1.); band=show*sm(3.2,3.8,ed)*sm(18.4,18.,ed); alr=np.where(down,al*0+BL-28.+dy*.6,x); c=mix(c,C(5,6,9),show*sm(20.2,18.2,ed)*np.where(down,1.,1.)); rc=rail(ed,alr,x,y,c); c=mix(c,rc,band)
        hin=((dy>=18.2)&(dy<TV)&(dx>=TH-1)); c=np.where(hin[...,None],C(8,9,14)[None,None],c); c=mix(c,C(20,120,168),bump(dy,TV-1.8,.6)*(dx>TH-3)*.95)
        ph2=(x-BL)%BP; H=dy<TV
        for p,ru,rv in((52,25,7.2),(150,16,6.)): c,al_=pod(c,al_,np.where(H&(dx>=BL),ph2-p,999.),np.where(y<w/2,dy-8.2,8.2-dy),ru,rv)
        u=(dx-15)*.7071-(dy-15)*.7071; v=((dx-15)*.7071+(dy-15)*.7071)*np.where(y<w/2,1,-1); c,al_=pod(c,al_,np.where(~mid,u,999.),v,17,7.4)
        out_=np.where(ar,np.where(d<2.9,0.,1.),1.); out_=np.maximum(out_*sm(2.4,3.2,np.where(H&(dx>=rr),dy,9.)),0); podm=np.zeros_like(x); t0=np.zeros((*x.shape,3))
        for p,ru,rv in((52,25,7.2),(150,16,6.)): t0,podm=pod(t0,podm,np.where(H&(dx>=BL),ph2-p,999.),np.where(y<w/2,dy-8.2,8.2-dy),ru,rv)
        t0,podm=pod(t0,podm,np.where(~mid,u,999.),v,17,7.4)
        return speck(c,47,.035,x,y),np.maximum(out_*np.where((dy>66)&(dx<TH),sm(1.2,1.8,dx),1.),podm)*sm(-.1,.3,np.maximum(TH-dx,TV-dy))
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):
        w=96; x,y=grid(w,TV); y=y if side=='t' else TV-y; c=np.zeros((*x.shape,3)); a_=np.zeros_like(x)
        for u0,ru,rv in((0,46,8.8),): c,a_=pod(c,a_,(x-w/2-u0)*(-1 if u0<0 else 1),y-(9.6 if u0==0 else 8.4),ru,rv)
        return speck(c,48,.03,x,y),a_
    R.crest=crest
    def frame(w,h_,T,orn,cut,quiet=False):
        x,y=grid(w,h_); o=rbox(x,y,.3,.3,w-.3,h_-.3,cut); ins=rbox(x,y,T,T,w-T,h_-T,max(1.5,cut-T*.6)); t=np.minimum(o,-ins); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); c=np.broadcast_to(C(5,7,12),(*x.shape,3))*1.
        if T<3.5: c=mix(np.broadcast_to(cyan*.35,c.shape),cyan*(.55 if quiet else .95),sm(.5,.9,t)*(1 if not quiet else .9))
        else:
            k=1.+0*x; c=bar(o,1.1,T-1.2,x,y,c,k)
            if orn:
                m=(np.maximum(dx,dy)<30)&(np.maximum(dx,dy)>14); q=np.minimum(np.maximum(dx,dy)-15,28-np.maximum(dx,dy)); c=mix(c,C(6,10,20),sm(-.2,.3,q)*sm(T*.5-1.6,T*.5-2.,np.abs(o-T*.5))*.0)
                u=(dx-5.2)*.7071-(dy-5.2)*.7071; v=((dx-5.2)*.7071+(dy-5.2)*.7071)*np.where(y<h_/2,1,-1); c,pa=pod(c,np.zeros_like(x),u,v,9.6,4.2)
        a=sm(0,.5,o)*sm(0,.5,-ins); a=np.maximum(a,pa) if (orn and T>=3.5) else a; sh=np.exp(-np.maximum(ins,0)/2.2)*.5*(ins>0); return over(np.zeros_like(c),sh,c,a)
    R.frame=frame
    R.shape=lambda x,y,w,h_,r: rbox(x,y,0,0,w,h_,r)
    R.face=dict(metal=0,spec=.1,rim=C(3,5,10),line=C(30,150,172),glow=C(60,170,255),sel=C(70,228,240)); R.led=C(40,206,228); R.ledHi=C(214,248,255); R.steel=C(36,150,172); R.grain=lambda x,y: .10*per(en,x,y); R.r=5; R.edgeKind='glass'
    return R

def zerg():
    R=Race(); hi=C(214,142,108); midc=C(140,78,52); lo=C(58,22,12); navy=C(40,42,56); steel=C(80,93,122)
    R.tok=dict(COMMON,bg=(20,13,12),panel=(32,19,16),ctl=(46,51,68),ctlHot=(64,72,98),ctlDown=(8,5,10),field=(6,4,9),text=(240,236,232),dim=(196,176,166),border=(94,58,46),borderHot=(190,122,92),borderStrong=(168,106,80),
     accentLine=(196,104,64),accentFill=(120,50,26),sel=(66,24,12),selHot=(92,36,18),thumb=(150,88,62),thumbHot=(200,130,96),rowLine=(54,34,28),gripDot=(170,110,86),rowHot=(58,32,25),hot=(46,51,68),rail=(25,16,14),readOnly=(26,17,15),readOnlyLine=(66,44,38),chip=(58,28,18),chipLine=(130,72,48),chipDim=(38,26,23),faint=(124,104,98))
    x,y=grid(TP,TP); wx=noise(TP,5.,50,lo=1); f1=noise(TP,2.,51,ax=.35,ay=2.2,lo=1); g_=noise(TP,1.2,52,lo=3); bl=noise(TP,2.8,53,lo=1)
    ph=(y+4.*wx+6*np.sin(x*2*np.pi/256)); fib=np.sin(ph*2*np.pi/4)*sm(-.1,1.2,bl); hh=.42*fib+.9*bl+.35*f1+.05*g_
    ten=np.zeros_like(x)
    for k,(p,am,s) in enumerate(((60,16,1),(150,22,1),(210,12,2))):    # tendons under the skin
        d=(y-p-am*np.sin(2*np.pi*s*x/256+k*2)-3*wx+128)%256-128; ten=np.maximum(ten,dome(np.abs(d),2.6)*2.2)
    hh=np.maximum(hh,ten+.4)
    # hull plates that the flesh has grown around: torn edges, rivets, a dent and a scratch or two
    W=lambda v:(v+128)%256-128; jag=noise(TP,3.4,61,lo=5); rust=noise(TP,2.2,62,lo=2); brush=noise(TP,1.3,63,ax=.1)
    hull=np.full_like(x,-99.); hh_=np.zeros_like(x)
    for px,py,pw,ph_,sl in((150,74,52,30,.25),):
        X,Y=W(x-px),W(y-py); X=X-sl*Y; o=np.minimum(cbox(X,Y,-pw,-ph_,pw,ph_,9),99)+1.5*jag; hull=np.maximum(hull,o)
        for bx in(-pw+8,pw-8):
            for by in(-ph_+7,ph_-7): d=np.hypot(X-bx,Y-by); hh_=hh_+.8*dome(d,2.)-.4*bump(d,2.6,.5)
        hh_=hh_-.7*bump(X-pw*.25,0,.6)*(np.abs(Y)<ph_)
    hm=sm(0,1.2,hull); hs=sm(0,1.6,hull)*.9+hh_-1.6*bump(hull,-1.2,1.1)
    def pl(c,s,plate=0.):
        a=C(*c)[None,None]*(1+s*(.13*f1+.18*bl+.03*g_))[...,None]+C(22,-1,-6)*(sm(.2,1.8,-bl)*.5*s)[...,None]; t=tone(shade(hh*s*.7,a,metal=.1,spec=.24,p=44,ao=.6,k=.8,wrap=True,sc=C(255,190,150)),C(60,24,14),C(150,86,60),10,70); t=level(t,c)
        if plate:                                 # (only where little text lies: the side rail and the menus' bar)
            k=C(*c).mean()/19; m=shade(hs*1.5,C(25,29,41)[None,None]*k*(1+.07*brush)[...,None]+C(22,5,-7)*k*(sm(.5,1.8,rust)*.8)[...,None],metal=.3,spec=.2,p=30,ao=.6,wrap=True)
            t=t*(1-.55*plate*np.exp(-np.maximum(-hull,0)/1.6)*(hull<0))[...,None]; t=mix(t,m,hm*plate)
        return level(speck(t,54,.05,x,y),t.mean((0,1)))
    R.panel=pl(R.tok['panel'],.62); R.rail=pl(R.tok['rail'],.9,.9); R.menu=pl(R.tok['rail'],1.15,.9); R.bg=pl(R.tok['bg'],.42); R.ground=pl((12,7,7),1.1,.8)
    en=noise(192,2.2,55,lo=1); eg=noise(96,1.2,56,lo=3); crack=worley(192,46,57)
    def flesh(hh,t,x,y,G,rib): 
        a=mix(np.broadcast_to(lo,(*x.shape,3)),midc,sm(.0,.55,t)); a=mix(a,hi,sm(.45,1.,t)); a=a*(1+.10*G)[...,None]; a=mix(a,C(150,34,16),sm(.8,2.2,per(en,x,y))*.5); return a
    def tube(al,e,cen,r,x,y,ribm):               # ribbed or smooth; t: how far to the light
        d=(e-cen)/r; H=np.sqrt(np.clip(1-d**2,0,1)); rb=np.cos((al+2.2*H)*2*np.pi/4.); h=H*r*.82+ribm*.62*rb*sm(0,.35,H); t=np.clip(.52*H+.22+.26*ribm*rb-.1*ribm,0,1); return np.abs(d)<1,h,t,H
    TV,TH=24,18
    def wet(hh,alb,x,y,spec=.75): return shade(hh,alb,metal=.08,spec=spec,p=52,ao=.75,sc=C(255,226,206))
    lampC=C(255,46,18); torn=noise(192,3.2,65,lo=9)
    def plating(c,hh,x,y,u,v,o,stripes,lamps):   # metal over the flesh where o>0: u along it, v across; the flesh swells at its edge
        m=sm(-.1,.5,o); N=per(en,x,y); G=per(eg,x,y); wear=sm(.7,1.6,G+.5*N)
        h=sm(0,1.7,o)*2.2; 
        for bu,bv in lamps[1]: d=np.hypot(u-bu,v-bv); h=h+1.1*dome(d,1.7)-.7*bump(d,2.2,.45)
        a=np.broadcast_to(steel,(*x.shape,3))*(1+.10*G)[...,None]; a=mix(a,C(104,62,40),wear*.6); a=mix(a,C(176,184,206),sm(2.2,.8,o)*sm(-.2,.9,G)*.6)
        if stripes is not None:
            q=((u+v*1.1)%10)<5.2; p=np.where(q[...,None],C(214,166,44),C(24,28,58)); a=mix(a,p,sm(.3,1.,stripes)*(1-sm(.5,1.1,G+.4*N))*.96); h=h-.7*sm(0,.8,stripes)
        t=speck(shade(h,a,metal=.34,spec=.34,p=30,ao=.6,sc=C(220,226,255)),64,.05,x,y); lm=np.zeros_like(x)
        for lu,lv in lamps[0]: d=np.hypot(u-lu,v-lv); t=mix(t,C(8,8,14),sm(3.,2.5,d)); k=sm(2.1,1.5,d); t=mix(t,lampC,k); t=mix(t,C(255,206,150),sm(1.2,0,d)*.8); lm=np.maximum(lm,k*m)
        c=c*(1-.75*np.exp(-np.maximum(-o,0)/1.1)*(o<=0))[...,None]; c=mix(c,t,m); return glow(c,lm,lampC,2.,.55)
    def bezel():
        w,x,y,dx,dy,hor,e,a,al,ph,mid=arms(TV,TH); T=np.where(hor,TV,TH)*1.; e2=T-e; G=per(eg,x,y); N=per(en,x,y); s=2*np.pi/BP; q=al-BL
        # broken plating behind
        cr=per(crack,x,y); hh=1.2+.9*sm(0,1.4,cr)-1.*sm(1.4,.2,cr); alb=np.broadcast_to(navy,(*x.shape,3))*(1+.16*G+.12*N)[...,None]; o=rbox(x,y,0,0,w,w,9)
        solid=np.where(e>5+1.2*N,1.,0.)
        sc_=np.where(hor,1.,.80); cen=(9.4+1.5*np.sin(s*q)+.8*np.sin(3*s*q+1))*sc_; bul=np.maximum(bump(((ph-96+96)%192)-96,0,17),bump(((ph+96)%192)-96,0,12)*.8); r=(7.2+.8*np.sin(2*s*q+2)+2.2*bul)*sc_
        ribm=sm(.55,.25,bul)*sm(-1.9,-1.2,N); m,h,t,H=tube(al,e,cen,r,x,y,ribm); body=m.copy(); hh=np.where(m,h+2.4,hh); al2=flesh(h,t,x,y,G,ribm); alb=np.where(m[...,None],al2,alb); solid=np.where(m,1.,solid)
        ties=np.zeros_like(x)
        def tendon(c0,rt,k=1.):
            nonlocal hh,alb,solid,ties
            ties=np.maximum(ties,(np.abs(e-c0)<rt)*1.)
            d=np.abs(e-c0)/rt; ht=np.sqrt(np.clip(1-d**2,0,1)); mm=d<1; hh=np.where(mm,np.maximum(hh,ht*rt*1.2+7.6*sc_),hh-1.6*np.exp(-np.maximum(d-1,0)*1.2)*(d<3)); alb=np.where(mm[...,None],mix(np.broadcast_to(midc*1.0,alb.shape),hi*k,sm(.2,.95,ht)),alb); solid=np.where(mm,1.,solid)
        tendon((11.5+5.6*np.sin(s*q+2.4)+1.2*np.sin(3*s*q))*sc_,1.45); tendon((10.+6.2*np.sin(2*s*q+.6))*sc_,1.05,.9)
        # the corner: a knot of muscle
        cx,cy_=14.5,14.; an=np.arctan2(dy-cy_,dx-cx); d=np.hypot(dx-cx,dy-cy_)/(14.+1.0*np.cos(3*an+1)+.6*N); k=d<1; Hk=np.sqrt(np.clip(1-d**2,0,1)); swirl=np.cos((d*3.2+an*.9)*2*np.pi*1.0)*sm(.45,.7,d)*sm(1.,.86,d)
        hh=np.where(k,Hk*9+3+.55*swirl,hh); alb=np.where(k[...,None],flesh(hh,np.clip(.30+.62*Hk+.16*swirl,0,1),x,y,G,0),alb); solid=np.where(k,1.,solid)
        pores=np.zeros_like(x)
        for px,py,pr in((90,8.6,2.5),(99,9.8,3.3),(108,8.8,2.1),(2,8.8,2.4)):
            dd=np.hypot((((ph-px+96)%192)-96)/1.0,(e-py*sc_)*1.25); hh=hh+1.0*bump(dd,pr+1.1,.8)*body*mid; pores=np.maximum(pores,sm(pr+.35,pr-.5,dd)*body*mid)
        for px,py,pr in((13,12,3.),(19,16.5,2.),(10.5,19,1.6)): dd=np.hypot(dx-px,dy-py); hh=hh+1.1*bump(dd,pr+1.1,.8)*k; pores=np.maximum(pores,sm(pr+.35,pr-.5,dd)*k)
        hh=hh-3.*pores; c=wet(hh,alb,x,y); c=mix(c,C(5,3,4),pores*.97); c=mix(c,C(190,150,140),pores*np.exp(-((G-1.4)/.5)**2)*.0)
        # two plates in each stretch, bolted on; the tendons hold them
        J=1.15*per(torn,x,y)
        def pbox(p0,p1,t_,b,sl): v=(e/sc_); return np.where(mid,np.minimum(np.minimum(ph-p0-(v-11)*sl,p1-ph+(v-11)*sl),np.minimum(v-t_,b-v))+J,-9.)
        v=e/sc_; flesh_c=c
        o1=pbox(26,68,1.8,19.6,.45); c=plating(c,hh,x,y,ph,v,o1,np.minimum(np.minimum(ph-34-(v-11)*.45,60-ph+(v-11)*.45),np.minimum(v-5.6,15.8-v)),([],[(30,6),(64,16)]))
        o2=pbox(126,166,3.,20.4,-.4); c=plating(c,hh,x,y,ph,v,o2,None,([(140,11.6),(147,11.6),(154,11.6)],[(134,7),(160,16.5)]))
        over_=ties*(mid)*sm(-1.,1.2,np.sin(3*s*q+.5)+.35); c=mix(c,flesh_c*1.0,over_); solid=np.maximum(solid,((o1>0)|(o2>0))*1.)
        rim=sm(.4,.7,e2)*sm(1.8,1.4,e2)*sm(-.7,.1,N)*(~body); c=mix(c,C(128,126,140),rim*.7)
        t_=np.minimum(np.where(solid>0,9.,0.),e2); c=speck(c,58,.05,x,y); return edge(c,e2),blur(solid,.22)*sm(0,.4,e2)
    R.bezel=bezel; R.inset=(TH,TV,TH,TV)
    def crest(side):
        w=170; x,y=grid(w,TV); y=y if side=='t' else TV-y; G=per(eg,x,y); N=per(en,x,y); u=(x-w/2)/(w/2-2); cen=10.4+1.4*np.sin(u*4); r=np.maximum(10.*np.clip(1-np.abs(u)**2.2,0,1)**.7,.05)*(1-.22*bump(np.abs(u),.42,.12)); ribm=sm(.44,.56,np.abs(u))
        m,h,t,H=tube(x,y,cen,r,x,y,ribm); hh=np.where(m,h+2,0.); alb=flesh(h,t,x,y,G,0); q=(1-np.abs((y-cen)/r))*r; pores=np.zeros_like(x)
        for px,py,pr in((-15,10.5,2.9),(1,8.4,4.2),(17,10.8,2.5),(26,12.6,1.5)): d=np.hypot(x-w/2-px,(y-py)*1.2); hh=hh+1.2*bump(d,pr+1.2,.9)*m; pores=np.maximum(pores,sm(pr+.35,pr-.5,d))
        for c0,rt in((14.5+3.2*np.sin(u*7),1.3),(6.5+3.6*np.sin(u*6+2),1.)): d=np.abs(y-c0)/rt; ht=np.sqrt(np.clip(1-d**2,0,1)); mm=(d<1)&m&(np.abs(u)>.28); hh=np.where(mm,np.maximum(hh,ht*rt*1.3+H*r*.8+2.2),hh); alb=np.where(mm[...,None],mix(np.broadcast_to(midc,alb.shape),hi,sm(.2,.95,ht)),alb)
        c=wet(hh-3*pores,alb,x,y); c=mix(c,C(5,3,4),pores*.97); X=x-w/2; J=1.1*per(torn,x,y)
        for p0,p1,st in((-62,-28,True),(37,63,False)):
            o=np.minimum(np.minimum(X-p0-(y-11)*.3,p1-X+(y-11)*.3),np.minimum(y-3.4,18.6-y))+J; o=np.minimum(o,q+1.5); c=plating(c,hh,x,y,X,y,o,np.minimum(np.minimum(X-p0-6-(y-11)*.3,p1-6-X+(y-11)*.3),np.minimum(y-6.6,15.4-y)) if st else None,([] if st else [(46,11),(53,11)],[]))
        return edge(speck(c,59,.05,x,y),q),sm(0,.5,q)
    R.crest=crest
    def frame(w,h_,T,orn,cut,quiet=False):
        x,y=grid(w,h_); dx=np.minimum(x,w-x); dy=np.minimum(y,h_-y); hor=dy<dx; al=np.where(hor,x,y); e=np.minimum(dx,dy); G=per(eg,x,y); N=per(en,x,y); o=rbox(x,y,.2,.2,w-.2,h_-.2,cut); ins=rbox(x,y,T,T,w-T,h_-T,cut*.6); t=np.minimum(o,-ins)
        cr=per(crack,x,y); hh=sm(0,1.4,t)*1.4-.8*sm(1.2,.2,cr); alb=np.broadcast_to((navy if T>=4 else C(118,72,54))*(1. if not quiet else .7)+C(14,4,0),(*x.shape,3))*(1+.14*G)[...,None]; a=sm(0,.5,o)*sm(0,.5,-ins); pore=None
        if T>=4:
            q=al-24; r=T*.36; c0=T*.5+T*.16*np.sin(2*np.pi*q/48); d=np.abs(e-c0)/r; H=np.sqrt(np.clip(1-d**2,0,1)); rb=np.cos((al+H*1.5)*2*np.pi/3.); m=(d<1); hh=np.where(m,H*r+1.4+.35*rb,hh); alb=np.where(m[...,None],flesh(hh,np.clip(.2+.55*H+.2*rb,0,1),x,y,G,0),alb)
        if T>=4 and w>120:
            pd=np.minimum(np.minimum(q-30-(e-T/2)*.5,62-q+(e-T/2)*.5),np.minimum(e-.7,T-.7-e))+.3*N; pd=np.where((al>24)&(al<w-24),pd,-9.); mp=sm(-.1,.4,pd); hh=np.where(pd>0,sm(0,1.1,pd)*1.6+2.,hh); st=((al+e*1.1)%8)<4.; pn=np.where((np.abs(q-46)<10)[...,None]&st[...,None],C(206,160,44),steel*1.05); pn=mix(pn,C(104,62,40),sm(.9,1.8,G)*.6); alb=mix(alb,pn,mp)
        if orn:
            d=np.hypot(dx-6.4,dy-6.4)/(6.6+.5*N); H=np.sqrt(np.clip(1-d**2,0,1)); k=d<1; hh=np.where(k,H*4.6+1.6,hh); alb=np.where(k[...,None],flesh(hh,np.clip(.28+.66*H,0,1),x,y,G,0),alb); a=np.maximum(a,sm(1.,.92,d)*sm(0,.5,o)); t=np.where(k,np.minimum((1-d)*6,o),t); pore=np.maximum(sm(1.9,1.2,np.hypot(dx-5.8,dy-5.8)),sm(1.2,.7,np.hypot(dx-8.8,dy-8.4))); hh=hh-2*pore
        c=wet(hh,alb,x,y,.35 if quiet else .6); c=mix(c,C(134,128,134),sm(.3,.6,-ins)*sm(1.4,1.,-ins)*(.35 if quiet else .5)*(T<4 or 0)) 
        if pore is not None: c=mix(c,C(5,3,4),pore*.95)
        c=edge(speck(c,60,.05,x,y),t); sh=np.exp(-np.maximum(ins,0)/2.4)*.6*(ins>0); return over(np.zeros_like(c),sh,c,a)
    R.frame=frame; R.frameMid=96
    R.shape=lambda x,y,w,h_,r: rbox(x,y,.2,.2,w-.2,h_-.2,r)-.25*np.abs(per(eg,x,y))*(np.minimum(np.minimum(x,w-x),np.minimum(y,h_-y))<2.5)
    R.face=dict(metal=.12,spec=.24,rim=C(6,3,3),line=C(176,150,150),glow=C(255,96,40),sel=C(238,150,104)); R.led=C(255,176,60); R.ledHi=C(255,244,190); R.steel=C(164,98,70); R.grain=lambda x,y: .06*per(en,x,y)+.05*per(eg,x,y); R.r=5; R.edgeKind='plate'
    return R

# --- the pieces that every race has, in its own metal, shape and light -------------------------------------------------
def center(c,b): h,w=c.shape[:2]; m=c[h//2-h//6:h//2+h//6,w//2-w//6:w//2+w//6].mean((0,1)); return np.clip(c*(b/np.maximum(m,1)),0,255)
# --- controls: a dark plate with a thin lit edge; what is chosen has a bright double outline on a deep color -----------
def raised(R,key,w=40,h=40,r=None,sel=False,hot=False,top=False):
    F=R.face; r=R.r if r is None else r; x,y=grid(w,h); H=h+30 if top else h; o=R.shape(x,y,w,H,r); v=np.clip(y/h,0,1); b=C(*R.tok[key])
    if sel:
        c=np.broadcast_to(b,(*x.shape,3))*(1.16-.3*v)[...,None]; c=c+F['glow']*(np.exp(-np.maximum(o-3.4,0)/2.0)*.20)[...,None]; c=mix(c,F['glow']*.42,sm(1.,1.3,o)*sm(2.2,1.9,o)); c=mix(c,F['sel']*(1.1 if hot else .96),sm(1.9,2.2,o)*sm(3.5,3.2,o)); c=mix(c,C(2,2,6),sm(1.05,.75,o)); return c.clip(0,255),sm(0,.5,o)
    base=b[None,None]*(1.16-.32*v+R.grain(x,y))[...,None]
    if R.edgeKind=='glass':
        c=center(base,b)+C(150,170,190)*(sm(.62,.05,v)*sm(1.6,2.4,o)*.07)[...,None]; ln=F['line']*(1.45 if hot else 1.); c=mix(c,np.clip(ln,0,255),sm(.75,1.,o)*sm(1.95,1.7,o)); c=mix(c,C(0,2,6),sm(1.8,2.,o)*sm(3.,2.4,o)*.55)
    else:
        c=center(shade(sm(.6,2.6,o)*1.4,base,metal=F['metal'],spec=F['spec'],p=26,ao=.35),b); band=sm(.7,1.,o)*sm(2.,1.7,o); ln=F['line']*(1.3 if hot else 1.)
        c=mix(c,np.clip(ln,0,255),band*(.30+.62*sm(.55,.05,v))); c=mix(c,C(0,0,0),sm(3.4,2.,o)*sm(1.7,2.,o)*sm(.5,1,v)*.45)
    c=mix(c,F['rim'],sm(1.,.6,o)); return c.clip(0,255),sm(0,.5,o)
def sunk(R,key,w=40,h=40,r=None,lit=0.):
    F=R.face; r=R.r if r is None else r; x,y=grid(w,h); o=R.shape(x,y,w,h,r); v=y/h; b=C(*R.tok[key]); c=np.broadcast_to(b,(*x.shape,3))*(1+.35*v)[...,None]; k=1. if key=='field' else .62
    c=mix(c,C(0,0,0),np.exp(-np.maximum(o-1.6,0)/2.)*(.7-.5*v)); ln=R.steel*k; rim=mix(np.broadcast_to(ln*.55,c.shape),ln*1.1,sm(.3,1.,v)) if R.edgeKind!='glass' else np.broadcast_to(ln*.9,c.shape); c=mix(c,np.clip(rim,0,255),sm(1.75,1.45,o)); c=mix(c,F['rim'],sm(.8,.5,o)); return c.clip(0,255),sm(0,.5,o)
def check(R,on,hot,round_=False):
    n=18; x,y=grid(n,n); o=rbox(x,y,0,0,n,n,9) if round_ else R.shape(x,y,n,n,R.r*.6); ln=R.steel*(1.35 if hot else 1.12)
    hh=sm(0,1.2,o)*1.2-sm(1.5,2.6,o)*1.5; c=shade(hh,np.broadcast_to(ln,(*x.shape,3)),metal=.7,spec=.4,ao=.2); c=mix(c,C(*R.tok['field'])*(1+.5*y/n)[...,None],sm(2.,2.5,o)); c=mix(c,C(0,0,0),np.exp(-np.maximum(o-2.4,0)/1.4)*sm(2.,2.5,o)*(.7-.5*y/n))
    if on and round_: d=np.hypot(x-9,y-9); m=sm(4.4,3.8,d); c=mix(c,mix(np.broadcast_to(R.ledHi,c.shape),R.led,sm(.4,3.8,np.hypot(x-8.2,y-7.8))),m); c=glow(c,m,R.led,1.6,.5)
    elif on: c=mix(c,C(*R.tok['accentFill'])*(1.25-.5*y/n)[...,None],sm(2.2,2.8,o)); c=glow(c,sm(2,3,o)*.5,R.led,1.2,.18)
    c=mix(c,C(4,4,6),sm(.7,.2,o)*.8); return c.clip(0,255),sm(0,.5,o)
def grip(R,key,w,h,vert,n=3):        # a handle with ribs across it
    x,y=grid(w,h); o=R.shape(x,y,w,h,min(w,h)*.4); u,L=(y,h) if vert else (x,w); hh=np.sqrt(np.clip(1-(1-np.clip(o/(min(w,h)/2),0,1))**2,0,1))*2.6
    for i in range(n): hh=hh-1.1*bump(u,L/2+(i-(n-1)/2)*3.2,.6)*sm(1.4,2.2,o)
    c=shade(hh,np.broadcast_to(C(*R.tok[key]),(*x.shape,3))*(1+R.grain(x,y))[...,None],metal=R.face['metal']+.35,spec=.5,p=24); c=mix(c,C(4,4,6),sm(.9,.2,o)*.9); return c,sm(0,.5,o)
def strip(R,h,top,bottom,led=False,w=48):   # a bar's edges over its own texture: light on top, a groove and a lit lip below
    x,y=grid(w,h); c=np.zeros((*x.shape,3)); a=np.zeros_like(x)
    def put(col,m): nonlocal c,a; c,a=over(c,a,np.broadcast_to(col,c.shape),m)
    put(C(255,255,255),.10*sm(h*.5,0,y)); put(C(0,0,0),.30*sm(h*.45,h,y))
    if top: put(C(0,0,0),sm(1.,.8,y)*.9); put(np.clip(R.steel*1.15,0,255),sm(1,1.2,y)*sm(2.2,2.,y)*.75)
    if bottom: put(R.steel*.75,sm(h-3.2,h-3.,y)*sm(h-2.,h-2.2,y)*.9); put(R.steel*.32,sm(h-2.2,h-2,y)); put(C(0,0,0),sm(h-1.,h-.8,y)*.9); 
    if led: put(R.led,sm(h-3.3,h-3.1,y)*sm(h-2.,h-2.2,y)*.55)
    return c,a
def build(name,race,quiet,dst):
    R=race(); tok=R.tok; L=['density 2']+['token %s %d %d %d'%(a,*c) for a,c in tok.items()]; items=[]
    P=lambda role,im,m,outset=0,stretch=2: items.append(('patch',role,out(*im),m,outset,stretch))
    for r in('panel','bg','rail','ground'): items.append(('tile',r,out(getattr(R,r),1.),(0,)*4,0,0))
    items.append(('tile','menuBar',out(getattr(R,'menu',R.rail),1.),(0,)*4,0,0))
    m=(10,)*4
    P('ctl',raised(R,'ctl'),m); P('hot',raised(R,'ctl'),m); P('ctlHot',raised(R,'ctlHot',hot=True),m); P('sel',raised(R,'sel',sel=True),m); P('selHot',raised(R,'selHot',sel=True,hot=True),m)
    P('ctlDown',sunk(R,'ctlDown'),m); P('field',sunk(R,'field'),m); P('tray',sunk(R,'ctlDown'),m)
    P('tab',raised(R,'readOnly',h=30,top=True),m); P('tabHot',raised(R,'ctl',h=30,top=True),m); P('tabOn',raised(R,'ctl',h=30,top=True,hot=True),m); P('tabSel',raised(R,'sel',h=30,top=True,sel=True),m)
    P('doc',raised(R,'readOnly',h=30,top=True),m); P('docHot',raised(R,'ctl',h=30,top=True),m); P('docOn',raised(R,'ctl',h=30,top=True,hot=True),m)
    P('title',raised(R,'ctl',h=28,top=True),m)
    for k,o,h in(('check',0,0),('checkHot',0,1),('checkOn',1,0)): P(k,check(R,o,h),(8,)*4); P(k.replace('check','radio'),check(R,o,h,True),(8,)*4)
    P('track',sunk(R,'field',24,8,3.),(4,3,4,3))
    x,y=grid(24,8); o=R.shape(x,y,24,8,3.); mm=sm(1.6,2.2,o); P('trackFill',(np.clip(mix(np.broadcast_to(R.ledHi,(*x.shape,3)),R.led*.8,sm(2,5.5,y)),0,255),mm),(4,3,4,3))
    P('knob',grip(R,'thumb',14,18,True,0) if False else grip(R,'thumb',14,16,False),(6,7,6,7)); P('knobHot',grip(R,'thumbHot',14,16,False),(6,7,6,7))
    x,y=grid(16,16); o=rbox(x,y,0,0,16,16,4); P('scrollTrack',(np.broadcast_to(C(*tok['field'])*.8,(*x.shape,3)),sm(0,1,o)*.75),(5,)*4)
    P('handle',grip(R,'thumb',12,30,True),(4,12,4,12)); P('handleHot',grip(R,'thumbHot',12,30,True),(4,12,4,12)); P('handleH',grip(R,'thumb',30,12,False),(12,4,12,4)); P('handleHHot',grip(R,'thumbHot',30,12,False),(12,4,12,4))
    P('thumb',grip(R,'thumb',12,24,True,0),(4,6,4,6)); P('thumbHot',grip(R,'thumbHot',12,24,True,0),(4,6,4,6))
    P('barTop',strip(R,44,False,True),(4,4,4,4)); P('barStatus',strip(R,24,True,False),(4,4,4,4))
    q=strip(R,60,False,True); P('barRail',(q[0].transpose(1,0,2),q[1].T),(4,4,4,4))
    pl=24; fm=getattr(R,'frameMid',48)          # (a frame's side repeats after fm)
    if quiet: P('panelFrame',R.frame(48+2*pl,48+2*pl,3,0,5,True),(pl,)*4,1,0)
    else: P('panelFrame',R.frame(fm+2*pl,fm+2*pl,6,14,7),(pl,)*4,3,0)
    P('popup',R.frame(48+2*pl,48+2*pl,3,0,4),(pl,)*4,0,0); P('floatFrame',R.frame(48+2*pl,48+2*pl,4,0 if quiet else 10,5),(pl,)*4,0 if quiet else 2,0)
    st=[]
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
if __name__=='__main__':
    from concurrent.futures import ProcessPoolExecutor as E
    base=sys.argv[1] if len(sys.argv)>1 else os.path.join(os.path.dirname(os.path.abspath(__file__)),'skins')
    with E(3) as ex:
        [f.result() for f in [ex.submit(build,n,r,q,f'{base}/{n}-{"plated" if q else "full"}') for q in(False,True) for n,r in(('terran',terran),('protoss',protoss),('zerg',zerg))]]
