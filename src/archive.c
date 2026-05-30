/**
 * @file archive.c
 * @brief 压缩包格式的序列化/反序列化实现
 *
 * 读写操作均假定位移正确——调用者负责按顺序读写。
 * 写归档: archive_write_header → 循环 archive_write_entry → 循环写入 comp_data
 * 读归档: archive_read_header → 循环 archive_read_entry → 循环读取 comp_data
 */

#include "archive.h"
#include <stdlib.h>
#include <string.h>

/* ================================================================
 *                    归档初始化与释放
 * ================================================================ */

/**
 * @brief 初始化归档结构
 */
void archive_init(Archive *arch)
{
    arch->file_count = 0;
    arch->flags = 0;
    arch->entries = NULL;
}

/**
 * @brief 释放归档结构的所有动态内存
 *
 * 包括每个条目的名称、压缩数据缓冲区，以及条目数组本身。
 */
void archive_free(Archive *arch)
{
    if (!arch) return;
    if (arch->entries) {
        for (int i = 0; i < arch->file_count; i++) {
            free(arch->entries[i].name);
            free(arch->entries[i].comp_data);
        }
        free(arch->entries);
        arch->entries = NULL;
    }
    arch->file_count = 0;
}

/* ================================================================
 *                    归档头读写
 * ================================================================ */

/**
 * @brief 写入归档头
 * @details 写入固定的 16 字节头部: magic(4) + version(2) + count(4) + flags(2) + reserved(4)
 */
int archive_write_header(FILE *fp, int file_count, unsigned short flags)
{
    unsigned int magic = ARCHIVE_MAGIC;
    unsigned short version = ARCHIVE_VERSION;
    unsigned int count = (unsigned int)file_count;
    unsigned int reserved = 0;

    if (fwrite(&magic, 4, 1, fp) != 1) return -1;
    if (fwrite(&version, 2, 1, fp) != 1) return -1;
    if (fwrite(&count, 4, 1, fp) != 1) return -1;
    if (fwrite(&flags, 2, 1, fp) != 1) return -1;
    if (fwrite(&reserved, 4, 1, fp) != 1) return -1;

    return 0;
}

/**
 * @brief 读取并验证归档头
 * @details 检查魔数 "HUFF" 和版本号，不匹配则返回错误。
 */
int archive_read_header(FILE *fp, int *file_count, unsigned short *flags)
{
    unsigned int magic;
    unsigned short version;
    unsigned int count;
    unsigned short flgs;
    unsigned int reserved;

    if (fread(&magic, 4, 1, fp) != 1) return -1;
    if (fread(&version, 2, 1, fp) != 1) return -1;
    if (fread(&count, 4, 1, fp) != 1) return -1;
    if (fread(&flgs, 2, 1, fp) != 1) return -1;
    if (fread(&reserved, 4, 1, fp) != 1) return -1;

    /* 魔数验证 */
    if (magic != ARCHIVE_MAGIC) {
        return -1;  /* 不是有效的 HUFF 归档文件 */
    }

    /* 版本兼容性检查（目前只支持 0x0001） */
    if (version != ARCHIVE_VERSION) {
        return -1;  /* 不支持的归档版本 */
    }

    *file_count = (int)count;
    *flags = flgs;
    return 0;
}

/* ================================================================
 *                    文件条目读写
 * ================================================================ */

/**
 * @brief 计算文件条目序列化后的字节数
 *
 * 格式: name_len(2) + name(nl) + orig(8) + comp(8) + k(1) + k*2
 * 其中 k = 非零码长的符号数（0 代表 256）
 */
int archive_entry_size(const ArcEntry *entry)
{
    int name_len = (int)strlen(entry->name);

    /* 实际存储的码表对数: 空文件 0 对，256 符号时 256 对 */
    int actual_pairs;
    if (entry->orig_size == 0) {
        actual_pairs = 0;
    } else if (entry->num_symbols == 256) {
        actual_pairs = 256;
    } else {
        actual_pairs = entry->num_symbols;
    }

    return 2 + name_len + 8 + 8 + 1 + actual_pairs * 2;
}

/**
 * @brief 写入文件条目
 *
 * 码表以紧凑形式存储:
 *   - 1 字节: 非零码长的符号数 k（0 表示 256）
 *   - k 组 [symbol(1B), code_length(1B)]，按 symbol 值递增
 */
