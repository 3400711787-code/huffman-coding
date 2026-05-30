/**
 * @file huffman.c
 * @brief 霍夫曼编解码核心实现
 *
 * 详细算法说明:
 *
 * === 构建霍夫曼树（最小堆 + 贪心合并）===
 * 1. 为每个 freq>0 的符号创建叶子节点
 * 2. 将所有叶子加入最小堆（按频率比较）
 * 3. 循环: 取两个最小频率节点 → 创建新内部节点（频率=两者之和）→ 放回堆
 * 4. 堆中只剩一个节点时即为树根
 * 5. 特殊情况: 只有一个叶子时，创建虚拟父节点以避免空树
 *
 * === 规范霍夫曼编码 ===
 * 传统方法需要在压缩文件中存储整棵霍夫曼树，开销较大。
 * 规范编码只需要存储每个符号的"码长"，解码端可据此重建:
 *   - 码长相同 → 编码值连续递增
 *   - 码长递增 → 编码值左移一位
 *
 * 具体步骤:
 *   1. 统计每码长的符号数 bl_count[len]
 *   2. 计算每码长的起始编码:
 *        code = 0
 *        for bits = 1..max_len:
 *          code = (code + bl_count[bits-1]) << 1
 *          next_code[bits] = code
 *   3. 按码长递增、符号值递增顺序分配编码
 *
 * === 从码长重建树 ===
 * 先由码长反推规范编码，再逐符号将编码对应的路径插入树中。
 * 解码时从根开始，每读 1 bit 就沿树下降一层，直到叶子。
 */

#include "huffman.h"
#include <stdlib.h>
#include <string.h>

/* ================================================================
 *                  最小堆（用于构建霍夫曼树）
 * ================================================================ */

/**
 * @brief 最小堆结构
 * @details 堆中存储的是 nodes 数组的索引。
 *          比较键为 nodes[idx].freq（出现频率）。
 *          频率相同时，叶子节点优先于内部节点（保持稳定性）。
 */
typedef struct {
    int *data;       /* 存储节点索引的数组 */
    int size;        /* 当前堆大小 */
    int capacity;    /* 堆容量 */
} MinHeap;

/**
 * @brief 初始化最小堆
 */
static void heap_init(MinHeap *heap, int capacity)
{
    heap->data = (int *)malloc(sizeof(int) * capacity);
    heap->size = 0;
    heap->capacity = capacity;
}

/**
 * @brief 释放最小堆
 */
static void heap_free(MinHeap *heap)
{
    free(heap->data);
    heap->data = NULL;
    heap->size = 0;
}

/**
 * @brief 上浮操作
 * @details 将 index 位置的元素向上移动以维护堆性质。
 *          频率小的在上；频率相同时叶子（symbol != -1）优先。
 */
static void heap_sift_up(MinHeap *heap, HuffNode *nodes, int idx)
{
    int child = idx;
    while (child > 0) {
        int parent = (child - 1) / 2;
        unsigned long long child_freq = nodes[heap->data[child]].freq;
        unsigned long long parent_freq = nodes[heap->data[parent]].freq;

        /* 需要上浮的条件: 子节点频率更小，或频率相同但子是叶子 */
        int need_swap = 0;
        if (child_freq < parent_freq) {
            need_swap = 1;
        } else if (child_freq == parent_freq) {
            /* 叶子优先于内部节点 */
            if (nodes[heap->data[child]].symbol != -1 &&
                nodes[heap->data[parent]].symbol == -1) {
                need_swap = 1;
            }
        }

        if (!need_swap) break;

        /* 交换 */
        int tmp = heap->data[child];
        heap->data[child] = heap->data[parent];
        heap->data[parent] = tmp;
        child = parent;
    }
}

/**
 * @brief 下沉操作
 * @details 将 index 位置的元素向下移动以维护堆性质。
 */
