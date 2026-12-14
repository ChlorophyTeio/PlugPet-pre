/* One synchronous COM file object per port. Both processes own a reference.
 * The mutex covers complete writes and the shared RX history, never a wait
 * for a reply. No server, polling thread, or cross-process pointers. */
#pragma once
#include <windows.h>
#include <stdint.h>
#include <wchar.h>
#include <string.h>

#define PP_RX_SIZE 32768u
typedef struct {
    uint64_t handle;
    DWORD pid;
    DWORD reserved;
} pp_endpoint;
typedef struct {
    pp_endpoint peer[2];
    uint64_t end;
    unsigned char rx[PP_RX_SIZE];
} pp_history;
static struct {
    HANDLE lock, mapping;
    pp_history *history;
    uint64_t cursor;
    int skip;
} pp_bus;

static int pp_lock(void)
{
    DWORD r = WaitForSingleObject(pp_bus.lock, 1500);
    return r == WAIT_OBJECT_0 || r == WAIT_ABANDONED;
}

static void pp_unmap(void)
{
    if (pp_bus.history) UnmapViewOfFile(pp_bus.history);
    if (pp_bus.mapping) CloseHandle(pp_bus.mapping);
    if (pp_bus.lock) CloseHandle(pp_bus.lock);
    memset(&pp_bus, 0, sizeof(pp_bus));
}

static HANDLE pp_copy_port(pp_endpoint peer)
{
    if (!peer.pid || peer.pid == GetCurrentProcessId()) return INVALID_HANDLE_VALUE;
    HANDLE process = OpenProcess(PROCESS_DUP_HANDLE, FALSE, peer.pid);
    if (!process) return INVALID_HANDLE_VALUE;
    HANDLE port = INVALID_HANDLE_VALUE;
    BOOL ok = DuplicateHandle(process, (HANDLE)(uintptr_t)peer.handle,
                              GetCurrentProcess(), &port, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CloseHandle(process);
    if (!ok) return INVALID_HANDLE_VALUE;
    DCB dcb;
    memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (GetFileType(port) != FILE_TYPE_CHAR || !GetCommState(port, &dcb)) {
        CloseHandle(port);
        return INVALID_HANDLE_VALUE;
    }
    return port;
}

static BOOL pp_configure(HANDLE port)
{
    DCB dcb;
    COMMTIMEOUTS to;
    memset(&dcb, 0, sizeof(dcb));
    memset(&to, 0, sizeof(to));
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(port, &dcb)) return FALSE;
    dcb.BaudRate = CBR_115200;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = dcb.fOutxCtsFlow = dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = DTR_CONTROL_DISABLE;
    dcb.fRtsControl = RTS_CONTROL_DISABLE;
    dcb.fDsrSensitivity = dcb.fOutX = dcb.fInX = dcb.fAbortOnError = FALSE;
    to.ReadIntervalTimeout = MAXDWORD; /* nonblocking, including during handshake */
    to.WriteTotalTimeoutConstant = 500;
    SetupComm(port, 16384, 16384);
    if (!SetCommState(port, &dcb) || !SetCommTimeouts(port, &to)) return FALSE;
    PurgeComm(port, PURGE_RXCLEAR | PURGE_TXCLEAR);
    return TRUE;
}

static int pp_active(const wchar_t *port)
{
    wchar_t name[128];
    if (_wcsnicmp(port, L"COM", 3) || wcslen(port) > 32) return 0;
    swprintf(name, 128, L"Local\\PlugPet.Serial.v1.COM%ls.rx", port + 3);
    HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
    if (!map) return 0;
    CloseHandle(map);
    return 1;
}

