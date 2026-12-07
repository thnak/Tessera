
import ctypes, ctypes.wintypes as wt, subprocess, sys, time, json, statistics, os, argparse
u32=ctypes.windll.user32; g32=ctypes.windll.gdi32; k32=ctypes.windll.kernel32
try: ctypes.windll.shcore.SetProcessDpiAwareness(2)
except Exception: pass
W,H=1280,800
ap=argparse.ArgumentParser(); ap.add_argument('--exe'); ap.add_argument('--cwd'); ap.add_argument('--rows',type=int,default=300)
ap.add_argument('--reps',type=int,default=15); ap.add_argument('--probe',action='store_true'); ap.add_argument('--only',default='')
ap.add_argument('--name'); ap.add_argument('--out'); ap.add_argument('--extra',default='')
a=ap.parse_args()
args=[a.exe,'--rows',str(a.rows)]+([x for x in a.extra.split()] if a.extra else [])
p=subprocess.Popen(args,cwd=a.cwd)
class RECT(ctypes.Structure): _fields_=[('l',ctypes.c_long),('t',ctypes.c_long),('r',ctypes.c_long),('b',ctypes.c_long)]
def find():
    res=[]
    cb=ctypes.WINFUNCTYPE(ctypes.c_bool,wt.HWND,wt.LPARAM)
    def f(h,_):
        pid=wt.DWORD(); u32.GetWindowThreadProcessId(h,ctypes.byref(pid))
        if pid.value==p.pid and u32.IsWindowVisible(h):
            b=ctypes.create_unicode_buffer(256); u32.GetWindowTextW(h,b,256); res.append((h,b.value))
        return True
    u32.EnumWindows(cb(f),0); return res
hwnd=None
for _ in range(200):
    ws=find()
    named=[w for w in ws if w[1]]
    if named: hwnd=named[0][0]; break
    time.sleep(0.1)
if not hwnd: print('no window'); p.terminate(); sys.exit(1)
time.sleep(1.5)
u32.ShowWindow(hwnd,9); u32.SetForegroundWindow(hwnd)
# An active IME (for example Vietnamese Telex) swallows typed letters: ask for the US layout first.
u32.PostMessageW(hwnd,0x50,0,0x04090409)
# size so client = WxH at (0,0)
r=RECT(0,0,W,H); style=u32.GetWindowLongW(hwnd,-16); ex=u32.GetWindowLongW(hwnd,-20)
u32.AdjustWindowRectEx(ctypes.byref(r),style,False,ex)
u32.SetWindowPos(hwnd,-1,0,0,r.r-r.l,r.b-r.t,0x0040)
time.sleep(1.0)
cr=RECT(); u32.GetClientRect(hwnd,ctypes.byref(cr))
class PT(ctypes.Structure): _fields_=[('x',ctypes.c_long),('y',ctypes.c_long)]
o=PT(0,0); u32.ClientToScreen(hwnd,ctypes.byref(o))
OX,OY=o.x,o.y
print('window',find(),'client',cr.r,cr.b,'origin',OX,OY,'dpi',u32.GetDpiForWindow(hwnd),flush=True)
sdc=u32.GetDC(0)
def pix(x,y):
    c=g32.GetPixel(sdc,OX+x,OY+y); return ((c&255)<<16)|(c&0xff00)|((c>>16)&255)
class BMI(ctypes.Structure): _fields_=[('sz',wt.DWORD),('w',ctypes.c_long),('h',ctypes.c_long),('pl',wt.WORD),('bpp',wt.WORD),('comp',wt.DWORD),('si',wt.DWORD),('a',ctypes.c_long),('b',ctypes.c_long),('c',wt.DWORD),('d',wt.DWORD)]
class Cap:
    def __init__(s,roi):
        s.x,s.y,s.w,s.h=roi; s.mdc=g32.CreateCompatibleDC(sdc); s.bm=g32.CreateCompatibleBitmap(sdc,s.w,s.h); g32.SelectObject(s.mdc,s.bm)
        s.buf=ctypes.create_string_buffer(s.w*s.h*4); s.bmi=BMI(40,s.w,-s.h,1,32,0,0,0,0,0,0)
    def grab(s):
        g32.BitBlt(s.mdc,0,0,s.w,s.h,sdc,OX+s.x,OY+s.y,0x00CC0020|0x40000000)
        g32.GetDIBits(s.mdc,s.bm,0,s.h,s.buf,ctypes.byref(s.bmi),0); return s.buf.raw
APP_CHECKS=[(120,600,0x111827),(600,10,0xffffff),(252,400,0xf3f4f6),(700,104,0xffffff),(500,250,0xffffff),(1100,574,0xf9fafb),(1060,674,0xffffff),(200,232,0x111827),(200,100,0x1f2937)]
def close(a,b,t=8): return all(abs(((a>>k)&255)-((b>>k)&255))<=t for k in (0,8,16))
def move(x,y): u32.SetCursorPos(OX+x,OY+y)
def click(x,y):
    move(x,y); time.sleep(0.02); u32.mouse_event(2,0,0,0,0); time.sleep(0.02); u32.mouse_event(4,0,0,0,0)
def press():
    u32.mouse_event(2,0,0,0,0); u32.mouse_event(4,0,0,0,0)
def key(vk):
    u32.keybd_event(vk,0,0,0); u32.keybd_event(vk,0,2,0)
def proc_cpu():
    h=k32.OpenProcess(0x1000,False,p.pid); c=ctypes.c_ulonglong(); k32.QueryProcessCycleTime(h,ctypes.byref(c)); k32.CloseHandle(h)
    return c.value/1e6  # Mcycles
