/* Loaded only by the local WebUI host. Single-threaded HTTP dispatcher. */
#define PP_ROLE 0
#include "../../shared/serial_bus.h"
#define API __declspec(dllexport)
static HANDLE serial = INVALID_HANDLE_VALUE;

API int active(const wchar_t *name) { return pp_active(name); }

API int attach(const wchar_t *name) {
    wchar_t path[48];
    if (serial != INVALID_HANDLE_VALUE || wcslen(name)>32) return 0;
    swprintf(path,48,L"\\\\.\\%ls",name);
    serial=pp_open(path);
    return serial!=INVALID_HANDLE_VALUE;
}

API void detach(void) {
    if(serial!=INVALID_HANDLE_VALUE) pp_close(serial);
    serial=INVALID_HANDLE_VALUE;
}

API int exchange(char *out,int cap,const char *data,int size) {
    if(serial==INVALID_HANDLE_VALUE) return -1;
    if(size && !pp_write(serial,data,size)) return -1;
    DWORD total=0;
    while(total<(DWORD)cap){
        DWORD n;
        if(!pp_read(serial,out+total,cap-total,&n)) return -1;
        if(!n) break;
        total+=n;
    }
    return (int)total;
}

API int tray(DWORD pid,int exit_requested) {
    HWND hwnd=NULL;
    while((hwnd=FindWindowExW(NULL,hwnd,L"PlugPetMonitorTrayWindow",NULL))){
        DWORD owner=0;
        GetWindowThreadProcessId(hwnd,&owner);
        if(owner==pid) return PostMessageW(hwnd,WM_COMMAND,exit_requested?0x4D02:0x4D01,0);
    }
    return 0;
}
