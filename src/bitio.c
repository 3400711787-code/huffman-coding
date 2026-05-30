/**
 * @file bitio.c
 * @brief 位级I/O实现 —— 缓冲式按位读写
 *
 * BitWriter 的写入顺序为 MSB 优先（Most Significant Bit first），
 * 即先写 code 的最高位，最后写最低位。
 * 这与规范霍夫曼编码的惯例一致。
 */

#include "bitio.h"

/* ================================================================
 *                       位写入器 (BitWriter)
 * ================================================================ */

/**
 * @brief 初始化位写入器
 * @details 将内部状态清零，关联到指定的输出文件。
 *          注意：不会自动设置文件的二进制模式，调用者需确保文件以 "wb" 打开。
 */
void bw_init(BitWriter *bw, FILE *fp)
{
    bw->fp = fp;
    bw->buffer = 0;
    bw->bit_count = 0;
    bw->total_bits = 0;
}

/**
 * @brief 写入一个 bit
 * @details 将 bit 放入缓冲区最低位，当累积满 8 位后自动写入文件。
 *          bit_count 统计的是缓冲区中已有的位数（0–7），
 *          写入新 bit 后 bit_count++，达到 8 则 flush 一轮。
 */
void bw_write_bit(BitWriter *bw, int bit)
{
    /* 将新 bit 放到 buffer 的最高可用位 */
    bw->buffer = (unsigned char)((bw->buffer << 1) | (bit & 1));
    bw->bit_count++;
    bw->total_bits++;

    /* 累积 8 位 → 写入文件 */
    if (bw->bit_count == 8) {
        fputc(bw->buffer, bw->fp);
        bw->buffer = 0;
        bw->bit_count = 0;
    }
}

/**
 * @brief 写入多位编码
 * @details 从 code 的 MSB（第 length-1 位）写到 LSB（第 0 位）。
 *          例如 code=6(110b), length=3 → 依次写入 1, 1, 0。
 */
void bw_write_bits(BitWriter *bw, unsigned int code, int length)
{
    /* 从最高位到最低位逐位写入 */
    for (int i = length - 1; i >= 0; i--) {
        int bit = (code >> i) & 1;
        bw_write_bit(bw, bit);
    }
}

/**
 * @brief 刷新缓冲区
 * @details 若缓冲区中还有未满 8 位的剩余数据（bit_count > 0），
 *          将其左移后填入 0 补齐到 8 位，然后写入文件。
 *          此操作在压缩完成后调用以确保所有数据落盘。
 *          解压时解码器会忽略补齐的填充位，因为文件大小已提前记录。
 */
void bw_flush(BitWriter *bw)
{
    if (bw->bit_count > 0) {
        /* 左移补齐到 8 位，低位补 0 */
        bw->buffer = (unsigned char)(bw->buffer << (8 - bw->bit_count));
        fputc(bw->buffer, bw->fp);
        bw->buffer = 0;
        bw->bit_count = 0;
    }
    fflush(bw->fp);
}

/* ================================================================
 *                       位读取器 (BitReader)
 * ================================================================ */

/**
 * @brief 初始化位读取器
 * @details 关联到指定的输入文件，初始状态无缓冲数据。
 *          调用者需确保文件以 "rb" 打开。
 */
void br_init(BitReader *br, FILE *fp)
{
    br->fp = fp;
    br->buffer = 0;
    br->bit_count = 0;
    br->total_bits = 0;
}

/**
 * @brief 读取一个 bit
 * @details 当 bit_count 为 0 时从文件读入一个新字节到 buffer，
 *          然后从 buffer 的 MSB 开始逐位返回。
 *          读到文件末尾时返回 -1。
 *
 *          读取顺序与写入顺序一致：先写入的 MSB 先被读出。
 */
int br_read_bit(BitReader *br)
{
    /* 缓冲区空 → 读一个新字节 */
    if (br->bit_count == 0) {
        int c = fgetc(br->fp);
        if (c == EOF) {
            return -1; /* 文件结束 */
        }
        br->buffer = (unsigned char)c;
        br->bit_count = 8;
    }

    /* 从高位（bit 7）开始取，即先写入的 bit */
    br->bit_count--;
    int bit = (br->buffer >> br->bit_count) & 1;
    br->total_bits++;
    return bit;
}

/**
 * @brief 读取多位
 * @details 逐位读取并拼接到结果中，先读到的位放在高位。
 *          如果中途遇到 EOF，则返回已读取的部分（可能少于 length 位）。
 */
unsigned int br_read_bits(BitReader *br, int length)
{
    unsigned int result = 0;
    for (int i = 0; i < length; i++) {
        int bit = br_read_bit(br);
        if (bit == -1) {
            return result; /* 提前结束 */
        }
        result = (result << 1) | bit;
    }
    return result;
}
