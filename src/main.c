/**
 * @file main.c
 * @brief CLI 入口 —— 命令行解析与命令分发
 *
 * 用法:
 *   huff c <archive> <file...>          压缩文件到归档
 *   huff x <archive> [dest_dir]         解压归档
 *   huff l <archive>                    列出归档内容
 *   huff a <archive> <file...>          追加文件到归档（暂未实现）
 *   huff t <archive>                    测试归档完整性
 *
 * 命令行格式参考 zip 命令:
 *   huff <command> <archive> [files...]
 *
 * 示例:
 *   huff c backup.huf a.txt b.txt       压缩多个文件
 *   huff x backup.huf ./out/            解压到指定目录
 *   huff x backup.huf ./restore/           解压到指定目录
 *   huff l backup.huf                      查看归档内容
 *   huff t backup.huf                      验证归档完整性
 */

#include "compress.h"
#include "decompress.h"
#include "utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- 版本信息 ---- */
#define HUFF_VERSION "1.0.0"

/* ---- 函数声明 ---- */
static void print_usage(void);
static void print_help(void);
static int  cmd_compress(int argc, char *argv[]);
static int  cmd_extract(int argc, char *argv[]);
static int  cmd_list(int argc, char *argv[]);
static int  cmd_append(int argc, char *argv[]);
static int  cmd_test(int argc, char *argv[]);

/* ================================================================
 *                        主函数
 * ================================================================ */

/**
 * @brief 程序入口
 *
 * 解析命令行参数，分发到对应的子命令处理函数。
 * 第一个参数为命令（c/x/l/a/t），后续参数根据命令不同而异。
 *
 * @return 0=成功, 1=命令错误, 2=运行时错误
 */
int main(int argc, char *argv[])
{
    /* 至少需要命令字 + 归档名 */
    if (argc < 2) {
        print_usage();
        return 1;
    }

    /* 帮助选项 */
    if (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        print_help();
        return 0;
    }

    if (strcmp(argv[1], "-v") == 0 || strcmp(argv[1], "--version") == 0) {
        printf("huff version %s\n", HUFF_VERSION);
        printf("基于霍夫曼编码的文件压缩工具\n");
        return 0;
    }

    /* 解析命令 */
    char cmd = argv[1][0];

    /* 支持 "compress", "extract" 等长命令名 */
    if (strcmp(argv[1], "compress") == 0 || strcmp(argv[1], "c") == 0) {
        cmd = 'c';
    } else if (strcmp(argv[1], "extract") == 0 || strcmp(argv[1], "x") == 0) {
        cmd = 'x';
    } else if (strcmp(argv[1], "list") == 0 || strcmp(argv[1], "l") == 0) {
        cmd = 'l';
    } else if (strcmp(argv[1], "append") == 0 || strcmp(argv[1], "a") == 0) {
        cmd = 'a';
    } else if (strcmp(argv[1], "test") == 0 || strcmp(argv[1], "t") == 0) {
        cmd = 't';
    } else if (argv[1][1] != '\0') {
        /* 未知的长命令 */
        fprintf(stderr, "错误: 未知命令 '%s'\n", argv[1]);
        print_usage();
        return 1;
    }

    /* 分发到子命令 */
    switch (cmd) {
    case 'c':
        return cmd_compress(argc, argv);
    case 'x':
        return cmd_extract(argc, argv);
    case 'l':
        return cmd_list(argc, argv);
    case 'a':
        return cmd_append(argc, argv);
    case 't':
        return cmd_test(argc, argv);
    default:
        fprintf(stderr, "错误: 未知命令 '%c'\n", cmd);
        print_usage();
        return 1;
    }
}

/* ================================================================
 *                     帮助与用法
 * ================================================================ */

/**
 * @brief 打印简洁用法
 */
static void print_usage(void)
{
    fprintf(stderr,
        "用法: huff <命令> <归档> [文件...]\n"
        "\n"
        "命令:\n"
        "  c  压缩文件到归档      huff c <归档> <文件...>\n"
        "  x  从归档解压文件      huff x <归档> [目标目录]\n"
        "  l  列出归档内容        huff l <归档>\n"
        "  a  追加文件到归档      huff a <归档> <文件...>\n"
        "  t  测试归档完整性      huff t <归档>\n"
        "\n"
        "使用 'huff -h' 查看完整帮助。\n");
}

/**
 * @brief 打印详细帮助
 */
static void print_help(void)
{
    printf(
        "HUFF —— 基于霍夫曼编码的文件压缩工具 v%s\n"
        "\n"
        "用法: huff <命令> <归档> [文件...]\n"
        "\n"
        "命令:\n"
        "  c, compress   压缩文件到归档\n"
        "  x, extract    从归档解压文件\n"
        "  l, list       列出归档内容\n"
        "  a, append     追加文件到归档\n"
        "  t, test       测试归档完整性\n"
        "\n"
        "选项:\n"
        "  -h, --help    显示此帮助\n"
        "  -v, --version 显示版本信息\n"
        "\n"
        "示例:\n"
        "  huff c backup.huf a.txt b.txt       压缩多个指定文件\n"
        "  huff x backup.huf                   解压到当前目录\n"
        "  huff x backup.huf ./out/            解压到指定目录\n"
        "  huff l backup.huf                   查看归档内容\n"
        "  huff t backup.huf                   验证归档完整性\n"
        "\n"
        "归档格式: HUFF v1.0\n"
        "  使用规范霍夫曼编码，同时存储文件路径信息。\n"
        "\n",
        HUFF_VERSION);
}

