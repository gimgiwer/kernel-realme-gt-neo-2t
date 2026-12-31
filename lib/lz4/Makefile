ccflags-y += -O3
CFLAGS_lz4_compress.o += -Wno-declaration-after-statement -Wno-unused-function
CFLAGS_lz4_decompress.o += -Wno-declaration-after-statement -Wno-unused-function

obj-$(CONFIG_LZ4_COMPRESS) += lz4_compress.o
obj-$(CONFIG_LZ4HC_COMPRESS) += lz4hc_compress.o
obj-$(CONFIG_LZ4_DECOMPRESS) += lz4_decompress.o
