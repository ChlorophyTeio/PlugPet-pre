#include "resource_sync.h"
#include "resource.h"

#include <windows.h>
#include <stdio.h>

static HANDLE process;
static HANDLE output;
static wchar_t script_path[MAX_PATH];
static char line[1024];
static size_t line_length;

bool resource_sync_active(void)
{
        return process != NULL;
}

static bool extract_script(void)
{
        wchar_t temp_dir[MAX_PATH], temp_file[MAX_PATH], ps_file[MAX_PATH];
        HRSRC resource = FindResourceW(NULL, MAKEINTRESOURCEW(IDR_RESOURCE_SYNC),
                                       RT_RCDATA);
        HGLOBAL data = resource ? LoadResource(NULL, resource) : NULL;
        DWORD size = data ? SizeofResource(NULL, resource) : 0;
        DWORD len = GetTempPathW(MAX_PATH, temp_dir);

        if (!size || !len || len >= MAX_PATH ||
            !GetTempFileNameW(temp_dir, L"pps", 0, temp_file)) {
                return false;
        }
        if (swprintf(ps_file, MAX_PATH, L"%ls.ps1", temp_file) < 0 ||
            !MoveFileW(temp_file, ps_file)) {
                DeleteFileW(temp_file);
                return false;
        }
        wcscpy(script_path, ps_file);
        HANDLE file = CreateFileW(script_path, GENERIC_WRITE, 0, NULL,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY, NULL);
        if (file == INVALID_HANDLE_VALUE) return false;
        DWORD written;
        bool ok = WriteFile(file, LockResource(data), size, &written, NULL) &&
                  written == size;
        CloseHandle(file);
        return ok;
}

bool resource_sync_start(const wchar_t *source, const wchar_t *port,
                         char *error, size_t cap)
{
        wchar_t system_dir[MAX_PATH], powershell[MAX_PATH], command[4 * MAX_PATH];
        SECURITY_ATTRIBUTES inherit = { sizeof(inherit), NULL, TRUE };
        STARTUPINFOW startup = { sizeof(startup) };
        PROCESS_INFORMATION child;
        HANDLE writer = NULL;
        HANDLE input = INVALID_HANDLE_VALUE;
        DWORD error_code = 0;

        if (resource_sync_active()) return false;
        UINT len = GetSystemDirectoryW(system_dir, MAX_PATH);
        if (!len || len >= MAX_PATH ||
            swprintf(powershell, MAX_PATH, L"%ls\\WindowsPowerShell\\v1.0\\powershell.exe",
                     system_dir) < 0 ||
            GetFileAttributesW(powershell) == INVALID_FILE_ATTRIBUTES) {
                snprintf(error, cap, "找不到 Windows PowerShell。");
                return false;
        }
        if (!extract_script()) {
                snprintf(error, cap, "无法准备资源同步脚本。");
                goto cleanup;
        }
        if (swprintf(command, sizeof(command) / sizeof(*command),
                     L"\"%ls\" -NoProfile -NonInteractive -ExecutionPolicy Bypass "
                     L"-File \"%ls\" -ProgressLines -Port \"%ls\" -Source \"%ls\"",
                     powershell, script_path, port, source) < 0) {
                snprintf(error, cap, "同步路径过长。");
                goto cleanup;
        }
        if (!CreatePipe(&output, &writer, &inherit, 0) ||
            !SetHandleInformation(output, HANDLE_FLAG_INHERIT, 0)) {
                error_code = GetLastError();
                goto cleanup;
        }
        input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            &inherit, OPEN_EXISTING, 0, NULL);
        if (input == INVALID_HANDLE_VALUE) {
                error_code = GetLastError();
                goto cleanup;
        }
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = input;
        startup.hStdOutput = writer;
        startup.hStdError = writer;
        if (CreateProcessW(powershell, command, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                           NULL, NULL, &startup, &child)) {
                process = child.hProcess;
                CloseHandle(child.hThread);
                line_length = 0;
        } else {
                error_code = GetLastError();
        }

cleanup:
        if (input != INVALID_HANDLE_VALUE) CloseHandle(input);
        if (writer) CloseHandle(writer);
        if (!process) {
                if (output) CloseHandle(output);
                output = NULL;
                if (script_path[0]) DeleteFileW(script_path);
                script_path[0] = L'\0';
                if (error_code) {
                        snprintf(error, cap, "无法启动资源同步（Windows 错误 %lu）。",
                                 (unsigned long)error_code);
                }
        }
        return process != NULL;
}

static void emit_line(void (*on_line)(const char *))
{
        if (!line_length) return;
        wchar_t wide[1024];
        char utf8[3 * sizeof(line)];
        line[line_length] = '\0';
        line_length = 0;
        if (MultiByteToWideChar(CP_OEMCP, 0, line, -1, wide,
                                sizeof(wide) / sizeof(*wide)) &&
            WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, sizeof(utf8), NULL, NULL)) {
                on_line(utf8);
        }
}

int resource_sync_poll(void (*on_line)(const char *))
{
        char chunk[1024];
        DWORD available, read, code;
        bool finished = WaitForSingleObject(process, 0) != WAIT_TIMEOUT;

        for (int i = 0; finished || i < 8; ++i) {
                if (!PeekNamedPipe(output, NULL, 0, NULL, &available, NULL) || !available ||
                    !ReadFile(output, chunk, available < sizeof(chunk) ? available :
                              sizeof(chunk), &read, NULL) || !read) {
                        break;
                }
                for (DWORD j = 0; j < read; ++j) {
                        if (chunk[j] == '\n') {
                                emit_line(on_line);
                        } else if (chunk[j] != '\r' && line_length < sizeof(line) - 1) {
                                line[line_length++] = chunk[j];
                        }
                }
        }
        if (!finished) return 0;
        emit_line(on_line);
        bool ok = GetExitCodeProcess(process, &code) && code == 0;
        CloseHandle(output);
        CloseHandle(process);
        DeleteFileW(script_path);
        output = process = NULL;
        script_path[0] = L'\0';
        return ok ? 1 : -1;
}
