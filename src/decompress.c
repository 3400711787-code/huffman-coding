/**
 * @file decompress.c
 * @brief 解压模块实现
 *
 * 解压流程:
 *   1. 打开归档文件（二进制读模式）
 *   2. 读取归档头，验证魔数
 *   3. 依次:
 *      a) 读取文件条目（含码表）
 *      b) 从码表重建霍夫曼解码树
 *      c) 读取压缩数据，逐符号解码
 *      d) 写入输出文件
 *   4. 若 flags 含 ARCHIVE_FLAG_DIR，按条目中存储的相对路径创建目录
 *
 * 解码细节:
 *   - 使用 BitReader 从压缩数据段逐位读取
 *   - 从树根向下，每读一位左(0)右(1)，直达叶子
 *   - 输出已解码的符号（字节值）
 *   - 循环直到已解码的字节数 == orig_size
 *
 * 填充位处理:
 *   压缩时 bw_flush() 在最后可能补了 0~7 个填充位。
 *   解压时依据 orig_size 来判断何时停止解码——一旦输出够原始大小的字节
 *   就停下来，忽略剩余的填充位。这样填充位不会影响解压结果。
 */

#include "decompress.h"
#include "archive.h"
#include "bitio.h"
#include "huffman.h"
#include "utils.h"
#include <stdlib.h>
#include <string.h>

/**
 * @brief 从归档中读取并解压单个文件的数据
 *
 * @param fp_in     归档文件指针（位于压缩数据起始位置）
 * @param entry     文件条目（含码表和原始大小信息）
 * @param fp_out    输出文件指针（已打开，二进制写模式）
 * @return 0=成功, -1=解码错误
 */
static int decompress_single_entry(const ArcEntry *entry, FILE *fp_out)
{
    /* 空文件 → 直接返回 */
    if (entry->orig_size == 0) {
        return 0;
    }

    /* 检查码表有效性 */
    if (entry->num_symbols == 0) {
        fprintf(stderr, "错误: 文件 '%s' 没有有效的码表\n", entry->name);
        return -1;
    }

    /* 从码表重建霍夫曼树 */
    HuffNode nodes[MAX_NODES];
    int root = huff_rebuild_tree(entry->code_lengths, 256, nodes);
    if (root < 0) {
        fprintf(stderr, "错误: 无法为 '%s' 重建霍夫曼树\n", entry->name);
        return -1;
    }

    /* 将压缩数据包装为可逐位读取的 BitReader */
    /* 策略: 用 tmpfile() 将压缩数据写入临时文件，再用 BitReader 读取 */
    /* 这样避免改动 BitReader 的实现 */
    FILE *tmp_fp = tmpfile();
    if (!tmp_fp) {
        fprintf(stderr, "错误: 无法创建临时文件\n");
        return -1;
    }

    if (entry->comp_size > 0 && entry->comp_data) {
        fwrite(entry->comp_data, 1, (size_t)entry->comp_size, tmp_fp);
    }
    rewind(tmp_fp);

    BitReader br;
    br_init(&br, tmp_fp);

    /* 逐符号解码并写入输出文件 */
    unsigned long long decoded = 0;
    while (decoded < entry->orig_size) {
        int sym = huff_decode_symbol(nodes, root, &br);
        if (sym < 0) {
            fprintf(stderr, "错误: 解码 '%s' 时出错（已解码 " PFMT_U64 " / " PFMT_U64 " 字节）\n",
                    entry->name, decoded, entry->orig_size);
            fclose(tmp_fp);
            return -1;
        }
        fputc(sym, fp_out);
        decoded++;
    }

    fclose(tmp_fp);
    return 0;
}

/* ================================================================
 *                    归档解压
 * ================================================================ */

/**
 * @brief 解压归档中的所有文件到指定目录
 *
 * 处理逻辑:
 *   1. 按顺序读取所有文件条目到内存（包含码表）
 *   2. 读取每个条目的压缩数据到 entry.comp_data
 *   3. 对每个条目进行解码并写出到输出文件
 *
 * 这种方式一次性将整个归档的压缩数据读入内存。
 * 对于大型归档，可优化为流式处理，但当前实现优先简洁。
 */
