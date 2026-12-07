
import ctypes, sys
from ctypes import wintypes as wt
class DM(ctypes.Structure):
    _fields_=[('n',ctypes.c_wchar*32),('sv',wt.WORD),('dv',wt.WORD),('sz',wt.WORD),('de',wt.WORD),('f',wt.DWORD),
    ('px',ctypes.c_long),('py',ctypes.c_long),('o',wt.DWORD),('fo',wt.DWORD),('c',ctypes.c_short),('d',ctypes.c_short),('y',ctypes.c_short),('t',ctypes.c_short),('cl',ctypes.c_short),
    ('fn',ctypes.c_wchar*32),('lg',wt.WORD),('bpp',wt.DWORD),('w',wt.DWORD),('h',wt.DWORD),('fl',wt.DWORD),('fr',wt.DWORD),('rest',ctypes.c_byte*32)]
assert ctypes.sizeof(DM)==220, ctypes.sizeof(DM)
u=ctypes.windll.user32
m=DM(); m.sz=220
assert u.EnumDisplaySettingsW(None,-1,ctypes.byref(m))
print('current',m.w,m.h,m.fr)
if len(sys.argv)>1:
    m.fr=int(sys.argv[1]); m.f=0x400000|0x80000|0x100000
    r=u.ChangeDisplaySettingsW(ctypes.byref(m),0)
    print('result',r)
    u.EnumDisplaySettingsW(None,-1,ctypes.byref(m)); print('now',m.w,m.h,m.fr)