int archive_write_entry(FILE *fp, const ArcEntry *entry)
{
    unsigned short name_len = (unsigned short)strlen(entry->name);
    unsigned long long orig = entry->orig_size;
    unsigned long long comp = entry->comp_size;

    /* 统计非零码长的符号数 (0..256) */
    int k = 0;
    for (int i = 0; i < 256; i++) {
        if (entry->code_lengths[i] > 0) k++;
    }
    /* 编码: 0..254 → 1..255, 255→保留, 256 → 0
     * 空文件（orig_size=0）不写码表，k 固定为 0 */
    unsigned char stored_k;
    if (orig == 0) {
        stored_k = 0;  /* 空文件标记，无码表 */
    } else if (k == 256) {
        stored_k = 0;  /* 256 个符号 */
    } else if (k == 0) {
        stored_k = 255; /* 理论上不应出现（非空文件 k≥1），仅作保护 */
    } else {
        stored_k = (unsigned char)k;
    }

    /* 写入各字段 */
    if (fwrite(&name_len, 2, 1, fp) != 1) return -1;
    if (name_len > 0) {
        if (fwrite(entry->name, 1, name_len, fp) != name_len) return -1;
    }
    if (fwrite(&orig, 8, 1, fp) != 1) return -1;
    if (fwrite(&comp, 8, 1, fp) != 1) return -1;
    if (fwrite(&stored_k, 1, 1, fp) != 1) return -1;

    /* 写入码表: [symbol, code_length] 对 */
    /* 空文件跳过（stored_k=0 且 orig=0） */
    if (!(orig == 0 && stored_k == 0)) {
        for (int i = 0; i < 256; i++) {
            if (entry->code_lengths[i] > 0) {
                unsigned char sym = (unsigned char)i;
                unsigned char len = (unsigned char)entry->code_lengths[i];
                if (fwrite(&sym, 1, 1, fp) != 1) return -1;
                if (fwrite(&len, 1, 1, fp) != 1) return -1;
            }
        }
    }

    return 0;
}

/**
 * @brief 读取文件条目
 *
 * 动态分配 name 字段，从码表恢复 code_lengths 数组。
 * comp_data 不在此处分配——调用者根据 comp_size 自行读取。
 */
int archive_read_entry(FILE *fp, ArcEntry *entry)
{
    unsigned short name_len;
    unsigned long long orig;
    unsigned long long comp;
    unsigned char stored_k;

    /* 初始化 */
    memset(entry, 0, sizeof(ArcEntry));
    for (int i = 0; i < 256; i++) {
        entry->code_lengths[i] = 0;
    }

    /* 读取各字段 */
    if (fread(&name_len, 2, 1, fp) != 1) return -1;
    if (name_len > 0) {
        entry->name = (char *)malloc(name_len + 1);
        if (!entry->name) return -1;
        if (fread(entry->name, 1, name_len, fp) != name_len) {
            free(entry->name);
            entry->name = NULL;
            return -1;
        }
        entry->name[name_len] = '\0';
    } else {
        entry->name = strdup("");
    }

    if (fread(&orig, 8, 1, fp) != 1) { free(entry->name); return -1; }
    if (fread(&comp, 8, 1, fp) != 1) { free(entry->name); return -1; }
    if (fread(&stored_k, 1, 1, fp) != 1) { free(entry->name); return -1; }

    entry->orig_size = orig;
    entry->comp_size = comp;

    /* 解码符号数: 空文件 orig=0 → k=0; stored_k=0 且 orig>0 → k=256 */
    int k;
    if (orig == 0) {
        k = 0;
    } else if (stored_k == 0) {
        k = 256;
    } else {
        k = (int)stored_k;
    }
    entry->num_symbols = k;
    for (int i = 0; i < k; i++) {
        unsigned char sym, len;
        if (fread(&sym, 1, 1, fp) != 1) { free(entry->name); return -1; }
        if (fread(&len, 1, 1, fp) != 1) { free(entry->name); return -1; }
        entry->code_lengths[(int)sym] = (int)len;
    }

    entry->comp_data = NULL;  /* 由调用者按需分配 */
    return 0;
}
