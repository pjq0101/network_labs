// client.cpp
// 多线程聊天客户端 - C++版本
// 编译: g++ -o client.exe client.cpp chat_protocol.cpp -lws2_32
// 或: cl /EHsc /Fe:client.exe client.cpp chat_protocol.cpp ws2_32.lib

#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iostream>
#include <string>
#include <thread>
#include <atomic>
#include <mutex>
#include <memory>
#include <iomanip>
#include <iostream>
#include "chat_protocol.h"

#pragma comment(lib, "Ws2_32.lib")

// UTF-8 -> WriteConsoleW 帮助函数（将 UTF-8 字符串正确输出到 Windows 控制台）
static void printUtf8(const std::string& s) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == INVALID_HANDLE_VALUE || hOut == NULL) {
        // 退回到标准输出（可能会乱码），但至少不会崩溃
        std::cout << s;
        return;
    }
    // 先把 UTF-8 转为宽字符串（UTF-16）
    int wlen = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (wlen <= 0) {
        std::cout << s;
        return;
    }
    std::wstring wstr;
    wstr.resize(wlen);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &wstr[0], wlen);
    // 去掉末尾的 NUL
    if (!wstr.empty() && wstr.back() == L'\0') wstr.pop_back();
    DWORD written = 0;
    WriteConsoleW(hOut, wstr.c_str(), (DWORD)wstr.length(), &written, nullptr);
}

class ChatClient {
private:
    SOCKET socket_;
    std::atomic<bool> running_;
    std::string name_;
    std::atomic<unsigned int> seq_;
    
    std::atomic<int> message_count_;
    std::atomic<int> ack_count_;
    std::atomic<int> lost_packets_;
    
    std::mutex io_mutex_;
    
public:
    ChatClient() : socket_(INVALID_SOCKET), running_(false), seq_(1),
                   message_count_(0), ack_count_(0), lost_packets_(0) {}
    
    ~ChatClient() {
        disconnect();
    }
    
    bool connect(const std::string& server_addr = "127.0.0.1", int port = SERVER_PORT) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            std::cerr << "WSAStartup failed" << std::endl;
            return false;
        }
        
        // 设置控制台为UTF-8编码以支持中文
        SetConsoleOutputCP(65001);
        SetConsoleCP(65001);
        
        socket_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (socket_ == INVALID_SOCKET) {
            std::cerr << "Socket creation failed" << std::endl;
            WSACleanup();
            return false;
        }
        
        sockaddr_in server;
        server.sin_family = AF_INET;
        // 使用 InetPtonA 代替已弃用的 inet_addr，避免 C4996 警告并正确解析 IPv4 文本地址
        if (InetPtonA(AF_INET, server_addr.c_str(), &server.sin_addr) != 1) {
            std::cerr << "Invalid server address: " << server_addr << std::endl;
            closesocket(socket_);
            WSACleanup();
            return false;
        }
        server.sin_port = htons(port);
        
        if (::connect(socket_, (sockaddr*)&server, sizeof(server)) == SOCKET_ERROR) {
            std::cerr << "Connect failed" << std::endl;
            closesocket(socket_);
            WSACleanup();
            return false;
        }
        
        running_ = true;
        
        std::cout << "[INFO] Connected to server " << server_addr << ":" << port << std::endl;
        std::cout << "[INFO] Supports both Chinese and English chat, type '/help' for help" << std::endl;
        
        return true;
    }
    
    void disconnect() {
        if (running_) {
            running_ = false;
            
            // 发送登出消息
            ChatMessage logout_msg;
            logout_msg.type = MessageType::LOGOUT;
            logout_msg.from = name_;
            logout_msg.timestamp = ProtocolUtils::getTimestamp();
            std::string logout_json = ProtocolUtils::serializeMessage(logout_msg);
            sendFrame(logout_json);
            
            Sleep(200);
        }
        
        if (socket_ != INVALID_SOCKET) {
            closesocket(socket_);
            socket_ = INVALID_SOCKET;
        }
        
        WSACleanup();
    }
    
    bool login(const std::string& username) {
        name_ = username;
        
        ChatMessage login_msg;
        login_msg.type = MessageType::LOGIN;
        login_msg.seq = 0;
        login_msg.from = name_;
        login_msg.timestamp = ProtocolUtils::getTimestamp();
        login_msg.body = "client";
        
        std::string login_json = ProtocolUtils::serializeMessage(login_msg);
        if (sendFrame(login_json) != 0) {
            std::cerr << "[ERROR] Login message send failed" << std::endl;
            return false;
        }
        
        return true;
    }
    
    void run() {
        // 启动接收线程
        std::thread receiver_thread(&ChatClient::receiverThread, this);
        
        // 启动心跳线程
        std::thread heartbeat_thread(&ChatClient::heartbeatThread, this);
        
        // 主循环处理用户输入
        std::string line;
        while (running_) {
            std::cout << "> ";
            if (!std::getline(std::cin, line)) {
                break;
            }
            
            if (line.empty()) continue;
            
            if (line == "/quit") {
                running_ = false;
                break;
            }
            
            if (line == "/help") {
                showHelp();
                continue;
            }
            
            if (line == "/stats") {
                printStatistics();
                continue;
            }
            
            if (line.substr(0, 6) == "/nick ") {
                std::string new_name = line.substr(6);
                if (!new_name.empty()) {
                    name_ = new_name;
                    std::cout << "[INFO] Nickname changed to " << name_ << std::endl;
                }
                continue;
            }
            
            // 发送聊天消息
            sendChatMessage(line);
        }
        
        // 等待线程结束
        if (receiver_thread.joinable()) {
            receiver_thread.join();
        }
        if (heartbeat_thread.joinable()) {
            heartbeat_thread.join();
        }
        
        // 显示最终统计信息
        std::cout << "\n=== Final Statistics ===" << std::endl;
        printStatistics();
    }
    
