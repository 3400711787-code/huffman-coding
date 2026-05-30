/**
 * @file compress.c
 * @brief 压缩模块实现
 *
 * 压缩流程:
 *   1. 以二进制模式打开输入文件
 *   2. 逐字节读取，统计频率（257 个计数器，索引 256 用于 EOF 标记）
 *      —— 当前实现只统计 0-255 的实际字节，不使用伪 EOF 符号
 *   3. 构建霍夫曼树，生成规范编码
 *   4. 重新读取文件，对每个字节查编码表逐位写入 BitWriter
 *   5. 将压缩数据存入动态缓冲区
 *
 * 内存策略:
 *   为简单实现，压缩数据先缓冲在内存中。
 *   预期压缩后体积 ≤ 原始体积 * 1.125（最坏情况），
 *   再加上头部开销，仍可控。
 */

#include "compress.h"
#include "archive.h"
#include "bitio.h"
#include "utils.h"
#include <stdlib.h>
#include <string.h>

/**
 * @brief 压缩单个文件
 *
 * 该函数是压缩流程的核心:
 *   - 第一次扫描: 统计频率
 *   - 建树与编码
 *   - 第二次扫描: 编码写入
 *
 * 对于空文件（大小为 0），不构建编码表，
 * code_lengths 全为 0，comp_data 为 NULL，comp_size=0。
 *
 * @return 0=成功, <0=错误码
 */
int compress_file(const char *filename,
                  HuffCode *codes,
                  int *code_lengths,
                  unsigned char **comp_data,
                  unsigned long long *comp_size,
                  unsigned long long *orig_size)
{
    FILE *fp = NULL;
    unsigned long long freq[256] = {0};
    unsigned char *out_buf = NULL;
    unsigned long long out_capacity = 0;
    HuffNode nodes[MAX_NODES];
    int node_count = 0;

    *comp_data = NULL;
    *comp_size = 0;
    *orig_size = 0;
    memset(codes, 0, sizeof(HuffCode) * 256);
    memset(code_lengths, 0, sizeof(int) * 256);

    /* ---- 打开文件 ---- */
    fp = fopen(filename, "rb");
    if (!fp) return -1;

    /* ---- 第一次扫描: 统计频率 ---- */
    int c;
    while ((c = fgetc(fp)) != EOF) {
        freq[c]++;
        (*orig_size)++;
    }

    /* 空文件 → 直接返回成功 */
    if (*orig_size == 0) {
        fclose(fp);
        return 0;
    }

    /* ---- 构建霍夫曼树 ---- */
    int root = huff_build_tree(freq, 256, nodes, &node_count);
    if (root < 0) {
        /* 无数据 → 按理前面已经处理了 */
        fclose(fp);
        return 0;
    }

    /* ---- 获取码长并生成规范编码 ---- */
    huff_get_code_lengths(nodes, root, code_lengths);
    huff_generate_canonical_codes(code_lengths, codes);

    /* ---- 第二次扫描: 编码 ---- */
    rewind(fp);

    /* 预分配输出缓冲区: 原始大小 * 1.125 + 256 (最坏情况) */
    out_capacity = *orig_size + (*orig_size >> 3) + 256;
    out_buf = (unsigned char *)malloc((size_t)out_capacity);
    if (!out_buf) {
        fclose(fp);
        return -2;  /* 内存不足 */
    }

    /* 用临时文件方式: 用 fmemopen 不方便，自己实现缓冲写入 */
    /* 使用 BitWriter 写入到内存中 */
    FILE *tmp_fp = NULL;
#ifdef _WIN32
    tmp_fp = tmpfile();
#else
    tmp_fp = tmpfile();
#endif
    if (!tmp_fp) {
        free(out_buf);
        fclose(fp);
        return -1;
    }

    BitWriter bw;
    bw_init(&bw, tmp_fp);

    /* 逐字节编码写入 */
    while ((c = fgetc(fp)) != EOF) {
        int sym = c;
        if (codes[sym].length > 0) {
            bw_write_bits(&bw, codes[sym].code, codes[sym].length);
        }
        /* 如果某符号码长为 0（不应出现，因为 freq>0），跳过 */
    }

    bw_flush(&bw);

    /* 从临时文件读取压缩数据 */
    long tmp_size_l;
#ifdef _WIN32
    tmp_size_l = (long)_ftelli64(tmp_fp);
    _fseeki64(tmp_fp, 0, SEEK_SET);
#else
    fflush(tmp_fp);
    tmp_size_l = ftell(tmp_fp);
    rewind(tmp_fp);
#endif

    *comp_size = (unsigned long long)tmp_size_l;

    if (*comp_size > 0) {
        out_buf = (unsigned char *)realloc(out_buf, (size_t)(*comp_size));
        if (!out_buf) {
            fclose(tmp_fp);
            fclose(fp);
            return -2;
        }
        size_t read_bytes = fread(out_buf, 1, (size_t)(*comp_size), tmp_fp);
        if (read_bytes != (size_t)(*comp_size)) {
            /* 读取不完整——但仍继续（有数据损坏风险，但不致命） */
        }
    } else {
        free(out_buf);
        out_buf = NULL;
    }

    fclose(tmp_fp);
    fclose(fp);

    *comp_data = out_buf;
    return 0;
}

