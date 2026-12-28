// SPDX-License-Identifier: MPL-2.0
#define NOMINMAX
#include <windows.h>
static bool refuse=false;
LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM p,LPARAM l){if(m==WM_CLOSE){if(!refuse)DestroyWindow(w);return 0;}if(m==WM_DESTROY){PostQuitMessage(0);return 0;}return DefWindowProcW(w,m,p,l);}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,LPWSTR args,int){refuse=wcsstr(args,L"--refuse")!=nullptr;WNDCLASSW c{};c.hInstance=h;c.lpfnWndProc=Proc;c.lpszClassName=L"RWOwnedFixture";if(!RegisterClassW(&c))return 1;auto w=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,c.lpszClassName,L"RW synthetic fixture",WS_OVERLAPPEDWINDOW,-30000,-30000,120,90,nullptr,nullptr,h,nullptr);if(!w)return 2;ShowWindow(w,SW_SHOWNOACTIVATE);MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}return 0;}
