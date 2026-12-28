#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <stdio.h>

namespace {
constexpr auto cls=L"PlugPetControlCenter";
constexpr auto runKey=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr auto mon=L"PP_Monitor\\PP_Monitor.exe";
constexpr auto web=L"PlugPet.exe";
constexpr auto flash=L"PlugPetFlash.exe";
enum Action { Open=1, Toggle, Restart, Copy, Port, Lan, AutoWeb, Monitor,
              AutoMon, Log, Reload, Flash, Folder, Login, Exit, GitHub, Updates=17, DesktopUpdates, TerminalPage, PluginsPage, FirmwarePage=21 };
HWND window;
NOTIFYICONDATAW icon{};
wchar_t root[MAX_PATH], config[MAX_PATH], login[MAX_PATH+4];
UINT taskbar;
int port;
bool lan;

void warn(const wchar_t *text) {
    MessageBoxW(window,text,L"PlugPet",MB_ICONWARNING);
}
bool setting(const wchar_t *key,bool fallback=false) {
    return GetPrivateProfileIntW(L"Tray",key,fallback,config)!=0;
}
void save(const wchar_t *key,bool value) {
    if(!WritePrivateProfileStringW(L"Tray",key,value?L"1":L"0",config))
        warn(L"无法保存设置，请检查目录写入权限。");
}
bool autostart() {
    wchar_t value[MAX_PATH+4]{};
    DWORD bytes=sizeof(value);
    return !RegGetValueW(HKEY_CURRENT_USER,runKey,L"PlugPet",RRF_RT_REG_SZ,
                         nullptr,value,&bytes) && !lstrcmpiW(value,login);
}
void toggleLogin() {
    bool enabled=autostart();
    auto err=enabled? RegDeleteKeyValueW(HKEY_CURRENT_USER,runKey,L"PlugPet"):
        RegSetKeyValueW(HKEY_CURRENT_USER,runKey,L"PlugPet",REG_SZ,login,(lstrlenW(login)+1)*2);
    if(!err && !enabled) {
        // Retire only the previous login entry for this exact installation.
        wchar_t old[MAX_PATH+4]{}, expected[MAX_PATH+4];
        DWORD bytes=sizeof(old);
        swprintf(expected,MAX_PATH+4,L"\"%ls%ls\"",root,mon);
        if(!RegGetValueW(HKEY_CURRENT_USER,runKey,L"PlugPetMonitor",RRF_RT_REG_SZ,
                         nullptr,old,&bytes) && !lstrcmpiW(old,expected))
            RegDeleteKeyValueW(HKEY_CURRENT_USER,runKey,L"PlugPetMonitor");
    }
    if(err) warn(L"无法修改当前用户的启动项。");
}

// Match the executable path as well as the session. Other portable copies
// and processes with the same basename must not receive our commands.
int endpoint(HANDLE h,bool *access);
HANDLE process(const wchar_t *file) {
    wchar_t target[MAX_PATH];
    swprintf(target,MAX_PATH,L"%ls%ls",root,file);
    const wchar_t *base=wcsrchr(target,L'\\')+1;
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE) return nullptr;
    PROCESSENTRY32W p{};
    p.dwSize=sizeof(p);
    HANDLE found=nullptr;
    DWORD session,other;
    ProcessIdToSessionId(GetCurrentProcessId(),&session);
    for(BOOL ok=Process32FirstW(snapshot,&p);ok;ok=Process32NextW(snapshot,&p)) {
        if(lstrcmpiW(base,p.szExeFile) || !ProcessIdToSessionId(p.th32ProcessID,&other) || session!=other) continue;
        HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,p.th32ProcessID);
        if(!h) continue;
        wchar_t path[MAX_PATH];
        DWORD len=MAX_PATH;
        if(QueryFullProcessImageNameW(h,0,path,&len) && !lstrcmpiW(path,target) &&
           (file!=web || endpoint(h,nullptr))) {found=h;break;}
        CloseHandle(h);
    }
    CloseHandle(snapshot);
    return found;
}
HWND monitor() {
    HWND w=FindWindowW(L"PlugPetMonitorTrayWindow",nullptr);
    if(!w) return nullptr;
    DWORD pid=0;
    GetWindowThreadProcessId(w,&pid);
    HANDLE h=process(mon);
    if(!h) return nullptr;
    bool same=pid==GetProcessId(h);
    CloseHandle(h);
    return same?w:nullptr;
}
HANDLE launch(const wchar_t *file,const wchar_t *args=L"",bool console=false) {
    wchar_t line[2*MAX_PATH],dir[MAX_PATH];
    swprintf(line,2*MAX_PATH,L"\"%ls%ls\" %ls",root,file,args);
    swprintf(dir,MAX_PATH,L"%ls%ls",root,file);
    *wcsrchr(dir,L'\\')=0;
    STARTUPINFOW si{};
    si.cb=sizeof(si);
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(nullptr,line,nullptr,nullptr,FALSE,console?CREATE_NEW_CONSOLE:CREATE_NO_WINDOW,
                       nullptr,dir,&si,&pi)) {
        warn(L"启动失败，请检查发布目录是否完整。");
        return nullptr;
    }
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
void run(const wchar_t *file,bool console=false) {
    HANDLE h=process(file);
    if(!h) h=launch(file,L"",console);
    if(h) CloseHandle(h);
}
int endpoint(HANDLE h,bool *access=nullptr) {
    if(!h) return 0;
    wchar_t name[80];
    swprintf(name,80,L"Local\\PlugPet.WebUI.%lu",GetProcessId(h));
    HANDLE map=OpenFileMappingW(FILE_MAP_READ,FALSE,name);
    if(!map) return 0;
    auto data=(const int*)MapViewOfFile(map,FILE_MAP_READ,0,0,8);
    int result=0;
    if(data) {
        result=data[0];
        if(access) *access=data[1]!=0;
        UnmapViewOfFile(data);
    }
    CloseHandle(map);
    return result;
}
int status(bool *access=nullptr) {
    HANDLE h=process(web);
    int actual=endpoint(h,access);
    if(h) CloseHandle(h);
    return actual;
}
bool stopWeb() {
    HANDLE h=process(web);
    if(!h) return true;
    wchar_t name[80];
    swprintf(name,80,L"Local\\PlugPet.WebUI.%lu.stop",GetProcessId(h));
    HANDLE ev=OpenEventW(EVENT_MODIFY_STATE,FALSE,name);
    bool done=ev && SetEvent(ev) && WaitForSingleObject(h,2500)==WAIT_OBJECT_0;
    if(ev) CloseHandle(ev);
    CloseHandle(h);
    if(!done) warn(L"WebUI 尚未退出。请断开串口、停止投屏或等待烧录和更新完成。旧版服务请从原窗口关闭。");
    return done;
}
bool lowIntegrity() {
    HANDLE token;
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) return false;
    alignas(TOKEN_MANDATORY_LABEL) BYTE buffer[sizeof(TOKEN_MANDATORY_LABEL)+SECURITY_MAX_SID_SIZE];
    DWORD size;
    bool low=false;
    if(GetTokenInformation(token,TokenIntegrityLevel,buffer,sizeof(buffer),&size)) {
        auto sid=reinterpret_cast<TOKEN_MANDATORY_LABEL*>(buffer)->Label.Sid;
        low=*GetSidSubAuthority(sid,0)<SECURITY_MANDATORY_MEDIUM_RID;
    }
    CloseHandle(token);
    return low;
}
int startWeb(int desired,bool access) {
    HANDLE h=process(web);
    if(!h) {
        wchar_t args[80];
        swprintf(args,80,L"--port %d --host %ls",desired,access?L"0.0.0.0":L"127.0.0.1");
        SetEnvironmentVariableW(L"WEBUI_NO_BROWSER",L"1");
        SetEnvironmentVariableW(L"PLUGPET_TRAY",L"1");
        h=launch(web,args);
        SetEnvironmentVariableW(L"WEBUI_NO_BROWSER",nullptr);
        SetEnvironmentVariableW(L"PLUGPET_TRAY",nullptr);
    }
    if(!h) return 0;
    int actual=0;
    bool bound=false;
    for(int i=0;i<100 && WaitForSingleObject(h,40)==WAIT_TIMEOUT;i++)
        if((actual=endpoint(h,&bound))) break;
    DWORD code=STILL_ACTIVE;
    if(!actual) GetExitCodeProcess(h,&code);
    CloseHandle(h);
    if(!actual) {
        if(lowIntegrity()) {
            warn(L"托盘在 Windows 低完整性环境中运行，WebUI 无法启动。请退出托盘，将完整包解压到新的普通用户目录，再运行 PlugPet.exe。");
        } else if(code==STILL_ACTIVE) {
            warn(L"WebUI 仍在启动或版本不匹配。请稍后重试，或检查 PlugPet.exe 是否与托盘来自同一发布包。");
        } else {
            wchar_t msg[180];
            swprintf(msg,180,L"WebUI 启动失败（端口 %d，退出码 %lu）。请检查端口占用，或运行 Start_WebUI.bat 查看错误详情。",desired,code);
            warn(msg);
        }
    }
    else if(access && !bound) warn(L"局域网监听失败，当前仅允许本机访问。");
    return actual;
}
void openWeb(bool copy=false,const wchar_t *section=nullptr) {
    int actual=status();
    if(!actual && !copy) actual=startWeb(port,lan);
    if(!actual) return;
    wchar_t url[64]{};
    swprintf(url,64,L"http://127.0.0.1:%d/",actual);
    if(section) lstrcatW(url,section);
    if(!copy) { ShellExecuteW(window,L"open",url,nullptr,nullptr,SW_SHOW);return; }
    if(!OpenClipboard(window)) return;
    HGLOBAL mem=GlobalAlloc(GMEM_MOVEABLE,sizeof(url));
    if(mem) {
        void *dest=GlobalLock(mem);
        if(dest) {
            memcpy(dest,url,sizeof(url));
            GlobalUnlock(mem);
            EmptyClipboard();
            if(SetClipboardData(CF_UNICODETEXT,mem)) mem=nullptr;
        }
        if(mem) GlobalFree(mem);
    }
    CloseClipboard();
}
INT_PTR CALLBACK dialog(HWND dlg,UINT msg,WPARAM wp,LPARAM) {
    if(msg==WM_INITDIALOG) {
        SetDlgItemInt(dlg,10,port,FALSE);
        SendDlgItemMessageW(dlg,10,EM_SETLIMITTEXT,5,0);
        return TRUE;
    }
    if(msg!=WM_COMMAND) return FALSE;
    if(LOWORD(wp)==IDCANCEL) EndDialog(dlg,0);
    else if(LOWORD(wp)==IDOK) {
        UINT n=GetDlgItemInt(dlg,10,nullptr,FALSE);
        if(n && n<=65535) EndDialog(dlg,n);
        else MessageBoxW(dlg,L"请输入 1 到 65535 之间的端口号。",L"PlugPet",MB_ICONWARNING);
    } else return FALSE;
    return TRUE;
}
void configure(int n,bool access) {
    if(n<=0) return;
    bool previous=lan;
    int old=status(&previous);
    if(port==n && lan==access && (!old || (old==n && previous==access))) return;
    if(old) {
        if(!stopWeb()) return;
        if(startWeb(n,access)!=n) {
            if(!status()) startWeb(old,previous);
            return;
        }
    }
    FILE *fp=_wfopen(L"webui.port",L"wb");
    bool ok=fp && fprintf(fp,"%d\n",n)>0;
    if(fp && fclose(fp)) ok=false;
    if(!ok) warn(L"端口未保存，请检查发布目录权限。");
    port=n;
    lan=access;
    save(L"Lan",lan);
}

