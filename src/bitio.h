/**
 * @file bitio.h
 * @brief 位级I/O模块 —— 提供按位读写的缓冲机制
 *
 * 压缩时需要将变长的霍夫曼编码按位写入文件，解压时需要从文件逐位读取。
 * 本模块封装了 buffered bit-level I/O，避免直接操作位运算。
 */

#ifndef BITIO_H
#define BITIO_H

#include <stdio.h>

/* ========== 位写入器 ========== */

typedef struct {
    FILE *fp;               /* 输出文件指针 */
    unsigned char buffer;   /* 当前累积的字节缓冲区 */
    int bit_count;          /* 缓冲区中已累积的位数 (0~7) */
    unsigned long long total_bits; /* 已写入的总位数（统计用） */
} BitWriter;

/**
 * @brief 初始化位写入器
 * @param bw  位写入器指针
 * @param fp  已打开的输出文件指针
 */
void bw_init(BitWriter *bw, FILE *fp);

/**
 * @brief 写入一个 bit
 * @param bw   位写入器指针
 * @param bit  要写入的位 (0 或 1，非零视为1)
 */
void bw_write_bit(BitWriter *bw, int bit);

/**
 * @brief 写入多位（将 code 的低 length 位按 MSB 优先顺序写入）
 * @param bw      位写入器指针
 * @param code    编码值
 * @param length  要写入的位数
 */
void bw_write_bits(BitWriter *bw, unsigned int code, int length);

/**
 * @brief 刷新缓冲区 —— 将未满8位的剩余数据右填充0并写入文件
 * @param bw 位写入器指针
 */
void bw_flush(BitWriter *bw);

/* ========== 位读取器 ========== */

typedef struct {
    FILE *fp;               /* 输入文件指针 */
    unsigned char buffer;   /* 当前读取的字节缓冲区 */
    int bit_count;          /* 缓冲区中剩余的未读位数 (0~7)，0表示需要读新字节 */
    unsigned long long total_bits; /* 已读取的总位数（统计用） */
} BitReader;

/**
 * @brief 初始化位读取器
 * @param br  位读取器指针
 * @param fp  已打开的输入文件指针
 */
void br_init(BitReader *br, FILE *fp);

/**
 * @brief 读取一个 bit
 * @param br 位读取器指针
 * @return  0 或 1；若到达文件末尾则返回 -1
 */
int br_read_bit(BitReader *br);

/**
 * @brief 读取多位
 * @param br      位读取器指针
 * @param length  要读取的位数
 * @return  读取到的值（低位对齐）；若中途EOF则返回已读部分
 */
unsigned int br_read_bits(BitReader *br, int length);

#endif /* BITIO_H */
