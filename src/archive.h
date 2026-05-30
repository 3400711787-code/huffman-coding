/**
 * @file archive.h
 * @brief 压缩包格式定义与读写
 *
 * 压缩包文件结构:
 *
 * ┌──────────────────────────────────────────────────┐
 * │  Magic (4B)    "HUFF" = 0x46465548 (小端)        │
 * │  Version (2B)  0x0001                             │
 * │  File Count (4B)  N                               │
 * │  Flags (2B)     bit0=保留目录结构                  │
 * │  Reserved (4B)  全 0                               │
 * ├──────────────────────────────────────────────────┤
 * │  文件条目 1  (可变长)                              │
 * │  文件条目 2                                       │
 * │  ...                                              │
 * │  文件条目 N                                       │
 * ├──────────────────────────────────────────────────┤
 * │  压缩数据 1                                       │
 * │  压缩数据 2                                       │
 * │  ...                                              │
 * │  压缩数据 N                                       │
 * └──────────────────────────────────────────────────┘
 *
 * 每条文件条目:
 * ┌──────────────────────────────────────────────────┐
 * │  Name Len (2B)   文件名长度                       │
 * │  Name (N bytes)  文件名（UTF-8，含相对路径）       │
 * │  Orig Size (8B)  原始文件大小                      │
 * │  Comp Size (8B)  压缩后大小（位流补齐后的字节数）   │
 * │  Sym Count (1B)  使用的符号数 K (0=256)            │
 * │  [Sym,Len] × K  符号值和码长对                     │
 * └──────────────────────────────────────────────────┘
 *
 * 码表编码:
 *   只需存储每个有非零码长的符号的 (symbol, code_length) 对，
 *   解码端用规范霍夫曼规则即可重建编码表。
 *   比直接存 256 字节的完整数组更紧凑（通常只用几十个符号）。
 */

#ifndef ARCHIVE_H
#define ARCHIVE_H

#include <stdio.h>

/* ---- 归档格式常量 ---- */

#define ARCHIVE_MAGIC    0x46465548    /* "HUFF" 小端序 */
#define ARCHIVE_VERSION  0x0001
#define ARCHIVE_FLAG_DIR 0x0001        /* 保留目录结构 */

/* ---- 文件条目（运行时） ---- */

typedef struct {
    char *name;                       /* 文件名（含相对路径，UTF-8） */
    unsigned long long orig_size;     /* 原始文件大小（字节） */
    unsigned long long comp_size;     /* 压缩后数据大小（字节） */
    int code_lengths[256];            /* 码长数组（0=符号未出现） */
    int num_symbols;                  /* 有非零码长的符号数 */
    unsigned char *comp_data;         /* 压缩数据（内存中） */
} ArcEntry;

/* ---- 归档结构 ---- */

typedef struct {
    int file_count;           /* 归档中的文件数 */
    unsigned short flags;     /* 标志位 */
    ArcEntry *entries;        /* 文件条目数组 */
} Archive;

/* ---- 函数声明 ---- */

/**
 * @brief 初始化空的归档结构
 * @param arch 归档指针
 */
void archive_init(Archive *arch);

/**
 * @brief 释放归档结构占用的内存
 * @param arch 归档指针
 */
void archive_free(Archive *arch);

/**
 * @brief 写入归档头（16 字节）
 * @param fp         已打开的文件指针
 * @param file_count 文件数量
 * @param flags      标志位
 * @return 0=成功, -1=失败
 */
int archive_write_header(FILE *fp, int file_count, unsigned short flags);

/**
 * @brief 读取归档头，验证魔数和版本
 * @param fp         已打开的文件指针
 * @param file_count 输出: 文件数量
 * @param flags      输出: 标志位
 * @return 0=成功, -1=格式错误
 */
int archive_read_header(FILE *fp, int *file_count, unsigned short *flags);

/**
 * @brief 写入一条文件条目（含码表）
 * @param fp     已打开的文件指针
 * @param entry  文件条目
 * @return 0=成功, -1=失败
 */
int archive_write_entry(FILE *fp, const ArcEntry *entry);

/**
 * @brief 读取一条文件条目（含码表）
 * @param fp     已打开的文件指针
 * @param entry  输出: 文件条目（动态分配 name 字段）
 * @return 0=成功, -1=格式错误或读取失败
 */
int archive_read_entry(FILE *fp, ArcEntry *entry);

/**
 * @brief 计算归档头的大小（固定 16 字节）
 */
#define ARCHIVE_HEADER_SIZE 16

/**
 * @brief 计算条目写入后的字节数
 * @param entry 文件条目
 * @return 条目序列化后的字节数
 */
int archive_entry_size(const ArcEntry *entry);

#endif /* ARCHIVE_H */
