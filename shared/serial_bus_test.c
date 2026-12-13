/* gcc serial_bus_test.c -o bus-test.exe && bus-test.exe
 * Real Windows IPC and duplicate handles, duplex byte pipe instead of hardware. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>

static int role;
static wchar_t pipe_name[96], com[40], sync_name[96];
static HANDLE mock_open(void)
{
    return CreateFileW(pipe_name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
}
static BOOL partial(HANDLE h, const char *s, DWORD n, DWORD *done)
{
    return WriteFile(h, s, n > 3 ? 3 : n, done, NULL);
}
#define PP_ROLE role
#define GetFileType(...) FILE_TYPE_CHAR
#define CreateFileW(...) mock_open()
#define WriteFile(h,s,n,d,o) partial(h,s,n,d)
#define GetCommState(...) TRUE
#define SetCommState(...) TRUE
#define SetCommTimeouts(...) TRUE
#define SetupComm(...) TRUE
#define PurgeComm(...) TRUE
#include "serial_bus.h"
#undef CreateFileW
#undef WriteFile

static void send_commands(HANDLE port)
{
    for (int i = 0; i < 100; ++i)
        assert(pp_write(port,role ? "monitor\n" : "desktop\n",8));
}
static void run(int child, unsigned id)
{
    swprintf(pipe_name,96,L"\\\\.\\pipe\\PlugPet.Test.%u",id);
    swprintf(com,40,L"\\\\.\\COM99%u",id);
    swprintf(sync_name,96,L"Local\\PlugPet.Test.%u",id);
    HANDLE ready = CreateEventW(NULL,TRUE,FALSE,sync_name);
    wcscat(sync_name,L".rx");
    HANDLE rx = CreateEventW(NULL,TRUE,FALSE,sync_name);
    HANDLE server = INVALID_HANDLE_VALUE;
    if (!child) {
        server = CreateNamedPipeW(pipe_name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE,
                                  1,65536,65536,0,NULL);
        assert(server != INVALID_HANDLE_VALUE);
    }
    HANDLE port = pp_open(com);
    assert(port != INVALID_HANDLE_VALUE && pp_active(com+4));
    DWORD n;
    char buf[1601];
    if (child) {
        SetEvent(ready);
        send_commands(port);
        assert(WaitForSingleObject(rx,3000)==WAIT_OBJECT_0);
        assert(pp_read(port,buf,8,&n) && n==8 && !memcmp(buf,"bk:esp\r\n",8));
        assert(pp_read(port,buf,8,&n) && n==8 && !memcmp(buf,"sa:list\n",8));
        assert(pp_write(port,"alive\n",6));
    } else {
        wchar_t exe[MAX_PATH],args[512];
        GetModuleFileNameW(NULL,exe,MAX_PATH);
        swprintf(args,512,L"\"%ls\" %d %u",exe,1-role,id);
        PROCESS_INFORMATION pi={0};
        STARTUPINFOW si={0}; si.cb=sizeof(si);
        assert(CreateProcessW(exe,args,NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi));
        assert(WaitForSingleObject(ready,3000)==WAIT_OBJECT_0);
        send_commands(port);
        DWORD total=0;
        while (total<1600) {
            assert(ReadFile(server,buf+total,1600-total,&n,NULL) && n);
            total+=n;
        }
        int a=0,b=0;
        for (int i=0;i<1600;i+=8) {
            if (!memcmp(buf+i,"monitor\n",8)) ++a;
            if (!memcmp(buf+i,"desktop\n",8)) ++b;
        }
        assert(a==100 && b==100);
        assert(WriteFile(server,"bk:esp\r\n",8,&n,NULL));
        assert(pp_read(port,buf,8,&n) && n==8 && !memcmp(buf,"bk:esp\r\n",8));
        pp_close(port);
        assert(WriteFile(server,"sa:list\n",8,&n,NULL));
        SetEvent(rx);
        assert(WaitForSingleObject(pi.hProcess,3000)==WAIT_OBJECT_0);
        DWORD code;
        assert(GetExitCodeProcess(pi.hProcess,&code) && !code);
        assert(ReadFile(server,buf,6,&n,NULL) && n==6 && !memcmp(buf,"alive\n",6));
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CloseHandle(server);
    }
    if (child) pp_close(port);
    CloseHandle(rx);
    CloseHandle(ready);
}
int main(int argc,char **argv)
{
    if (argc==3) {
        role=atoi(argv[1]);
        run(1,atoi(argv[2]));
    } else {
        for (role=0;role<2;role++) run(0,GetCurrentProcessId()+role);
        puts("PASS both startup orders, partial writes, broadcast, disconnect");
    }
    return 0;
}
