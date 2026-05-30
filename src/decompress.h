/**
 * @file decompress.h
 * @brief 解压模块 —— 从归档中恢复文件
 */

#ifndef DECOMPRESS_H
#define DECOMPRESS_H

/**
 * @brief 解压归档中的所有文件
 *
 * 步骤:
 *   1. 打开归档，验证头部
 *   2. 依次读取文件条目，重建霍夫曼树
 *   3. 读取压缩数据，逐符号解码
 *   4. 将解码结果写入目标文件
 *
 * @param archive_path  归档文件路径
 * @param dest_dir      目标目录（NULL 表示当前目录）
 * @return 0=成功, -1=失败
 */
int decompress_archive(const char *archive_path, const char *dest_dir);

/**
 * @brief 列出归档内容
 * @param archive_path 归档文件路径
 * @return 0=成功, -1=失败
 */
int list_archive(const char *archive_path);

/**
 * @brief 测试归档完整性（解压但不写入文件）
 * @param archive_path 归档文件路径
 * @return 0=完整性OK, -1=数据损坏或读取错误
 */
int test_archive(const char *archive_path);

#endif /* DECOMPRESS_H */
