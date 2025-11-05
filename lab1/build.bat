@echo off
echo 编译聊天程序...

echo 编译服务器...
g++ -std=c++11 -O2 -o server.exe server.cpp chat_protocol.cpp -lws2_32
if %errorlevel% neq 0 (
    echo 服务器编译失败！
    pause
    exit /b 1
)

echo 编译客户端...
g++ -std=c++11 -O2 -o client.exe client.cpp chat_protocol.cpp -lws2_32
if %errorlevel% neq 0 (
    echo 客户端编译失败！
    pause
    exit /b 1
)

echo 编译完成！
echo 生成的文件：
echo   server.exe - 聊天服务器
echo   client.exe - 聊天客户端
echo.
echo 使用方法：
echo   1. 先运行 server.exe 启动服务器
echo   2. 再运行 client.exe [用户名] 启动客户端
echo   3. 支持多个客户端同时连接
echo.
pause
