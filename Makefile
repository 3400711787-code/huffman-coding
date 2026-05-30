# ================================================================
#  HUFF —— 基于霍夫曼编码的文件压缩工具
#  Makefile (MinGW / GCC on Windows)
# ================================================================

CC       = gcc
CFLAGS   = -O2 -Wall -Wextra -std=c99
LDFLAGS  =

# 源文件
SRC_DIR  = src
SOURCES  = $(SRC_DIR)/main.c \
           $(SRC_DIR)/huffman.c \
           $(SRC_DIR)/compress.c \
           $(SRC_DIR)/decompress.c \
           $(SRC_DIR)/archive.c \
           $(SRC_DIR)/bitio.c \
           $(SRC_DIR)/utils.c

OBJECTS  = $(SOURCES:.c=.o)
TARGET   = huff.exe

# MSVC 兼容: nmake 使用不同的语法
# 若使用 MSVC cl.exe 编译，请参考下方的 MSVC 目标

.PHONY: all clean msvc

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@echo "构建完成: $(TARGET)"

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	@if exist $(SRC_DIR)\*.o del /q $(SRC_DIR)\*.o 2>nul
	@if exist $(TARGET) del /q $(TARGET) 2>nul
	@echo "清除完成"

# MSVC 编译（使用 cl.exe）
# 用法: nmake /f Makefile msvc
msvc:
	cl /O2 /W3 /Fe:$(TARGET) $(SOURCES)