static void heap_sift_down(MinHeap *heap, HuffNode *nodes, int idx)
{
    int parent = idx;
    while (1) {
        int smallest = parent;
        int left = 2 * parent + 1;
        int right = 2 * parent + 2;

        /* 与左子比较 */
        if (left < heap->size) {
            unsigned long long left_freq = nodes[heap->data[left]].freq;
            unsigned long long small_freq = nodes[heap->data[smallest]].freq;
            if (left_freq < small_freq ||
                (left_freq == small_freq &&
                 nodes[heap->data[left]].symbol != -1 &&
                 nodes[heap->data[smallest]].symbol == -1)) {
                smallest = left;
            }
        }

        /* 与右子比较 */
        if (right < heap->size) {
            unsigned long long right_freq = nodes[heap->data[right]].freq;
            unsigned long long small_freq = nodes[heap->data[smallest]].freq;
            if (right_freq < small_freq ||
                (right_freq == small_freq &&
                 nodes[heap->data[right]].symbol != -1 &&
                 nodes[heap->data[smallest]].symbol == -1)) {
                smallest = right;
            }
        }

        if (smallest == parent) break;

        /* 交换 */
        int tmp = heap->data[parent];
        heap->data[parent] = heap->data[smallest];
        heap->data[smallest] = tmp;
        parent = smallest;
    }
}

/**
 * @brief 向堆中插入节点索引
 */
static void heap_push(MinHeap *heap, HuffNode *nodes, int node_idx)
{
    heap->data[heap->size] = node_idx;
    heap->size++;
    heap_sift_up(heap, nodes, heap->size - 1);
}

/**
 * @brief 从堆中取出最小频率节点索引
 */
static int heap_pop(MinHeap *heap, HuffNode *nodes)
{
    int result = heap->data[0];
    heap->size--;
    if (heap->size > 0) {
        heap->data[0] = heap->data[heap->size];
        heap_sift_down(heap, nodes, 0);
    }
    return result;
}

/* ================================================================
 *                   霍夫曼树构建
 * ================================================================ */

/**
 * @brief 根据频率表构建霍夫曼树
 *
 * 算法:
 *   1. 为每个 freq>0 的符号创建叶子节点，加入最小堆
 *   2. 当堆中只剩一个节点时停止:
 *        a. 取出频率最小的两个节点 (left, right)
 *        b. 创建内部节点: freq = left.freq + right.freq
 *        c. 将内部节点放回堆
 *   3. 堆中最后一个节点即为根
 *
 * 特殊处理:
 *   - 所有频率为 0: 返回 -1 (空文件)
 *   - 只有一个符号: 创建虚拟父节点，使得该符号的码长为 1 位
 *
 * @param freq         频率数组 (索引=符号值)
 * @param num_symbols  符号数 (256)
 * @param nodes        输出节点数组
 * @param node_count   输出实际节点数
 * @return 根节点索引；-1 表示无数据
 */
int huff_build_tree(const unsigned long long *freq, int num_symbols,
                    HuffNode *nodes, int *node_count)
{
    MinHeap heap;
    heap_init(&heap, MAX_NODES);
    *node_count = 0;

    /* 第一步: 为每个出现的符号创建叶子节点 */
    for (int i = 0; i < num_symbols; i++) {
        if (freq[i] > 0) {
            nodes[*node_count].symbol = i;
            nodes[*node_count].freq = freq[i];
            nodes[*node_count].left = -1;
            nodes[*node_count].right = -1;
            heap_push(&heap, nodes, *node_count);
            (*node_count)++;
        }
    }

    /* 无数据 → 返回 -1 */
    if (heap.size == 0) {
        heap_free(&heap);
        return -1;
    }

    /* 特殊处理: 只有一个符号 → 创建虚拟父节点 */
    /* 这样该符号的编码长度为 1 位而非 0 位 */
    if (heap.size == 1) {
        int leaf = heap_pop(&heap, nodes);
        nodes[*node_count].symbol = -1;          /* 内部节点 */
        nodes[*node_count].freq = nodes[leaf].freq;
        nodes[*node_count].left = leaf;
        nodes[*node_count].right = -1;
        int root = *node_count;
        (*node_count)++;
        heap_free(&heap);
        return root;
    }

    /* 第二步: 循环合并最小的两个节点 */
    while (heap.size > 1) {
        int left = heap_pop(&heap, nodes);
        int right = heap_pop(&heap, nodes);

        nodes[*node_count].symbol = -1;  /* 内部节点 */
        nodes[*node_count].freq = nodes[left].freq + nodes[right].freq;
        nodes[*node_count].left = left;
        nodes[*node_count].right = right;
        heap_push(&heap, nodes, *node_count);
        (*node_count)++;
    }

    int root = heap_pop(&heap, nodes);
    heap_free(&heap);
    return root;
}

