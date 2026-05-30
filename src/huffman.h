/**
 * @file huffman.h
 * @brief 霍夫曼编解码模块 —— 树构建、规范编码生成、解码
 *
 * 使用规范霍夫曼编码（Canonical Huffman Code）:
 *   1. 统计字节频率
 *   2. 构建霍夫曼树（最小堆合并）
 *   3. 遍历树获得每个符号的码长
 *   4. 用规范编码规则生成前缀码
 *
 * 解码端只需码长数组即可重建相同的编码表，无需传输完整树结构。
 * 这比直接存储霍夫曼树更紧凑。
 *
 * 符号空间: 0–255 (共 256 个字节值)
 * 最大码长: 255 位（理论最坏情况，实际通常在 20 位以内）
 */

#ifndef HUFFMAN_H
#define HUFFMAN_H

#include "bitio.h"

/* ---- 常量 ---- */

#define MAX_SYMBOLS 256      /* 字节值范围 0~255 */
#define MAX_BITLEN  255      /* 最大码长 */
#define MAX_NODES   511      /* 最大节点数: 256 叶子 + 最多 255 内部节点 */

/* ---- 数据结构 ---- */

/**
 * @brief 霍夫曼树节点
 *
 * 使用数组存储整棵树，child 用索引而非指针，
 * 方便在归档文件中序列化 / 反序列化。
 */
typedef struct {
    int symbol;                    /* 字节值 (0~255)，内部节点为 -1 */
    unsigned long long freq;       /* 该符号在文件中出现的频率 */
    int left;                      /* 左子节点索引，-1 表示无 */
    int right;                     /* 右子节点索引，-1 表示无 */
} HuffNode;

/**
 * @brief 霍夫曼编码条目
 */
typedef struct {
    unsigned int code;   /* 二进制编码（右对齐） */
    int length;          /* 编码长度（位数），0 表示该符号未出现 */
} HuffCode;

/* ---- 函数声明 ---- */

/**
 * @brief 根据频率表构建霍夫曼树
 * @param freq         输入: 256 个符号的频率数组
 * @param num_symbols  符号数量 (256)
 * @param nodes        输出: 存储所有节点的数组（由调用者分配 MAX_NODES 大小）
 * @param node_count   输出: 实际创建的节点数
 * @return 根节点在 nodes 数组中的索引；若无数据则返回 -1
 */
int huff_build_tree(const unsigned long long *freq, int num_symbols,
                    HuffNode *nodes, int *node_count);

/**
 * @brief 遍历霍夫曼树获得每个符号的码长
 * @param nodes        霍夫曼节点数组
 * @param root         根节点索引
 * @param code_lengths 输出: code_lengths[symbol] = 码长（位），0 表示未出现
 */
void huff_get_code_lengths(const HuffNode *nodes, int root,
                           int *code_lengths);

/**
 * @brief 从码长数组生成规范霍夫曼编码表
 *
 * 规范编码规则:
 *   1. 按码长递增排序
 *   2. 相同码长内按符号值递增排序
 *   3. 第一个编码为全 0
 *   4. 每分配一个编码，编码值+1；换到下一个码长时编码值左移1位
 *
 * @param code_lengths 输入: 每个符号的码长
 * @param codes        输出: codes[symbol] = {code, length}
 */
void huff_generate_canonical_codes(const int *code_lengths, HuffCode *codes);

/**
 * @brief 从码长数组重建霍夫曼解码树
 *
 * 先根据码长用规范编码规则反推编码，再逐符号插入树中。
 *
 * @param code_lengths 输入: 每个符号的码长
 * @param num_symbols  符号数量 (256)
 * @param nodes        输出: 重建的节点数组（调用者分配 MAX_NODES 大小）
 * @return 根节点索引
 */
int huff_rebuild_tree(const int *code_lengths, int num_symbols,
                      HuffNode *nodes);

/**
 * @brief 使用霍夫曼树解码一个符号
 * @param nodes  霍夫曼节点数组
 * @param root   根节点索引
 * @param br     位读取器
 * @return 解码出的符号值 (0~255)；出错或 EOF 返回 -1
 */
int huff_decode_symbol(const HuffNode *nodes, int root, BitReader *br);

#endif /* HUFFMAN_H */
