import socket
import time

ESP_IP = "10.154.208.35"   # ESP串口打印出来的IP
PORT   = 3333

s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
s.settimeout(5)
s.connect((ESP_IP, PORT))
print("已连接ESP", ESP_IP, PORT)

# 先收ESP的问候(证明 ESP->PC 通)
print("ESP说:", s.recv(1024).decode(errors="ignore").strip())

n = 0
try:
    while True:
        msg = "ping %d\n" % n           # 每秒发一条(证明 PC->ESP 通)
        s.sendall(msg.encode())
        print("发送:", msg.strip())
        data = s.recv(1024).decode(errors="ignore").strip()
        print("收到:", data)             # ESP回显回来
        n += 1
        time.sleep(1)
except KeyboardInterrupt:
    pass
finally:
    s.close()
    print("已关闭")