/* ================================================================
 *               码长提取（深度优先遍历）
 * ================================================================ */

/**
 * @brief 递归遍历霍夫曼树，计算每个叶子符号的深度（即码长）
 * @param nodes        节点数组
 * @param node_idx     当前节点索引
 * @param depth        当前深度
 * @param code_lengths 输出码长数组
 */
static void calc_code_lengths(const HuffNode *nodes, int node_idx,
                              int depth, int *code_lengths)
{
    /* 叶子节点 → 记录码长 */
    if (nodes[node_idx].left == -1 && nodes[node_idx].right == -1) {
        code_lengths[nodes[node_idx].symbol] = depth;
        return;
    }

    /* 内部节点 → 递归左右子树 */
    if (nodes[node_idx].left != -1) {
        calc_code_lengths(nodes, nodes[node_idx].left, depth + 1, code_lengths);
    }
    if (nodes[node_idx].right != -1) {
        calc_code_lengths(nodes, nodes[node_idx].right, depth + 1, code_lengths);
    }
}

/**
 * @brief 获取所有符号的码长
 * @details 对树进行一次深度优先遍历，到达叶子时记录当前深度。
 *          如果只有一个符号且有虚拟父节点，码长为 1。
 */
void huff_get_code_lengths(const HuffNode *nodes, int root,
                           int *code_lengths)
{
    /* 初始化全部为 0 */
    for (int i = 0; i < MAX_SYMBOLS; i++) {
        code_lengths[i] = 0;
    }

    if (root < 0) return;

    /* 特殊处理: 根就是叶子（被虚拟父节点包裹）→ 码长视为 1 */
    if (nodes[root].symbol != -1) {
        code_lengths[nodes[root].symbol] = 1;
        return;
    }

    /* 从根开始深度遍历（根不计深度） */
    calc_code_lengths(nodes, root, 0, code_lengths);

    /* 后处理: 确保没有码长为 0 的有效符号 */
    /* （由只有一个符号 + 虚拟父节点的情况覆盖） */
}

/* ================================================================
 *                规范霍夫曼编码生成
 * ================================================================ */

/**
 * @brief 从码长数组生成规范霍夫曼编码
 *
 * 算法（RFC 1951 / DEFLATE 规范）:
 *   1. 统计每种码长的符号数 → bl_count[len]
 *   2. 计算每种码长的起始编码值:
 *        code = 0
 *        for bits in 1..max_len:
 *          code = (code + bl_count[bits-1]) << 1
 *          next_code[bits] = code
 *   3. 按码长递增、同码长内按符号值递增的顺序分配编码
 *
 * 例: 假设码长分布为 {A:2, B:1, C:3, D:3}
 *     码长1: B
 *     码长2: A
 *     码长3: C, D
 *
 *     起始编码: next_code[1]=0, next_code[2]=2, next_code[3]=6
 *     分配:
 *       B: code=0 (1位: 0b0)
 *       A: code=2 (2位: 0b10)
 *       C: code=6 (3位: 0b110)
 *       D: code=7 (3位: 0b111)
 */
void huff_generate_canonical_codes(const int *code_lengths, HuffCode *codes)
{
    /* 初始化 */
    for (int i = 0; i < MAX_SYMBOLS; i++) {
        codes[i].code = 0;
        codes[i].length = code_lengths[i];
    }

    /* --- 第一步: 统计每种码长的符号数 --- */
    int bl_count[MAX_BITLEN + 2] = {0};  /* +2 防止越界 */
    int max_len = 0;
    for (int i = 0; i < MAX_SYMBOLS; i++) {
        int len = code_lengths[i];
        if (len > 0) {
            bl_count[len]++;
            if (len > max_len) max_len = len;
        }
    }

    /* --- 第二步: 计算每种码长的起始编码 --- */
    unsigned int code = 0;
    unsigned int next_code[MAX_BITLEN + 2];
    for (int bits = 1; bits <= max_len; bits++) {
        code = (code + bl_count[bits - 1]) << 1;
        next_code[bits] = code;
    }

    /* --- 第三步: 分配规范编码 --- */
    /* 按码长递增遍历，同码长按符号值自然递增 */
    for (int bits = 1; bits <= max_len; bits++) {
        for (int sym = 0; sym < MAX_SYMBOLS; sym++) {
            if (code_lengths[sym] == bits) {
                codes[sym].code = next_code[bits];
                next_code[bits]++;
            }
        }
    }
}

