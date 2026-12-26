#include "main.cpp"
#include <psapi.h>
int main() {
    GetCurrentDirectoryW(MAX_PATH,root);
    lstrcatW(root,L"\\");
    if(GetFileAttributesW(L"tray-test-only") == INVALID_FILE_ATTRIBUTES || FindWindowW(cls,nullptr) || FindWindowW(L"PlugPetMonitorTrayWindow",nullptr)) return 10;
    swprintf(config,MAX_PATH,L"%lsPlugPet.ini",root);
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=proc;
    wc.lpszClassName=cls;
    RegisterClassW(&wc);
    window=CreateWindowW(cls,L"PlugPet Test",0,0,0,0,0,nullptr,nullptr,wc.hInstance,nullptr);
    if(!window || status() || monitor()) return 1;
    PROCESS_MEMORY_COUNTERS mem{};
    GetProcessMemoryInfo(GetCurrentProcess(),&mem,sizeof(mem));
    printf("test working set %zu\n",mem.WorkingSetSize);
    configure(28765,false);
    if(status()) return 2;
    dispatch(Toggle);
    if(status()!=28765) return 3;
    configure(28766,false);
    if(status()!=28766) return 4;
    dispatch(Restart);
    if(status()!=28766) return 5;
    dispatch(Toggle);
    if(status()) return 6;
    puts("WebUI start / port change / restart / stop OK");
    dispatch(Monitor);
    Sleep(900);
    if(!monitor()) return 7;
    dispatch(Reload);
    dispatch(Monitor);
    Sleep(1200);
    if(monitor()) return 8;
    dispatch(Exit);
    puts("Monitor start / reload / stop OK");
    return 0;
}