int decompress_archive(const char *archive_path, const char *dest_dir)
{
    FILE *fp_in = NULL;
    Archive arch;
    int ret = -1;
    int file_count;
    unsigned short flags;

    archive_init(&arch);

    /* ---- 打开归档 ---- */
    fp_in = fopen(archive_path, "rb");
    if (!fp_in) {
        fprintf(stderr, "错误: 无法打开归档文件 '%s'\n", archive_path);
        return -1;
    }

    /* ---- 读归档头 ---- */
    if (archive_read_header(fp_in, &file_count, &flags) != 0) {
        fprintf(stderr, "错误: '%s' 不是有效的 HUFF 归档文件\n", archive_path);
        fclose(fp_in);
        return -1;
    }

    if (file_count <= 0) {
        fprintf(stderr, "错误: 归档中没有文件\n");
        fclose(fp_in);
        return -1;
    }

    /* ---- 分配并读取所有文件条目 ---- */
    arch.file_count = file_count;
    arch.flags = flags;
    arch.entries = (ArcEntry *)calloc((size_t)file_count, sizeof(ArcEntry));
    if (!arch.entries) {
        fprintf(stderr, "错误: 内存不足\n");
        fclose(fp_in);
        return -1;
    }

    for (int i = 0; i < file_count; i++) {
        if (archive_read_entry(fp_in, &arch.entries[i]) != 0) {
            fprintf(stderr, "错误: 读取第 %d 个文件条目失败\n", i + 1);
            goto cleanup;
        }
    }

    /* ---- 读取所有压缩数据 ---- */
    for (int i = 0; i < file_count; i++) {
        ArcEntry *entry = &arch.entries[i];
        if (entry->comp_size > 0) {
            entry->comp_data = (unsigned char *)malloc((size_t)entry->comp_size);
            if (!entry->comp_data) {
                fprintf(stderr, "错误: 内存不足 (文件 '%s')\n", entry->name);
                goto cleanup;
            }
            size_t rd = fread(entry->comp_data, 1, (size_t)entry->comp_size, fp_in);
            if (rd != (size_t)entry->comp_size) {
                fprintf(stderr, "错误: 读取 '%s' 的压缩数据不完整\n", entry->name);
                goto cleanup;
            }
        }
    }

    fclose(fp_in);
    fp_in = NULL;

    /* ---- 确定目标目录 ---- */
    const char *out_dir = dest_dir ? dest_dir : ".";

    /* ---- 解压每个文件 ---- */
    int ok_count = 0;
    for (int i = 0; i < file_count; i++) {
        ArcEntry *entry = &arch.entries[i];

        /* 构建输出路径 */
        char out_path[MAX_PATH * 2];
        if (flags & ARCHIVE_FLAG_DIR) {
            snprintf(out_path, sizeof(out_path), "%s\\%s", out_dir, entry->name);
        } else {
            /* 只取文件名部分，丢弃存储的路径 */
            snprintf(out_path, sizeof(out_path), "%s\\%s", out_dir,
                     get_filename(entry->name));
        }

        /* 创建必要的子目录 */
        char dir_part[MAX_PATH * 2];
        get_dirname(out_path, dir_part, sizeof(dir_part));
        if (strcmp(dir_part, ".") != 0) {
            create_dirs(dir_part);
        }

        /* 打开输出文件 */
        FILE *fp_out = fopen(out_path, "wb");
        if (!fp_out) {
            fprintf(stderr, "警告: 无法创建输出文件 '%s'\n", out_path);
            continue;
        }

        /* 解码 */
        int dec_ret = decompress_single_entry(entry, fp_out);
        fclose(fp_out);

        if (dec_ret == 0) {
            ok_count++;
            printf("  已解压: %s (" PFMT_U64 " 字节)\n", out_path, entry->orig_size);
        } else {
            fprintf(stderr, "警告: 解压 '%s' 失败\n", entry->name);
        }
    }

    printf("解压完成: %d / %d 个文件成功\n", ok_count, file_count);
    ret = (ok_count > 0) ? 0 : -1;

cleanup:
    if (fp_in) fclose(fp_in);
    archive_free(&arch);
    return ret;
}

/* ================================================================
 *                    列出归档内容
 * ================================================================ */

/**
 * @brief 列出归档中的所有文件及其信息
 * @details 只读取头部和条目元信息，不解码压缩数据。
 */
