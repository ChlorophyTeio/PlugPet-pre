/*
 * lib/pandagl/src/file_reader.c
 *
 * Copyright (c) 2024-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <stdio.h>
#include <stdlib.h>
#include <pandagl/file_reader.h>

#ifdef _WIN32
#include <windows.h>
#endif

static size_t pd_file_stream_on_read(void *data, void *buffer, size_t size)
{
        return fread(buffer, 1, size, data);
}

static void pd_file_stream_on_skip(void *data, long offset)
{
        fseek(data, offset, SEEK_CUR);
}

static void pd_file_stream_on_rewind(void *data)
{
        rewind(data);
}

static void pd_file_stream_on_close(void *data)
{
        fclose(data);
}

pd_file_reader_t *pd_file_reader_create(void)
{
        return calloc(1, sizeof(pd_file_reader_t));
}

pd_file_reader_t *pd_file_reader_create_from_file(const char *filename)
{
        FILE *fp;
        pd_file_reader_t *reader;

#ifdef _WIN32
        int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, filename,
                                         -1, NULL, 0);
        if (length > 0) {
                wchar_t *path = malloc((size_t)length * sizeof(*path));
                if (!path) return NULL;
                MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, filename,
                                    -1, path, length);
                fp = _wfopen(path, L"rb");
                free(path);
        } else {
                fp = fopen(filename, "rb");
        }
#else
        fp = fopen(filename, "rb");
#endif
        if (fp == NULL) {
                return NULL;
        }
        reader = pd_file_reader_create();
        if (reader == NULL) {
                fclose(fp);
                return NULL;
        }
        reader->stream_data = fp;
        reader->fn_skip = pd_file_stream_on_skip;
        reader->fn_read = pd_file_stream_on_read;
        reader->fn_rewind = pd_file_stream_on_rewind;
        reader->fn_close = pd_file_stream_on_close;
        return reader;
}

void pd_file_reader_destroy(pd_file_reader_t *reader)
{
        reader->fn_close(reader->stream_data);
        free(reader);
}
