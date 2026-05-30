/**
 * @file utils.h
 * @brief 工具函数 —— 文件操作辅助
 */

#ifndef UTILS_H
#define UTILS_H

#include <stdio.h>

/* ---- 跨平台兼容 ---- */
#ifdef _WIN32
  /* Windows (MSVC) 使用 _strdup，MinGW 同时支持 strdup 和 _strdup */
  #ifndef strdup
    #define strdup(s) _strdup(s)
  #endif
  #ifndef fileno
    #define fileno _fileno
  #endif
  /* MinGW + 旧 MSVCRT 不支持 %llu，需用 %I64u */
  /* 提供两个版本: 带%的 PFMT_U64 和不带%的 FMT_U64 (用于宽度限定符) */
  #define PFMT_U64 "%I64u"
  #define FMT_U64  "I64u"
  /* MAX_PATH 后备定义 */
  #ifndef MAX_PATH
    #define MAX_PATH 260
  #endif
  /* 抑制 MSVC 的 POSIX 弃用警告 */
  #ifdef _MSC_VER
    #pragma warning(disable: 4996)
  #endif
#else
  #define _GNU_SOURCE
  #define PFMT_U64 "%llu"
  #define FMT_U64  "llu"
  #ifndef MAX_PATH
    #define MAX_PATH 4096
  #endif
#endif

/* ---- 文件列表释放 ---- */

/**
 * @brief 释放文件列表
 * @param files  文件路径数组
 * @param count  数组大小
 */
void free_file_list(char **files, int count);

/* ---- 文件操作 ---- */

/**
 * @brief 获取已打开文件的大小（字节数）
 * @param fp 文件指针
 * @return 文件大小；失败返回 0
 */
unsigned long long get_file_size(FILE *fp);

/**
 * @brief 获取文件路径指向的文件大小
 * @param path 文件路径
 * @return 文件大小；失败返回 0
 */
unsigned long long get_file_size_by_path(const char *path);

/**
 * @brief 递归创建目录
 * @param path 目录路径
 * @return 0=成功, -1=失败
 */
int create_dirs(const char *path);

/**
 * @brief 提取路径中的文件名部分
 * @param path 完整路径
 * @return 指向文件名起始位置的指针（path 内部）
 */
const char *get_filename(const char *path);

/**
 * @brief 获取路径中的目录部分
 * @param path       完整路径
 * @param dir_buf    输出缓冲区
 * @param buf_size   缓冲区大小
 */
void get_dirname(const char *path, char *dir_buf, int buf_size);

/**
 * @brief 判断路径是否为目录
 * @param path 路径
 * @return 1=是目录, 0=不是, -1=出错
 */
int is_directory(const char *path);

#endif /* UTILS_H */