private:
    void receiverThread() {
        while (running_) {
            std::string payload;
            int result = recvFrame(payload);
            
            if (result <= 0) {
                std::cout << "[INFO] Disconnected from server" << std::endl;
                running_ = false;
                break;
            }

            // Display received message
            std::lock_guard<std::mutex> lock(io_mutex_);
            std::cout << "\n[Message Received] " << payload << std::endl;
            
            // 解析消息并处理ACK
            ChatMessage msg = ProtocolUtils::parseMessage(payload);
            if (msg.type == MessageType::MSG) {
                sendAck(msg.seq, msg.from);
            }
        }
    }
    
    void heartbeatThread() {
        while (running_) {
            Sleep(HEARTBEAT_INTERVAL * 1000); // 15秒
            
            if (!running_) break;
            
            ChatMessage heartbeat_msg;
            heartbeat_msg.type = MessageType::HEARTBEAT;
            heartbeat_msg.seq = 0;
            heartbeat_msg.from = name_;
            heartbeat_msg.timestamp = ProtocolUtils::getTimestamp();
            
            std::string heartbeat_json = ProtocolUtils::serializeMessage(heartbeat_msg);
            if (sendFrame(heartbeat_json) != 0) {
                std::cout << "[WARN] Heartbeat send failed" << std::endl;
                lost_packets_++;
            }
        }
    }
    
    void sendChatMessage(const std::string& message) {
        ChatMessage msg;
        msg.type = MessageType::MSG;
        msg.seq = seq_++;
        msg.from = name_;
        msg.to = "ALL";
        msg.timestamp = ProtocolUtils::getTimestamp();
        msg.body = message;
        
        std::string msg_json = ProtocolUtils::serializeMessage(msg);
        if (sendFrame(msg_json) == 0) {
            message_count_++;
        } else {
            lost_packets_++;
            std::cout << "[WARN] Message send failed" << std::endl;
        }
    }
    
    void sendAck(unsigned int ack_seq, const std::string& to) {
        ChatMessage ack_msg;
        ack_msg.type = MessageType::ACK;
        ack_msg.ack_seq = ack_seq;
        ack_msg.from = name_;
        ack_msg.to = to;
        ack_msg.timestamp = ProtocolUtils::getTimestamp();
        
        std::string ack_json = ProtocolUtils::serializeMessage(ack_msg);
        if (sendFrame(ack_json) == 0) {
            ack_count_++;
        } else {
            lost_packets_++;
        }
    }
    
    void showHelp() {
        std::lock_guard<std::mutex> lock(io_mutex_);
        std::cout << "\n=== Chat Client Help ===" << std::endl;
        std::cout << "/quit - Exit chat" << std::endl;
        std::cout << "/nick <new nickname> - Change nickname" << std::endl;
        std::cout << "/stats - Show statistics" << std::endl;
        std::cout << "Enter message to chat directly (supports both Chinese and English)" << std::endl;
        std::cout << "====================" << std::endl << std::endl;
    }

    void printStatistics() {
        std::lock_guard<std::mutex> lock(io_mutex_);
        std::cout << "\n=== Client Statistics ===" << std::endl;
        std::cout << "Messages sent: " << message_count_ << std::endl;
        std::cout << "ACKs received: " << ack_count_ << std::endl;
        std::cout << "Lost packets: " << lost_packets_ << std::endl;
        if (message_count_ > 0) {
            double loss_rate = (double)lost_packets_ / message_count_ * 100;
            std::cout << "Packet loss rate: " << std::fixed << std::setprecision(2) << loss_rate << "%" << std::endl;
        }
        std::cout << "====================" << std::endl << std::endl;
    }
    
    int sendFrame(const std::string& payload) {
        uint32_t len = (uint32_t)payload.length();
        uint32_t be_len = htonl(len);
        
        // 发送长度
        int sent = send(socket_, (const char*)&be_len, 4, 0);
        if (sent != 4) return -1;
        
        // 发送数据
        int total = 0;
        while (total < (int)payload.length()) {
            int n = send(socket_, payload.c_str() + total, payload.length() - total, 0);
            if (n <= 0) return -1;
            total += n;
        }
        
        return 0;
    }
    
    int recvFrame(std::string& payload) {
        uint32_t be_len;
        int r = recv(socket_, (char*)&be_len, 4, 0);
        if (r == 0) return 0; // 连接关闭
        if (r < 0) return -1;
        
        if (r != 4) {
            // 尝试读取剩余字节
            int need = 4 - r;
            char* p = (char*)&be_len + r;
            while (need > 0) {
                int t = recv(socket_, p, need, 0);
                if (t <= 0) return -1;
                need -= t;
                p += t;
            }
        }
        
        uint32_t len = ntohl(be_len);
        if (len == 0) {
            payload.clear();
            return 1;
        }
        
        if (len > 10 * 1024 * 1024) return -1; // 安全检查
        
        payload.resize(len);
        int total = 0;
        while (total < (int)len) {
            int n = recv(socket_, &payload[total], len - total, 0);
            if (n <= 0) return -1;
            total += n;
        }
        
        return 1;
    }
};

int main(int argc, char* argv[]) {
    std::string username = "guest";
    if (argc >= 2) {
        username = argv[1];
    }
    
    ChatClient client;
    
    if (!client.connect()) {
        return 1;
    }
    
    if (!client.login(username)) {
        return 1;
    }
    
    try {
        client.run();
    } catch (const std::exception& e) {
        std::cerr << "Client exception: " << e.what() << std::endl;
    }
    
    client.disconnect();
    return 0;
}