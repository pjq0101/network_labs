# 多线程聊天程序

基于流式Socket的C++多线程聊天程序，支持中英文聊天和数据包丢失检测。

## 功能特性

- ✅ 支持中英文聊天
- ✅ 多线程架构，支持多人同时聊天
- ✅ 数据包丢失检测和统计
- ✅ 心跳机制维持连接
- ✅ 基于序列号的确认机制
- ✅ 实时统计信息显示
- ✅ 结构清晰的C++代码

## 协议设计

### 消息类型
- **LOGIN**: 登录消息
- **MSG**: 聊天消息
- **ACK**: 确认消息
- **HEARTBEAT**: 心跳消息
- **LOGOUT**: 登出消息
- **USERLIST**: 用户列表消息
- **ERROR**: 错误消息

### 消息格式
所有消息采用JSON格式，包含以下字段：
- `type`: 消息类型
- `seq`: 序列号（用于确认机制）
- `from`: 发送者
- `to`: 接收者
- `timestamp`: 时间戳（ISO8601格式）
- `body`: 消息内容
- `ack_seq`: ACK序列号（仅ACK消息）

### 时序流程
1. 客户端连接服务器
2. 发送LOGIN消息登录
3. 定期发送HEARTBEAT维持连接
4. 发送MSG消息进行聊天
5. 接收方发送ACK确认收到消息
6. 发送LOGOUT消息或断开连接

## 编译方法

### Windows (推荐)
```bash
# 使用提供的编译脚本
build.bat

# 或手动编译
g++ -std=c++11 -O2 -o server.exe server.cpp chat_protocol.cpp -lws2_32
g++ -std=c++11 -O2 -o client.exe client.cpp chat_protocol.cpp -lws2_32
```

### 使用Visual Studio
```bash
cl /EHsc /Fe:server.exe server.cpp chat_protocol.cpp ws2_32.lib
cl /EHsc /Fe:client.exe client.cpp chat_protocol.cpp ws2_32.lib
```

## 使用方法

### 1. 启动服务器
```bash
server.exe
```
服务器将在端口5555上监听客户端连接。

### 2. 启动客户端
```bash
# 使用默认用户名 "guest"
client.exe

# 指定用户名
client.exe 张三
client.exe Alice
```

### 3. 客户端命令
- 直接输入消息进行聊天（支持中英文）
- `/help` - 显示帮助信息
- `/nick <新昵称>` - 更改昵称
- `/stats` - 显示统计信息
- `/quit` - 退出聊天

## 程序架构

### 服务器端模块
- **ChatServer类**: 主服务器类
- **ClientInfo结构**: 客户端信息管理
- **PendingAck结构**: 待确认消息管理
- **ProtocolUtils类**: 协议工具函数

### 客户端模块
- **ChatClient类**: 主客户端类
- **多线程处理**: 接收线程、心跳线程、主线程
- **统计功能**: 消息计数、ACK计数、丢包统计

### 核心功能
- **消息帧处理**: 4字节长度头 + JSON载荷
- **线程同步**: 使用mutex保护共享资源
- **错误处理**: 完善的错误检测和恢复机制
- **资源管理**: RAII原则管理资源

## 测试方法

### 功能测试
1. 启动服务器
2. 启动多个客户端
3. 测试中英文消息发送
4. 测试昵称更改
5. 测试统计信息显示
6. 测试客户端断开重连

### 性能测试
1. 同时连接多个客户端（建议10-20个）
2. 发送大量消息测试吞吐量
3. 观察数据包丢失统计
4. 测试长时间运行稳定性

### 数据包丢失检测
程序会自动统计：
- 总消息数
- 总ACK数
- 丢失数据包数
- 丢包率

## 技术特点

- **C++11标准**: 使用现代C++特性
- **RAII原则**: 自动资源管理
- **异常安全**: 完善的异常处理
- **线程安全**: 使用mutex保护共享数据
- **内存安全**: 避免内存泄漏和越界访问
- **跨平台兼容**: 支持Windows平台

## 文件结构

```
├── server.cpp          # 服务器主程序
├── client.cpp          # 客户端主程序
├── chat_protocol.h     # 协议定义头文件
├── chat_protocol.cpp   # 协议实现文件
├── build.bat          # Windows编译脚本
└── README.md          # 说明文档
```

## 注意事项

1. 确保Windows防火墙允许程序访问网络
2. 如果端口5555被占用，可以修改`SERVER_PORT`常量
3. 程序使用UTF-8编码，确保控制台支持中文显示
4. 建议在Windows 10或更高版本上运行

## 扩展功能

可以考虑添加的功能：
- 私聊功能（点对点消息）
- 文件传输功能
- 消息历史记录
- 用户认证和权限管理
- 图形界面版本
- 跨平台支持（Linux/macOS）