def settle(cap,quiet=0.25,limit=3.0):
    t=time.perf_counter(); last=cap.grab(); lt=t
    while time.perf_counter()-t<limit:
        time.sleep(0.01); cur=cap.grab()
        if cur!=last: last=cur; lt=time.perf_counter()
        elif time.perf_counter()-lt>=quiet: break
    return last
def measure(cap,act,prep):
    """prep() puts the app in the base state; act() sends the input. Returns (latency_ms, cpu_ms) or None"""
    prep(); base=settle(cap)
    c0=proc_cpu(); t0=time.perf_counter(); act()
    while time.perf_counter()-t0<2.0:
        if cap.grab()!=base:
            t1=time.perf_counter(); break
    else: return None
    time.sleep(0.1); c1=proc_cpu()
    return ((t1-t0)*1e3,c1-c0)
def run_step(name,roi,act,prep):
    cap=Cap(roi); out=[]
    for i in range(a.reps+2):
        m=measure(cap,act,prep)
        if m is None: out.append(None)
        else: out.append(m)
        settle(cap,0.15)
    ok=[m for m in out[2:] if m]
    res={'ok':len(ok),'of':a.reps}
    if ok:
        L=sorted(m[0] for m in ok); C=sorted(m[1] for m in ok)
        res.update(lat_p50=round(statistics.median(L),1),lat_p90=round(L[int(len(L)*0.9)-1],1),lat_min=round(L[0],1),cpu_p50=round(statistics.median(C),1))
    return res
PARK=(500,32)
def nav(i): return (120,80+44*i+20)
if a.probe:
    bad=[(x,y,hex(c),hex(pix(x,y))) for x,y,c in APP_CHECKS if not close(pix(x,y),c)]
    print('layout mismatches',bad); p.terminate(); sys.exit(0)
move(*PARK); time.sleep(0.5)
bad=[(x,y,hex(c),hex(pix(x,y))) for x,y,c in APP_CHECKS if not close(pix(x,y),c)]
results={'layout_mismatch':len(bad)}
def hover_step(name,at,away,roi):
    return run_step(name,roi,lambda:move(*at),lambda:move(*away))
def click_step(name,at,roi,undo=None):
    u=undo or at
    return run_step(name,roi,lambda:click(*at),lambda:None) if False else toggle(name,at,roi,undo)
def toggle(name,at,roi,undo=None):
    cap=Cap(roi); out=[]; state=[False]
    for i in range(a.reps+2):
        move(*at); time.sleep(0.06); base=settle(cap); c0=proc_cpu(); t0=time.perf_counter(); press()
        while time.perf_counter()-t0<2.0:
            if cap.grab()!=base: t1=time.perf_counter(); break
        else: out.append(None); click(*(undo or at)); settle(cap,0.2); continue
        time.sleep(0.1); c1=proc_cpu(); out.append(((t1-t0)*1e3,c1-c0))
        settle(cap,0.2); click(*(undo or at)); move(*PARK); settle(cap,0.2)
    ok=[m for m in out[2:] if m]; res={'ok':len(ok),'of':a.reps}
    if ok:
        L=sorted(m[0] for m in ok); C=sorted(m[1] for m in ok)
        res.update(lat_p50=round(statistics.median(L),1),lat_p90=round(L[max(0,int(len(L)*0.9)-1)],1),lat_min=round(L[0],1),cpu_p50=round(statistics.median(C),1))
    return res
rowy=lambda r:596+r*52+26
steps={
 'hover-nav':lambda:hover_step('hover-nav',(120,80+44*3+20),(120,80+44*5+20),(12,80+44*3,216,40)),
 'hover-row':lambda:hover_step('hover-row',(760,rowy(1)),(760,rowy(3)),(264,596+52,992,52)),
 'click-compare':lambda:toggle('click-compare',(1216,426),(284,288,600,228)),
 'click-filter':lambda:toggle('click-filter',(949,384),(264,596+52,992,800-596-52)),
 'click-sort':lambda:toggle('click-sort',(264+848+90,552+22),(264,596,992,204)),
 'click-menu':lambda:toggle('click-menu',(1148,32),(1100,54,160,126)),
 'page-messages':lambda:toggle('page-messages',nav(6),(240,64,1040,736),nav(0)),
}
for n,f in steps.items():
    if a.only and n not in a.only.split(','): continue
    try: results[n]=f()
    except Exception as e: results[n]={'error':repr(e)}
    move(*PARK); print(n,results[n],flush=True)
# key-search: click the search box, type z, filtered rows disappear
if not a.only or 'key-search' in a.only:
    cap=Cap((264,596,992,204)); out=[]
    for i in range(a.reps+2):
        click(816,32); time.sleep(0.2); base=settle(cap); c0=proc_cpu(); t0=time.perf_counter(); key(0x5A)
        t1=None
        while time.perf_counter()-t0<2.0:
            if cap.grab()!=base: t1=time.perf_counter(); break
        if t1: time.sleep(0.1); out.append(((t1-t0)*1e3,proc_cpu()-c0))
        key(0x08); settle(cap,0.25); move(*PARK); click(*PARK); settle(cap,0.15)
    ok=out[2:]
    if ok:
        L=sorted(m[0] for m in ok); C=sorted(m[1] for m in ok)
        results['key-search']={'ok':len(ok),'of':a.reps,'lat_p50':round(statistics.median(L),1),'lat_p90':round(L[max(0,int(len(L)*0.9)-1)],1),'lat_min':round(L[0],1),'cpu_p50':round(statistics.median(C),1)}
    else: results['key-search']={'ok':0}
    print('key-search',results['key-search'],flush=True)
results['name']=a.name; results['rows']=a.rows; results['bad_layout']=bad
if a.out: open(a.out,'w').write(json.dumps(results,indent=1))
p.terminate()
