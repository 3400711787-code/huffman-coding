/**
 * @file compress.h
 * @brief 压缩模块 —— 单文件与多文件压缩接口
 */

#ifndef COMPRESS_H
#define COMPRESS_H

#include "huffman.h"

/**
 * @brief 压缩单个文件
 *
 * 步骤:
 *   1. 读取文件内容，统计 256 个字节值的出现频率
 *   2. 若文件非空: 构建霍夫曼树 → 生成规范编码
 *   3. 用编码表对文件内容进行位级编码
 *   4. 返回压缩数据及相关元信息
 *
 * @param filename     输入文件路径
 * @param codes        输出: 规范霍夫曼编码表 (codes[sym] = {code, length})
 * @param code_lengths 输出: 码长数组 (code_lengths[sym] = 位数)
 * @param comp_data    输出: 压缩后的数据缓冲区（动态分配，调用者 free）
 * @param comp_size    输出: 压缩数据的大小（字节数，含末尾填充位）
 * @param orig_size    输出: 原始文件大小（字节）
 * @return 0=成功, -1=读取失败, -2=内存不足
 */
int compress_file(const char *filename,
                  HuffCode *codes,
                  int *code_lengths,
                  unsigned char **comp_data,
                  unsigned long long *comp_size,
                  unsigned long long *orig_size);

/**
 * @brief 压缩多个文件到归档
 *
 * 将 file_count 个文件压缩到 archive_path 指定的归档文件中。
 * 支持通配符已在调用前由 CLI 层展开。
 *
 * @param archive_path  输出归档文件路径
 * @param filenames     输入文件路径数组
 * @param file_count    文件数量
 * @param flags         归档标志位（如保留目录结构）
 * @return 0=成功, -1=失败
 */
int compress_archive(const char *archive_path,
                     char **filenames,
                     int file_count,
                     unsigned short flags);

#endif /* COMPRESS_H */