void dispatch(int cmd) {
    HWND m=monitor();
    switch(cmd) {
    case Open: openWeb(); break;
    case Toggle: if(status()) stopWeb(); else startWeb(port,lan); break;
    case Restart: if(stopWeb()) startWeb(port,lan); break;
    case Copy: openWeb(true); break;
    case Port: configure((int)DialogBoxW(GetModuleHandleW(L"PlugPetBus.dll"),MAKEINTRESOURCEW(102),window,dialog),lan); break;
    case Lan: configure(port,!lan); break;
    case AutoWeb: save(L"Web",!setting(L"Web")); break;
    case AutoMon: save(L"Monitor",!setting(L"Monitor",true)); break;
    case Monitor: if(m) PostMessageW(m,WM_CLOSE,0,0); else run(mon); break;
    case Log: if(m) PostMessageW(m,WM_APP+1,1,WM_LBUTTONDBLCLK); break;
    case Reload: if(m) PostMessageW(m,WM_COMMAND,0x4D01,0); break;
    case Flash:
        if(status() && (MessageBoxW(window,L"有线烧录需释放串口。先关闭 WebUI 服务？",L"PlugPet",MB_OKCANCEL)!=IDOK || !stopWeb())) break;
        if(m) {
            if(MessageBoxW(window,L"烧录前需要释放串口。停止行为监控并打开烧录工具？",L"PlugPet",MB_OKCANCEL)!=IDOK) break;
            HANDLE h=process(mon);
            PostMessageW(m,WM_CLOSE,0,0);
            if(h) {
                DWORD result=WaitForSingleObject(h,3000);
                CloseHandle(h);
                if(result!=WAIT_OBJECT_0) {warn(L"请等待监控退出。");break;}
            }
        }
        run(flash,true); break;
    case Folder: ShellExecuteW(window,L"open",L"sdcard",nullptr,root,SW_SHOW);break;
    case Login: toggleLogin();break;
    case Exit: {
        HANDLE h=process(flash);
        if(h){ CloseHandle(h);warn(L"请先完成烧录并关闭烧录工具。");break; }
        if(!stopWeb()) break;
        if(m) PostMessageW(m,WM_CLOSE,0,0);
        DestroyWindow(window);
        break;
    }
    case DesktopUpdates: { HANDLE updater=launch(web,L"--update"); if(updater) CloseHandle(updater); }break;
    case FirmwarePage: openWeb(false,L"#firmware");break;
    case Updates: openWeb(false,L"#updates");break;
    case PluginsPage: openWeb(false,L"#plugins");break;
    case TerminalPage: openWeb(false,L"#terminal");break;
    case GitHub:
        if(reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",L"https://github.com/yukModule/PlugPet",
                                                   nullptr,nullptr,SW_SHOWNORMAL))<=32)
            warn(L"无法打开项目主页，请检查默认浏览器设置。");
        break;
    }
}
void item(HMENU menu,int id,const wchar_t *label,bool checked=false,bool enabled=true) {
    AppendMenuW(menu,MF_STRING|(checked?MF_CHECKED:0)|(enabled?0:MF_GRAYED),id,label);
}
void refreshTip() {
    int actual=status();
    wchar_t webState[42]=L"WebUI 已停止";
    if(actual) swprintf(webState,42,L"WebUI :%d",actual);
    wchar_t tip[128];
    swprintf(tip,128,L"PlugPet  ·  %ls  ·  监控%ls\n双击打开控制面板，中键打开串口终端",
             webState,monitor()?L"运行中":L"已停止");
    if(lstrcmpW(icon.szTip,tip)) {
        lstrcpynW(icon.szTip,tip,128);
        Shell_NotifyIconW(NIM_MODIFY,&icon);
    }
}
void menu() {
    bool access=lan;
    int actual=status(&access);
    bool active=monitor()!=nullptr;
    HMENU main=CreatePopupMenu(),w=CreatePopupMenu(),m=CreatePopupMenu();
    HMENU settings=CreatePopupMenu();
    item(main,Open,L"打开控制面板\t双击");
    item(main,PluginsPage,L"插件管理");
    item(main,TerminalPage,L"串口终端\t中键");
    SetMenuDefaultItem(main,Open,FALSE);
    AppendMenuW(main,MF_SEPARATOR,0,nullptr);
    item(m,Monitor,active?L"停止行为监控":L"启动行为监控");
    item(m,AutoMon,L"随 PlugPet 启动",setting(L"Monitor",true));
    item(m,Reload,L"重载插件",false,active);
    item(m,Log,L"运行日志",false,active);
    AppendMenuW(main,MF_POPUP,(UINT_PTR)m,active?L"行为监控 · 运行中":L"行为监控 · 已停止");
    item(w,Toggle,actual?L"停止服务":L"启动服务");
    item(w,AutoWeb,L"随 PlugPet 启动",setting(L"Web"));
    item(w,Copy,L"复制本机地址",false,actual);
    item(w,Restart,L"重启服务",false,actual);
    AppendMenuW(w,MF_SEPARATOR,0,nullptr);
    wchar_t label[96];
    swprintf(label,96,L"设置端口…\t%d",port);
    item(w,Port,label);
    item(w,Lan,L"允许局域网访问",lan);
    swprintf(label,96,L"WebUI · %ls :%d",access?L"局域网":L"本机",actual);
    AppendMenuW(main,MF_POPUP,(UINT_PTR)w,actual?label:L"WebUI · 已停止");
    AppendMenuW(main,MF_SEPARATOR,0,nullptr);
    item(main,Flash,L"固件烧录…");
    item(main,Folder,L"打开资源目录");
    AppendMenuW(main,MF_SEPARATOR,0,nullptr);
    item(settings,Login,L"开机自启",autostart());
    AppendMenuW(settings,MF_SEPARATOR,0,nullptr);
    item(main,DesktopUpdates,L"检查所有更新…");
    item(settings,Updates,L"WebUI 更新…");
    item(settings,GitHub,L"GitHub");
    AppendMenuW(main,MF_POPUP,(UINT_PTR)settings,L"设置与更新");
    item(main,Exit,L"退出 PlugPet");
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(window);
    int cmd=TrackPopupMenu(main,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,window,nullptr);
    DestroyMenu(main);
    PostMessageW(window,WM_NULL,0,0);
    if(cmd) dispatch(cmd);
}
LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(taskbar && msg==taskbar) Shell_NotifyIconW(NIM_ADD,&icon);
    switch(msg) {
    case WM_APP+1:
        if(lp==WM_MOUSEMOVE) {
            static ULONGLONG last=0;
            ULONGLONG now=GetTickCount64();
            if(!last || now-last>3000) { last=now; refreshTip(); }
        }
        if(lp==WM_MBUTTONUP) openWeb(false,L"#terminal");
        if(lp==WM_RBUTTONUP || lp==WM_CONTEXTMENU) menu();
        if(lp==WM_LBUTTONDBLCLK) openWeb();
        return 0;
    case WM_COMMAND: dispatch(LOWORD(wp));return 0;
    case WM_CLOSE: dispatch(Exit);return 0;
    case WM_DESTROY: Shell_NotifyIconW(NIM_DELETE,&icon);PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
}
extern "C" __declspec(dllexport) int WINAPI pp_tray(const char *args) {
    HINSTANCE instance=GetModuleHandleW(L"PlugPetBus.dll");
    HANDLE singleton=CreateMutexW(nullptr,FALSE,L"Local\\PlugPetControlCenter");
    if(!singleton) return 1;
    if(GetLastError()==ERROR_ALREADY_EXISTS) {
        HWND existing=FindWindowW(cls,nullptr);
        if(existing) PostMessageW(existing,WM_COMMAND,Open,0);
        return 0;
    }
    DWORD n=GetModuleFileNameW(nullptr,root,MAX_PATH);
    if(!n || n>=MAX_PATH-40) {warn(L"安装路径过长。");return 1;}
    swprintf(login,MAX_PATH+4,L"\"%ls\"",root);
    wcsrchr(root,L'\\')[1]=0;
    if(!SetCurrentDirectoryW(root)) return 1;
    // Resume the modules that were active, without modifying login preferences.
    int resume=-1;
    if(args && !strncmp(args,"--resume=",9) && args[9]>='0' && args[9]<='3' && !args[10])
        resume=args[9]-'0';
    if(resume<0 && GetFileAttributesW(L".plugpet-update\\pending")!=INVALID_FILE_ATTRIBUTES) {
        { HANDLE updater=launch(web,L"--update"); if(updater) CloseHandle(updater); }
        return 0;
    }
    swprintf(config,MAX_PATH,L"%lsPlugPet.ini",root);
    FILE *fp=_wfopen(L"webui.port",L"rb");
    if(fp) {if(fscanf(fp,"%5d",&port)!=1) port=0;fclose(fp);}
    if(port<1 || port>65535) port=8765;
    lan=setting(L"Lan",true);
    WNDCLASSW wc{};
    wc.hInstance=instance;wc.lpfnWndProc=proc;wc.lpszClassName=cls;
    if(!RegisterClassW(&wc)) return 1;
    window=CreateWindowW(cls,L"PlugPet",0,0,0,0,0,nullptr,nullptr,instance,nullptr);
    if(!window) return 1;
    taskbar=RegisterWindowMessageW(L"TaskbarCreated");
    icon.cbSize=sizeof(icon);icon.hWnd=window;icon.uID=1;
    icon.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
    icon.uCallbackMessage=WM_APP+1;
    icon.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));
    lstrcpyW(icon.szTip,L"PlugPet · 双击打开控制面板");
    if(!Shell_NotifyIconW(NIM_ADD,&icon)) {warn(L"无法创建通知图标，请在桌面就绪后重试。");return 1;}
    HWND m=monitor();
    if(m) PostMessageW(m,WM_APP+10,0,0);
    else if(resume<0 ? setting(L"Monitor",true) : (resume&1)) run(mon);
    if(resume<0 ? setting(L"Web") : (resume&2)) startWeb(port,lan);
    MSG msg;
    while(GetMessageW(&msg,nullptr,0,0)>0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CloseHandle(singleton);
    return 0;
}
