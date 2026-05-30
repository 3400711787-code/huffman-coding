/**
 * @file utils.c
 * @brief 工具函数实现 —— 文件列表释放、文件大小获取、目录创建、路径解析
 */

#include "utils.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
  #include <windows.h>
#else
  #include <unistd.h>
#endif

/* ================================================================
 *                    文件列表释放
 * ================================================================ */

/**
 * @brief 释放文件路径列表占用的内存
 */
void free_file_list(char **files, int count)
{
    if (!files) return;
    for (int i = 0; i < count; i++) {
        free(files[i]);
    }
    free(files);
}

/* ================================================================
 *                    文件操作工具
 * ================================================================ */

/**
 * @brief 获取已打开文件的大小
 * @details 使用 fseek+ftell 或平台 API。
 *          在 Windows 上对大文件 (>2GB) 使用 _fseeki64 / _ftelli64。
 */
unsigned long long get_file_size(FILE *fp)
{
    if (!fp) return 0;
#ifdef _WIN32
    __int64 cur = _ftelli64(fp);
    _fseeki64(fp, 0, SEEK_END);
    __int64 size = _ftelli64(fp);
    _fseeki64(fp, cur, SEEK_SET);
    return (unsigned long long)size;
#else
    long cur = ftell(fp);
    fseeko(fp, 0, SEEK_END);
    off_t size = ftello(fp);
    fseeko(fp, cur, SEEK_SET);
    return (unsigned long long)size;
#endif
}

/**
 * @brief 通过路径获取文件大小
 */
unsigned long long get_file_size_by_path(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    unsigned long long size = get_file_size(fp);
    fclose(fp);
    return size;
}

/**
 * @brief 递归创建目录
 *
 * 示例: create_dirs("a/b/c") 会依次创建 a/, a/b/, a/b/c/
 * 如果目录已存在则跳过（不视为错误）。
 */
int create_dirs(const char *path)
{
    char tmp[MAX_PATH * 2];
    size_t len = strlen(path);
    if (len >= sizeof(tmp)) return -1;

    strcpy(tmp, path);

    /* 规范化路径分隔符 */
    for (size_t i = 0; i < len; i++) {
        if (tmp[i] == '/') tmp[i] = '\\';
    }

    /* 逐级创建目录 */
    for (size_t i = 0; i < len; i++) {
        if (tmp[i] == '\\') {
            if (i == 0) continue; /* 跳过 UNC 路径开头 */
            if (i >= 2 && tmp[i-1] == ':') continue; /* 跳过 "C:\" */
            tmp[i] = '\0';
            #ifdef _WIN32
            CreateDirectoryA(tmp, NULL);
            #else
            mkdir(tmp, 0755);
            #endif
            tmp[i] = '\\';
        }
    }

    /* 创建最后一级 */
    #ifdef _WIN32
    CreateDirectoryA(path, NULL);
    #else
    mkdir(path, 0755);
    #endif

    return 0;
}

/**
 * @brief 提取路径中的文件名
 * @details 查找最后一个 \ 或 /，返回其后部分。
 *          如 "dir/sub/file.txt" → "file.txt"
 *          如 "file.txt" → "file.txt"
 */
const char *get_filename(const char *path)
{
    const char *filename = path;
    const char *p = path;
    while (*p) {
        if (*p == '\\' || *p == '/') {
            filename = p + 1;
        }
        p++;
    }
    return filename;
}

/**
 * @brief 提取路径中的目录部分
 * @details 查找最后一个 \ 或 /，截断到其前。
 *          如 "dir/sub/file.txt" → "dir/sub"
 *          如 "file.txt" → "."
 */
void get_dirname(const char *path, char *dir_buf, int buf_size)
{
    strncpy(dir_buf, path, buf_size - 1);
    dir_buf[buf_size - 1] = '\0';

    char *last_sep = NULL;
    char *p = dir_buf;
    while (*p) {
        if (*p == '\\' || *p == '/') last_sep = p;
        p++;
    }

    if (last_sep) {
        *last_sep = '\0';
    } else {
        strcpy(dir_buf, ".");
    }
}

/**
 * @brief 判断路径是否为目录
 */
int is_directory(const char *path)
{
#ifdef _WIN32
    DWORD attr = GetFileAttributesA(path);
    if (attr == INVALID_FILE_ATTRIBUTES) return -1;
    return (attr & FILE_ATTRIBUTE_DIRECTORY) ? 1 : 0;
#else
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    return S_ISDIR(st.st_mode) ? 1 : 0;
#endif
}