/* ================================================================
 *                     压缩命令 (c)
 * ================================================================ */

/**
 * @brief 压缩命令处理
 *
 * 用法: huff c <archive> <file1> [file2...]
 * 将指定文件压缩到归档中。
 */
static int cmd_compress(int argc, char *argv[])
{
    const char *archive_path = NULL;
    char **file_list = NULL;
    int file_count = 0;
    int ret = -1;

    /* 至少需要: huff c <archive> <files...> */
    if (argc < 4) {
        fprintf(stderr, "错误: 压缩命令需要归档名和至少一个输入文件\n");
        fprintf(stderr, "用法: huff c <归档> <文件...>\n");
        return 1;
    }

    /* 归档名 */
    int arg_idx = 2;
    archive_path = argv[arg_idx++];

    /* 将剩余参数作为文件路径直接加入列表 */
    file_count = argc - arg_idx;
    file_list = (char **)malloc(sizeof(char *) * file_count);
    if (!file_list) {
        fprintf(stderr, "错误: 内存不足\n");
        return 2;
    }

    for (int i = 0; i < file_count; i++) {
        file_list[i] = strdup(argv[arg_idx + i]);
        if (!file_list[i]) {
            fprintf(stderr, "错误: 内存不足\n");
            free_file_list(file_list, i);
            return 2;
        }
    }

    /* 显示文件列表 */
    printf("准备压缩 %d 个文件:\n", file_count);
    for (int i = 0; i < file_count; i++) {
        printf("  %s\n", file_list[i]);
    }

    /* 执行压缩 */
    printf("\n正在压缩...\n");
    ret = compress_archive(archive_path, file_list, file_count, 0);

    free_file_list(file_list, file_count);
    return (ret == 0) ? 0 : 2;
}

/* ================================================================
 *                     解压命令 (x)
 * ================================================================ */

/**
 * @brief 解压命令处理
 *
 * 用法: huff x <archive> [dest_dir]
 *   dest_dir 可选，省略则解压到当前目录。
 */
static int cmd_extract(int argc, char *argv[])
{
    if (argc < 3) {
        fprintf(stderr, "错误: 解压命令需要指定归档文件\n");
        fprintf(stderr, "用法: huff x <归档> [目标目录]\n");
        return 1;
    }

    const char *archive_path = argv[2];
    const char *dest_dir = (argc >= 4) ? argv[3] : NULL;

    printf("正在从 '%s' 解压...\n", archive_path);
    if (dest_dir) {
        printf("目标目录: %s\n", dest_dir);
        /* 如果目标目录不存在，创建之 */
        if (is_directory(dest_dir) != 1) {
            create_dirs(dest_dir);
        }
    }

    int ret = decompress_archive(archive_path, dest_dir);
    return (ret == 0) ? 0 : 2;
}

/* ================================================================
 *                     列表命令 (l)
 * ================================================================ */

/**
 * @brief 列出归档内容
 *
 * 用法: huff l <archive>
 */
static int cmd_list(int argc, char *argv[])
{
    if (argc < 3) {
        fprintf(stderr, "错误: 列表命令需要指定归档文件\n");
        fprintf(stderr, "用法: huff l <归档>\n");
        return 1;
    }

    int ret = list_archive(argv[2]);
    return (ret == 0) ? 0 : 2;
}

/* ================================================================
 *                     追加命令 (a)
 * ================================================================ */

/**
 * @brief 追加文件到已有归档
 *
 * 由于当前归档格式为扩展简单、不便于直接追加
 * （需要重建整个归档），此功能暂未实现。
 *
 * 用法: huff a <archive> <file...>
 */
static int cmd_append(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    fprintf(stderr,
        "追加功能暂未实现。\n"
        "由于当前归档格式不支持增量追加，请重新压缩所有文件。\n"
        "用法: huff c <归档> <所有文件...>\n");
    return 1;
}

/* ================================================================
 *                     测试命令 (t)
 * ================================================================ */

/**
 * @brief 测试归档完整性
 *
 * 用法: huff t <archive>
 */
static int cmd_test(int argc, char *argv[])
{
    if (argc < 3) {
        fprintf(stderr, "错误: 测试命令需要指定归档文件\n");
        fprintf(stderr, "用法: huff t <归档>\n");
        return 1;
    }

    printf("正在测试归档 '%s' 的完整性...\n\n", argv[2]);
    int ret = test_archive(argv[2]);
    return (ret == 0) ? 0 : 2;
}