/* ================================================================
 *                  从码长重建解码树
 * ================================================================ */

/**
 * @brief 从码长数组重建霍夫曼树
 *
 * 步骤:
 *   1. 用规范编码规则从码长恢复出每个符号的二进制编码
 *   2. 按符号的码长递增顺序，逐个将编码路径插入树中
 *   3. 创建内部节点时自动扩展 node_count
 *
 * 插入逻辑:
 *   从根开始，依次看编码的每一位:
 *     0 → 走左子树（若无则创建）
 *     1 → 走右子树（若无则创建）
 *   到达最后一层时将当前节点标记为叶子并记录符号值。
 *
 * @param code_lengths 每个符号的码长
 * @param num_symbols  符号数 (256)
 * @param nodes        输出节点数组
 * @return 根节点索引
 */
int huff_rebuild_tree(const int *code_lengths, int num_symbols,
                      HuffNode *nodes)
{
    /* 先恢复规范编码 */
    HuffCode codes[MAX_SYMBOLS];
    huff_generate_canonical_codes(code_lengths, codes);

    /* 初始化根节点 */
    int node_count = 0;
    nodes[0].symbol = -1;
    nodes[0].left = -1;
    nodes[0].right = -1;
    node_count = 1;
    int root = 0;

    /* 找出最大码长 */
    int max_len = 0;
    for (int i = 0; i < num_symbols; i++) {
        if (code_lengths[i] > max_len) max_len = code_lengths[i];
    }

    /* 按码长递增、符号值递增顺序插入 */
    for (int len = 1; len <= max_len; len++) {
        for (int sym = 0; sym < num_symbols; sym++) {
            if (code_lengths[sym] != len) continue;

            /* 在树中为此编码创建路径 */
            unsigned int code = codes[sym].code;
            int cur = root;

            /* 遍历编码的每一位（MSB 优先） */
            for (int bit_pos = len - 1; bit_pos >= 0; bit_pos--) {
                int bit = (code >> bit_pos) & 1;

                if (bit == 0) {
                    /* 走左边，无则创建 */
                    if (nodes[cur].left == -1) {
                        nodes[cur].left = node_count;
                        nodes[node_count].symbol = -1;
                        nodes[node_count].left = -1;
                        nodes[node_count].right = -1;
                        node_count++;
                    }
                    cur = nodes[cur].left;
                } else {
                    /* 走右边，无则创建 */
                    if (nodes[cur].right == -1) {
                        nodes[cur].right = node_count;
                        nodes[node_count].symbol = -1;
                        nodes[node_count].left = -1;
                        nodes[node_count].right = -1;
                        node_count++;
                    }
                    cur = nodes[cur].right;
                }
            }

            /* 到达叶子位置，标记符号 */
            nodes[cur].symbol = sym;
        }
    }

    return root;
}

/* ================================================================
 *                     符号解码
 * ================================================================ */

/**
 * @brief 从位流中解码一个符号
 *
 * 从树根开始，每次读 1 bit 决定向左(0)还是向右(1)走，
 * 到达叶子节点后返回其 symbol 值。
 *
 * @param nodes  霍夫曼节点数组
 * @param root   根节点索引
 * @param br     位读取器
 * @return 解码出的符号 (0~255)，出错返回 -1
 */
int huff_decode_symbol(const HuffNode *nodes, int root, BitReader *br)
{
    int cur = root;

    /* 沿树向下，直到叶子 */
    while (nodes[cur].left != -1 || nodes[cur].right != -1) {
        int bit = br_read_bit(br);
        if (bit == -1) {
            return -1;  /* 意外的文件结尾 */
        }

        if (bit == 0) {
            cur = nodes[cur].left;
        } else {
            cur = nodes[cur].right;
        }

        /* 路径不存在 → 数据损坏 */
        if (cur == -1) {
            return -1;
        }
    }

    return nodes[cur].symbol;
}
