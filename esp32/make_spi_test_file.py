import argparse
import os
import zlib

BLOCK_SIZE = 256
DEFAULT_SIZE = 512 * 1024


def expected_byte(absolute_offset):
    block_index, byte_offset = divmod(absolute_offset, BLOCK_SIZE)
    if byte_offset < 4:
        return (block_index >> (byte_offset * 8)) & 0xFF
    return (block_index * 31 + byte_offset * 17 + 0x5A) & 0xFF


def build_test_data(size):
    if size < 0:
        raise ValueError("size must be non-negative")
    return bytes(expected_byte(offset) for offset in range(size))


def main():
    parser = argparse.ArgumentParser(description="生成SPI确定性链路测试文件")
    parser.add_argument("path", nargs="?", default="spi_test_512k.bin")
    parser.add_argument("--size", type=int, default=DEFAULT_SIZE)
    args = parser.parse_args()

    data = build_test_data(args.size)
    with open(args.path, "wb") as output:
        output.write(data)

    crc = zlib.crc32(data) & 0xFFFFFFFF
    print("生成文件:", os.path.abspath(args.path))
    print("大小:", len(data), "CRC32: %08X" % crc)


if __name__ == "__main__":
    main()