int list_archive(const char *archive_path)
{
    FILE *fp = fopen(archive_path, "rb");
    if (!fp) {
        fprintf(stderr, "错误: 无法打开归档 '%s'\n", archive_path);
        return -1;
    }

    int file_count;
    unsigned short flags;

    if (archive_read_header(fp, &file_count, &flags) != 0) {
        fprintf(stderr, "错误: '%s' 不是有效的 HUFF 归档\n", archive_path);
        fclose(fp);
        return -1;
    }

    printf("归档: %s\n", archive_path);
    printf("文件数: %d\n", file_count);
    printf("标志: 0x%04x (%s)\n", flags,
           (flags & ARCHIVE_FLAG_DIR) ? "保留目录结构" : "扁平");
    printf("--------------------------------------------------------------\n");
    printf("%-12s  %-12s  %-10s  %s\n", "原始大小", "压缩后大小", "压缩率", "文件名");
    printf("--------------------------------------------------------------\n");

    unsigned long long total_orig = 0;
    unsigned long long total_comp = 0;

    for (int i = 0; i < file_count; i++) {
        ArcEntry entry;
        if (archive_read_entry(fp, &entry) != 0) {
            fprintf(stderr, "错误: 读取第 %d 个条目失败\n", i + 1);
            fclose(fp);
            return -1;
        }

        /* 所有条目录完后才是压缩数据区，条目间是连续的，无需跳过 */
        double ratio = entry.orig_size > 0
                       ? 100.0 * entry.comp_size / entry.orig_size
                       : 0.0;

        printf("%-12" FMT_U64 "  %-12" FMT_U64 "  %9.1f%%  %s\n",
               entry.orig_size, entry.comp_size, ratio, entry.name);

        total_orig += entry.orig_size;
        total_comp += entry.comp_size;

        free(entry.name);
    }

    printf("--------------------------------------------------------------\n");
    double total_ratio = total_orig > 0
                         ? 100.0 * total_comp / total_orig
                         : 0.0;
    printf("%-12" FMT_U64 "  %-12" FMT_U64 "  %9.1f%%  (总计)\n",
           total_orig, total_comp, total_ratio);

    fclose(fp);
    return 0;
}

/* ================================================================
 *                    测试归档完整性
 * ================================================================ */

/**
 * @brief 测试归档完整性
 * @details 解压每个文件但不写入磁盘，只验证是否能正确解码。
 *          如果解码过程中出错（意外 EOF、无效编码），报告错误。
 */
int test_archive(const char *archive_path)
{
    FILE *fp = fopen(archive_path, "rb");
    if (!fp) {
        fprintf(stderr, "错误: 无法打开归档 '%s'\n", archive_path);
        return -1;
    }

    int file_count;
    unsigned short flags;
    ArcEntry *entries = NULL;

    if (archive_read_header(fp, &file_count, &flags) != 0) {
        fprintf(stderr, "错误: '%s' 不是有效的 HUFF 归档\n", archive_path);
        fclose(fp);
        return -1;
    }

    if (file_count <= 0) {
        fprintf(stderr, "错误: 归档中没有文件\n");
        fclose(fp);
        return -1;
    }

    /* 分配条目数组并读取所有条目 */
    entries = (ArcEntry *)calloc((size_t)file_count, sizeof(ArcEntry));
    if (!entries) {
        fprintf(stderr, "错误: 内存不足\n");
        fclose(fp);
        return -1;
    }

    for (int i = 0; i < file_count; i++) {
        if (archive_read_entry(fp, &entries[i]) != 0) {
            fprintf(stderr, "  文件 %d: 读取条目失败\n", i + 1);
            /* 清理已读条目 */
            for (int j = 0; j < i; j++) { free(entries[j].name); free(entries[j].comp_data); }
            free(entries);
            fclose(fp);
            return -1;
        }
    }

    /* 读取所有压缩数据（条目录完后是数据区） */
    for (int i = 0; i < file_count; i++) {
        if (entries[i].comp_size > 0) {
            entries[i].comp_data = (unsigned char *)malloc((size_t)entries[i].comp_size);
            if (!entries[i].comp_data) {
                fprintf(stderr, "  文件 %d: 内存不足\n", i + 1);
                continue;
            }
            if (fread(entries[i].comp_data, 1, (size_t)entries[i].comp_size, fp)
                != (size_t)entries[i].comp_size) {
                fprintf(stderr, "  文件 %d: 读取压缩数据失败\n", i + 1);
                free(entries[i].comp_data);
                entries[i].comp_data = NULL;
            }
        }
    }

    fclose(fp);
    fp = NULL;

    /* 逐文件测试解码 */
    int ok = 0;
    int failed = 0;

    for (int i = 0; i < file_count; i++) {
        ArcEntry *entry = &entries[i];

        if (!entry->comp_data && entry->comp_size > 0) {
            fprintf(stderr, "  文件 %d: 无压缩数据\n", i + 1);
            failed++;
            continue;
        }

        FILE *null_fp = tmpfile();
        if (!null_fp) {
            fprintf(stderr, "  文件 %d: 无法创建临时文件\n", i + 1);
            failed++;
            continue;
        }

        int dec_ret = decompress_single_entry(entry, null_fp);
        fclose(null_fp);

        if (dec_ret == 0) {
            printf("  文件 %d: OK  '%s' (" PFMT_U64 " 字节)\n", i + 1, entry->name, entry->orig_size);
            ok++;
        } else {
            fprintf(stderr, "  文件 %d: 损坏  '%s'\n", i + 1, entry->name);
            failed++;
        }
    }

    printf("\n测试结果: %d OK, %d 失败\n", ok, failed);

    for (int i = 0; i < file_count; i++) {
        free(entries[i].name);
        free(entries[i].comp_data);
    }
    free(entries);
    return (failed == 0) ? 0 : -1;
}
