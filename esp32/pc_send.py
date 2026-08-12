import socket
import struct
import zlib
import os
import sys
import time

ESP_IP = "10.154.208.35"   # ESP串口打印出来的IP
PORT   = 3333

# 用法: python pc_send.py 要发送的文件路径
path = sys.argv[1] if len(sys.argv) > 1 else "test.bin"

with open(path, "rb") as f:
    data = f.read()

name  = os.path.basename(path).encode("utf-8")
crc   = zlib.crc32(data) & 0xFFFFFFFF
fsize = len(data)

# 组帧: "FILE" + 文件名长度(2,小端) + 文件名 + 文件大小(4,小端) + CRC32(4,小端) + 内容
header = b"FILE"
header += struct.pack("<H", len(name))
header += name
header += struct.pack("<I", fsize)
header += struct.pack("<I", crc)

print("发送文件:", path, "大小:", fsize, "CRC32: %08X" % crc)

s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
s.settimeout(60)
t0 = time.monotonic()
s.connect((ESP_IP, PORT))
s.sendall(header)          # 先发头
s.sendall(data)            # 再发内容

reply = s.recv(256).decode(errors="ignore").strip()
elapsed = time.monotonic() - t0
print("ESP回复:", reply)    # "OK <字节数> <CRC>" 表示成功
print("PC->ESP耗时: %.3f 秒" % elapsed)
s.close()
