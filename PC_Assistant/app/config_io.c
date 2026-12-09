#include "config_io.h"
#include <io.h>
#include <wchar.h>

FILE *config_open_temp(const wchar_t *path, wchar_t temp[MAX_PATH])
{
        wchar_t dir[MAX_PATH];
        const wchar_t *sep = wcsrchr(path, L'\\');

        const wchar_t *slash = wcsrchr(path, L'/');
        if (slash && (!sep || slash > sep)) sep = slash;
        if (!sep || sep - path >= MAX_PATH - 1) {
                return NULL;
        }
        size_t len = sep - path + 1;
        wmemcpy(dir, path, len);
        dir[len] = L'\0';
        if (!GetTempFileNameW(dir, L"ppc", 0, temp)) {
                return NULL;
        }
        FILE *file = _wfopen(temp, L"wb");
        if (!file) {
                DeleteFileW(temp);
        }
        return file;
}

bool config_replace(FILE *file, const wchar_t *temp, const wchar_t *path)
{
        bool ok = !ferror(file) && fflush(file) == 0 && _commit(_fileno(file)) == 0;
        if (fclose(file) != 0) {
                ok = false;
        }
        if (ok && MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                return true;
        }
        DeleteFileW(temp);
        return false;
}