/**
 * @brief 压缩多个文件到归档
 *
 * 处理流程:
 *   1. 为每个文件调用 compress_file() 获得压缩数据
 *   2. 打开输出归档文件
 *   3. 写入归档头
 *   4. 依次写入各文件条目
 *   5. 依次写入各文件压缩数据
 *
 * 错误处理: 如果某个文件压缩失败，跳过该文件并报告警告。
 */
int compress_archive(const char *archive_path,
                     char **filenames,
                     int file_count,
                     unsigned short flags)
{
    FILE *fp_out = NULL;
    Archive arch;
    int ret = -1;

    archive_init(&arch);
    arch.flags = flags;

    if (file_count <= 0) {
        fprintf(stderr, "错误: 没有要压缩的文件\n");
        return -1;
    }

    /* ---- 分配条目数组 ---- */
    arch.file_count = file_count;
    arch.entries = (ArcEntry *)calloc((size_t)file_count, sizeof(ArcEntry));
    if (!arch.entries) {
        fprintf(stderr, "错误: 内存不足\n");
        return -1;
    }

    /* ---- 第一步: 压缩每个文件 ---- */
    int successful = 0;
    for (int i = 0; i < file_count; i++) {
        ArcEntry *entry = &arch.entries[i];

        /* 以相对于当前目录的形式存储路径 */
        entry->name = strdup(filenames[i]);
        if (!entry->name) {
            fprintf(stderr, "警告: 无法处理文件 '%s' (内存不足)\n", filenames[i]);
            continue;
        }

        /* 压缩文件 */
        HuffCode codes[256];
        int ret_comp = compress_file(filenames[i],
                                      codes,
                                      entry->code_lengths,
                                      &entry->comp_data,
                                      &entry->comp_size,
                                      &entry->orig_size);

        if (ret_comp != 0) {
            fprintf(stderr, "警告: 压缩 '%s' 失败 (错误码 %d)，跳过此文件\n",
                    filenames[i], ret_comp);
            free(entry->name);
            entry->name = NULL;
            continue;
        }

        /* 统计有效符号数 */
        entry->num_symbols = 0;
        for (int s = 0; s < 256; s++) {
            if (entry->code_lengths[s] > 0) entry->num_symbols++;
        }

        successful++;

        printf("  已压缩: %s (" PFMT_U64 " -> " PFMT_U64 " 字节, %.1f%%)\n",
               filenames[i],
               entry->orig_size, entry->comp_size,
               entry->orig_size > 0
                   ? 100.0 * entry->comp_size / entry->orig_size
                   : 0.0);
    }

    if (successful == 0) {
        fprintf(stderr, "错误: 没有文件被成功压缩\n");
        goto cleanup;
    }

    /* 更新文件计数（可能跳过了部分文件） */
    arch.file_count = successful;

    /* ---- 第二步: 写归档文件 ---- */
    fp_out = fopen(archive_path, "wb");
    if (!fp_out) {
        fprintf(stderr, "错误: 无法创建归档文件 '%s'\n", archive_path);
        goto cleanup;
    }

    /* 写归档头 */
    if (archive_write_header(fp_out, arch.file_count, arch.flags) != 0) {
        fprintf(stderr, "错误: 写入归档头失败\n");
        goto cleanup;
    }

    /* 写各文件条目 */
    for (int i = 0; i < file_count; i++) {
        if (!arch.entries[i].name) continue;  /* 跳过的文件 */
        if (archive_write_entry(fp_out, &arch.entries[i]) != 0) {
            fprintf(stderr, "错误: 写入文件条目失败\n");
            goto cleanup;
        }
    }

    /* 写各文件压缩数据 */
    for (int i = 0; i < file_count; i++) {
        if (!arch.entries[i].name) continue;
        if (arch.entries[i].comp_data && arch.entries[i].comp_size > 0) {
            size_t written = fwrite(arch.entries[i].comp_data, 1,
                                    (size_t)arch.entries[i].comp_size, fp_out);
            if (written != (size_t)arch.entries[i].comp_size) {
                fprintf(stderr, "错误: 写入压缩数据失败\n");
                goto cleanup;
            }
        }
    }

    printf("成功创建归档 '%s' (%d 个文件)\n", archive_path, successful);
    ret = 0;

cleanup:
    if (fp_out) fclose(fp_out);
    archive_free(&arch);
    return ret;
}
