/* x86_64-w64-mingw32-gcc -O2 -static -mwindows windows_front.c -o front.exe, for windows_bench.py --front */
/* Give the game window the foreground, as a player's click would. */
#include <windows.h>
#define REAL_PIXELS() do { FARPROC f = GetProcAddress(GetModuleHandleA("user32.dll"), "SetProcessDpiAwarenessContext"); if (f) ((BOOL (WINAPI*)(HANDLE))(void*)f)((HANDLE)-4); } while (0)
#include <stdio.h>
int main(int n,char**v){(void)n; REAL_PIXELS();HWND h=0;for(int i=0;i<300&&!h;i++){h=FindWindowA("ps3recomp_opengl",0);Sleep(100);}
 Sleep(3000);for(int i=0;i<10&&GetForegroundWindow()!=h;i++){DWORD t=GetWindowThreadProcessId(GetForegroundWindow(),0);AttachThreadInput(GetCurrentThreadId(),t,TRUE);keybd_event(VK_MENU,0,0,0);keybd_event(VK_MENU,0,KEYEVENTF_KEYUP,0);SetForegroundWindow(h);BringWindowToTop(h);AttachThreadInput(GetCurrentThreadId(),t,FALSE);Sleep(500);}
 RECT r={0};GetWindowRect(h,&r);FILE*f=fopen(v[1],"w");if(f){fprintf(f,"front=%d window=%p rect=%ld,%ld,%ld,%ld style=%lx\n",GetForegroundWindow()==h,(void*)h,r.left,r.top,r.right,r.bottom,(long)GetWindowLongA(h,GWL_STYLE));fclose(f);}return 0;}