static HANDLE pp_open(const wchar_t *path)
{
    wchar_t name[128];
    HANDLE port = INVALID_HANDLE_VALUE;
    if (wcslen(path) < 8) return INVALID_HANDLE_VALUE;
    const wchar_t *com = path + 4;
    if ((wcsncmp(path, L"\\\\.\\", 4) && wcsncmp(path, L"\\\\?\\", 4)) || _wcsnicmp(com, L"COM", 3) ||
        !com[3] || wcsspn(com+3, L"0123456789") != wcslen(com+3) ||
        wcslen(com) > 32) return INVALID_HANDLE_VALUE;
    swprintf(name, 128, L"Local\\PlugPet.Serial.v1.COM%ls.lock", com+3);
    pp_bus.lock = CreateMutexW(NULL, FALSE, name);
    if (!pp_bus.lock || !pp_lock()) {
        pp_unmap();
        return INVALID_HANDLE_VALUE;
    }
    swprintf(name, 128, L"Local\\PlugPet.Serial.v1.COM%ls.rx", com+3);
    pp_bus.mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
                                       0, sizeof(pp_history), name);
    if (pp_bus.mapping)
        pp_bus.history = (pp_history *)MapViewOfFile(pp_bus.mapping, FILE_MAP_ALL_ACCESS,
                                                     0, 0, sizeof(pp_history));
    if (pp_bus.history) {
        pp_history *h = pp_bus.history;
        port = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                           OPEN_EXISTING, 0, NULL);
        if (port != INVALID_HANDLE_VALUE) {
            memset(h, 0, sizeof(*h));
            if (!pp_configure(port)) {
                CloseHandle(port);
                port = INVALID_HANDLE_VALUE;
            }
        } else {
            HANDLE previous = pp_copy_port(h->peer[PP_ROLE]);
            if (previous != INVALID_HANDLE_VALUE) CloseHandle(previous);
            else port = pp_copy_port(h->peer[1-PP_ROLE]);
        }
        if (port != INVALID_HANDLE_VALUE) {
            h->peer[PP_ROLE].pid = GetCurrentProcessId();
            h->peer[PP_ROLE].handle = (uintptr_t)port;
            pp_bus.cursor = h->end;
        }
    }
    DWORD error = GetLastError();
    ReleaseMutex(pp_bus.lock);
    if (port == INVALID_HANDLE_VALUE) pp_unmap();
    SetLastError(error);
    return port;
}

static void pp_close(HANDLE port)
{
    if (pp_lock()) {
        pp_endpoint *self = &pp_bus.history->peer[PP_ROLE];
        if (self->pid == GetCurrentProcessId()) self->pid = 0;
        CloseHandle(port);
        ReleaseMutex(pp_bus.lock);
    } else CloseHandle(port);
    pp_unmap();
}

static BOOL pp_write(HANDLE port, const char *data, DWORD len)
{
    if (!pp_lock()) return FALSE;
    while (len) {
        DWORD n = 0;
        if (!WriteFile(port, data, len, &n, NULL) || !n) break;
        data += n;
        len -= n;
    }
    ReleaseMutex(pp_bus.lock);
    return len == 0;
}

/* Caller holds the bus lock. Read once without consuming either peer's cursor. */
static BOOL pp_capture(HANDLE port)
{
    pp_history *h = pp_bus.history;
    unsigned char chunk[1024];
    DWORD n = 0;
    if (!ReadFile(port, chunk, sizeof(chunk), &n, NULL)) return FALSE;
    for (DWORD i = 0; i < n; ++i)
        h->rx[(h->end + i) % PP_RX_SIZE] = chunk[i];
    h->end += n;
    return TRUE;
}

static BOOL pp_read(HANDLE port, char *out, DWORD cap, DWORD *got)
{
    *got = 0;
    /* A busy writer must not stall the UI or a plugin tick. */
    DWORD wait = WaitForSingleObject(pp_bus.lock, 0);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) return wait == WAIT_TIMEOUT;
    pp_history *h = pp_bus.history;
    BOOL ok = TRUE;
    if (pp_bus.cursor == h->end) ok = pp_capture(port);
    if (h->end - pp_bus.cursor > PP_RX_SIZE) {
        pp_bus.cursor = h->end - PP_RX_SIZE;
        pp_bus.skip = 1;
    }
    while (pp_bus.cursor != h->end && *got < cap) {
        char c = (char)h->rx[pp_bus.cursor++ % PP_RX_SIZE];
        if (pp_bus.skip) {
            if (c == '\n') pp_bus.skip = 0;
        } else out[(*got)++] = c;
    }
    ReleaseMutex(pp_bus.lock);
    return ok;
}
