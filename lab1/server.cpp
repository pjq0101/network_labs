// server.cpp
// 多线程聊天服务器 - C++版本
// 编译: g++ -o server.exe server.cpp chat_protocol.cpp -lws2_32
// 或: cl /EHsc /Fe:server.exe server.cpp chat_protocol.cpp ws2_32.lib

#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <windows.h>
#include <iostream>
#include <string>
#include <vector>
#include <map>
#include <thread>
#include <mutex>
#include <atomic>
#include <memory>
#include <algorithm>
#include <ctime>
#include <iomanip>

#include "chat_protocol.h"

#pragma comment(lib, "Ws2_32.lib")

// 统一按 UTF-8 处理：把 UTF-8 字节转换为宽字符串
static std::wstring toWideFromUtf8(const std::string& s) {
    if (s.empty()) return L"";
    int wlen = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (wlen <= 0) return L"";
    std::wstring w;
    w.resize(wlen);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], wlen);
    return w;
}
// 为兼容旧调用，提供 toWideFromLocal：把本地字符串也视为 UTF-8（最稳的统一策略）
// 如果你的源码文件为 ANSI/GBK，可以改用 CP_ACP 实现；当前假定源码为 UTF-8。
static std::wstring toWideFromLocal(const std::string& s) {
    return toWideFromUtf8(s);
}

static void writeConsoleWide(const std::wstring& w) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == INVALID_HANDLE_VALUE || hOut == NULL) {
        std::wcout << w;
        return;
    }
    DWORD written = 0;
    WriteConsoleW(hOut, w.c_str(), (DWORD)w.length(), &written, nullptr);
}
// 所有字符串均当作 UTF-8 处理并用宽输出
static void printUtf8(const std::string& s) {
    writeConsoleWide(toWideFromUtf8(s));
}
// 兼容原有调用名：把“本地/混合”都视为 UTF-8（如果源码为 UTF-8，这样最稳）
static void printLocal(const std::string& s) {
    printUtf8(s);
}
static void printMixedLocalUtf8(const std::string& prefix_utf8, const std::string& utf8_mid,
    const std::string& infix_utf8 = "", const std::string& utf8_tail = "") {
    std::string combined = prefix_utf8 + utf8_mid + infix_utf8 + utf8_tail;
    printUtf8(combined);
}

class ChatServer {
private:
    std::vector<ClientInfo> clients_;
    std::vector<PendingAck> pending_acks_;
    std::mutex clients_mutex_;
    std::mutex acks_mutex_;
    
    int next_client_id_;
    std::atomic<int> total_messages_;
    std::atomic<int> total_acks_;
    std::atomic<int> total_lost_;
    
    SOCKET listen_socket_;
    bool running_;
    
public:
    ChatServer() : next_client_id_(1), total_messages_(0), 
                   total_acks_(0), total_lost_(0), 
                   listen_socket_(INVALID_SOCKET), running_(false) {
        clients_.resize(MAX_CLIENTS);
    }
    
    ~ChatServer() {
        stop();
    }
    
    bool start() {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            std::cerr << "WSAStartup failed" << std::endl;
            return false;
        }
        
        // 设置控制台为UTF-8输出（尽管我们主要使用 WriteConsoleW）
        SetConsoleOutputCP(65001);
        SetConsoleCP(65001);
        
        // 创建监听Socket
        listen_socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listen_socket_ == INVALID_SOCKET) {
            std::cerr << "Socket creation failed" << std::endl;
            WSACleanup();
            return false;
        }
        
        // 绑定地址
        sockaddr_in server_addr;
        server_addr.sin_family = AF_INET;
        server_addr.sin_addr.s_addr = INADDR_ANY;
        server_addr.sin_port = htons(SERVER_PORT);
        
        if (bind(listen_socket_, (sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
            std::cerr << "Bind failed" << std::endl;
            closesocket(listen_socket_);
            WSACleanup();
            return false;
        }
        
        if (listen(listen_socket_, SOMAXCONN) == SOCKET_ERROR) {
            std::cerr << "Listen failed" << std::endl;
            closesocket(listen_socket_);
            WSACleanup();
            return false;
        }
        
        running_ = true;
        
        printLocal("[INFO] Chat server started, listening on port " + std::to_string(SERVER_PORT) + "\n");
        printLocal("[INFO] Supports both Chinese and English chat, packet loss detection enabled\n");
        printLocal("[INFO] Press Ctrl+C to exit the server\n\n");
        
        // 启动统计线程
        std::thread stats_thread(&ChatServer::statsThread, this);
        stats_thread.detach();
        
        return true;
    }
    
    void run() {
        while (running_) {
            sockaddr_in client_addr;
            int addr_len = sizeof(client_addr);
            
            SOCKET client_socket = accept(listen_socket_, (sockaddr*)&client_addr, &addr_len);
            if (client_socket == INVALID_SOCKET) {
                if (running_) {
                    std::cerr << "Accept failed" << std::endl;
                }
                continue;
            }
            
            // 查找空闲客户端槽位
            std::lock_guard<std::mutex> lock(clients_mutex_);
            int slot = findFreeSlot();
            if (slot >= 0) {
                clients_[slot].sock = client_socket;
                clients_[slot].alive = false;
                clients_[slot].last_seq_recv = 0;
                clients_[slot].last_heartbeat = time(nullptr);
                clients_[slot].id = next_client_id_++;
                clients_[slot].message_count = 0;
                clients_[slot].ack_count = 0;
                clients_[slot].lost_packets = 0;
                
                // 创建客户端处理线程
                std::thread client_thread(&ChatServer::clientThread, this, slot);
                client_thread.detach();
            } else {
                printLocal("[WARN] Server is full, connection rejected\n");
                ChatMessage error_msg;
                error_msg.type = MessageType::ERR;
                error_msg.body = "server full";
                std::string error_json = ProtocolUtils::serializeMessage(error_msg);
                sendFrame(client_socket, error_json);
                closesocket(client_socket);
            }
        }
    }
    
    void stop() {
        running_ = false;
        if (listen_socket_ != INVALID_SOCKET) {
            closesocket(listen_socket_);
            listen_socket_ = INVALID_SOCKET;
        }
        WSACleanup();
    }
    
private:
    int findFreeSlot() {
        for (int i = 0; i < MAX_CLIENTS; ++i) {
            if (clients_[i].sock == INVALID_SOCKET) {
                return i;
            }
        }
        return -1;
    }
    
    void clientThread(int slot) {
        ClientInfo& client = clients_[slot];
        SOCKET sock = client.sock;
        
        printLocal("[INFO] Client thread " + std::to_string(client.id) + " started\n");

        while (running_) {
            std::string payload;
            int result = recvFrame(sock, payload);

            if (result <= 0) {
                printLocal("[INFO] Client " + std::to_string(client.id) + " disconnected\n");
                break;
            }

            // Parse message
            ChatMessage msg = ProtocolUtils::parseMessage(payload);
            handleMessage(slot, msg);
        }

        // Clean up client
        printLocal("[INFO] Cleaning up client " + std::to_string(client.id) + "\n");
        removeClient(slot);
    }
    
    void handleMessage(int client_slot, const ChatMessage& msg) {
        ClientInfo& client = clients_[client_slot];
        
        switch (msg.type) {
            case MessageType::LOGIN:
                handleLogin(client_slot, msg);
                break;
                
            case MessageType::MSG:
                handleChatMessage(client_slot, msg);
                break;
                
            case MessageType::ACK:
                handleAck(client_slot, msg);
                break;
                
            case MessageType::HEARTBEAT:
                handleHeartbeat(client_slot, msg);
                break;
                
            case MessageType::LOGOUT:
                printMixedLocalUtf8("[INFO] Client ", toWideFromUtf8(msg.from).empty() ? ("") : msg.from, " logged out\n");
                client.alive = false;
                break;

            default:
                printLocal("[INFO] Unknown message type\n");
                break;
        }
    }
    
    void handleLogin(int client_slot, const ChatMessage& msg) {
        ClientInfo& client = clients_[client_slot];
        client.name = msg.from;
        client.alive = true;
        client.last_heartbeat = time(nullptr);
        
        // 显示登录（msg.from 可能为 UTF-8 网络数据）
        printMixedLocalUtf8("[INFO] Client ", msg.from, " logged in as ", "");

        // Send user list message
        ChatMessage list_msg;
        list_msg.type = MessageType::USERLIST;
        list_msg.timestamp = ProtocolUtils::getTimestamp();
        list_msg.body = "User " + client.name + " joined";
        std::string list_json = ProtocolUtils::serializeMessage(list_msg);
        sendFrame(client.sock, list_json);

        // Broadcast join notification
        ChatMessage notify_msg;
        notify_msg.type = MessageType::MSG;
        notify_msg.seq = 0;
        notify_msg.from = "SERVER";
        notify_msg.to = "ALL";
        notify_msg.timestamp = ProtocolUtils::getTimestamp();
        notify_msg.body = client.name + " joined the chat room";
        std::string notify_json = ProtocolUtils::serializeMessage(notify_msg);
        broadcastMessage(notify_json, client.id);
    }
    
    void handleChatMessage(int client_slot, const ChatMessage& msg) {
        ClientInfo& client = clients_[client_slot];
        
        // msg.from / msg.body 假定为 UTF-8（来自客户端），用混合输出显示
        std::wstring w = toWideFromLocal("[Message Received] From=") + toWideFromUtf8(msg.from)
            + toWideFromLocal(" Sequence=") + toWideFromLocal(std::to_string(msg.seq))
            + toWideFromLocal(" Content=") + toWideFromUtf8(msg.body) + L"\n";
        writeConsoleWide(w);
        
        // 发送ACK给原发送者（用 server -> client 套接字）
        ChatMessage ack_msg;
        ack_msg.type = MessageType::ACK;
        ack_msg.ack_seq = msg.seq;
        ack_msg.from = "SERVER";
        ack_msg.to = msg.from;
        ack_msg.timestamp = ProtocolUtils::getTimestamp();
        std::string ack_json = ProtocolUtils::serializeMessage(ack_msg);
        sendFrame(client.sock, ack_json);
        
        // 转发给其他客户端
        ChatMessage forward_msg = msg;
        forward_msg.to = "ALL";
        forward_msg.timestamp = ProtocolUtils::getTimestamp();
        std::string forward_json = ProtocolUtils::serializeMessage(forward_msg);
        
        int target_count = broadcastMessage(forward_json, client.id);
        if (target_count > 0) {
            addPendingAck(msg.seq, msg.from, "ALL", target_count);
            total_messages_++;
            client.message_count++;
        }
    }
    
    void handleAck(int client_slot, const ChatMessage& msg) {
        ClientInfo& client = clients_[client_slot];
        
        std::lock_guard<std::mutex> lock(acks_mutex_);
        for (auto& ack : pending_acks_) {
            if (ack.seq == msg.ack_seq) {
                ack.ack_count++;
                total_acks_++;
                break;
            }
        }
        client.ack_count++;
        
        // mixed output: msg.from 视为 UTF-8
        printMixedLocalUtf8("[ACK] Client ", msg.from, " acknowledged message sequence ", std::to_string(msg.ack_seq));
        printLocal("\n");
    }
    
    void handleHeartbeat(int client_slot, const ChatMessage& msg) {
        ClientInfo& client = clients_[client_slot];
        client.last_heartbeat = time(nullptr);
        
        // 回复ACK
        ChatMessage ack_msg;
        ack_msg.type = MessageType::ACK;
        ack_msg.ack_seq = 0;
        ack_msg.from = "SERVER";
        ack_msg.to = client.name;
        ack_msg.timestamp = ProtocolUtils::getTimestamp();
        std::string ack_json = ProtocolUtils::serializeMessage(ack_msg);
        sendFrame(client.sock, ack_json);
    }
    
    int broadcastMessage(const std::string& json, int except_id) {
        int target_count = 0;
        std::lock_guard<std::mutex> lock(clients_mutex_);
        
        for (auto& client : clients_) {
            if (client.sock != INVALID_SOCKET && client.alive && client.id != except_id) {
                if (sendFrame(client.sock, json) == 0) {
                    target_count++;
                } else {
                    printLocal("[WARN] Failed to send message to client " + std::to_string(client.id) + "\n");
                    client.lost_packets++;
                }
            }
        }
        
        return target_count;
    }
    
    void addPendingAck(unsigned int seq, const std::string& from, const std::string& to, int target_count) {
        std::lock_guard<std::mutex> lock(acks_mutex_);
        if (pending_acks_.size() < 1000) {
            PendingAck ack;
            ack.seq = seq;
            ack.from = from;
            ack.to = to;
            ack.send_time = time(nullptr);
            ack.ack_count = 0;
            ack.total_targets = target_count;
            pending_acks_.push_back(ack);
        }
    }
    
    void checkTimeoutMessages() {
        time_t now = time(nullptr);
        std::lock_guard<std::mutex> lock(acks_mutex_);
        
        auto it = pending_acks_.begin();
        while (it != pending_acks_.end()) {
            if (now - it->send_time > ACK_TIMEOUT_SEC) {
                if (it->ack_count < it->total_targets) {
                    total_lost_++;
                    printLocal("[WARN] Message sequence " + std::to_string(it->seq) + " timeout, packet lost\n");
                }
                it = pending_acks_.erase(it);
            } else {
                ++it;
            }
        }
    }
    
    void printStatistics() {
        // 使用本地编码输出统计信息（避免乱码）
        printLocal("\n=== Server Statistics ===\n");
        printLocal("Total messages: " + std::to_string(total_messages_) + "\n");
        printLocal("Total ACKs: " + std::to_string(total_acks_) + "\n");
        printLocal("Lost packets: " + std::to_string(total_lost_) + "\n");
        if (total_messages_ > 0) {
            double loss_rate = (double)total_lost_ / total_messages_ * 100;
            printLocal("Packet loss rate: " + std::to_string((int)loss_rate) + "% (approximate)\n");
        }
        printLocal("====================\n\n");
    }
    
    void statsThread() {
        while (running_) {
            Sleep(30000); // 每30秒检查一次
            checkTimeoutMessages();
            printStatistics();
        }
    }
    
    void removeClient(int slot) {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        if (clients_[slot].sock != INVALID_SOCKET) {
            closesocket(clients_[slot].sock);
            clients_[slot].sock = INVALID_SOCKET;
            clients_[slot].alive = false;
        }
        printLocal("[INFO] Client slot " + std::to_string(slot) + " has been removed\n");
    }
    
    int sendFrame(SOCKET sock, const std::string& payload) {
        uint32_t len = (uint32_t)payload.length();
        uint32_t be_len = htonl(len);
        
        // 发送长度
        int sent = send(sock, (const char*)&be_len, 4, 0);
        if (sent != 4) return -1;
        
        // 发送数据
        int total = 0;
        while (total < (int)payload.length()) {
            int n = send(sock, payload.c_str() + total, payload.length() - total, 0);
            if (n <= 0) return -1;
            total += n;
        }
        
        return 0;
    }
    
    int recvFrame(SOCKET sock, std::string& payload) {
        uint32_t be_len;
        int r = recv(sock, (char*)&be_len, 4, 0);
        if (r == 0) return 0; // 连接关闭
        if (r < 0) return -1;
        
        if (r != 4) {
            // 尝试读取剩余字节
            int need = 4 - r;
            char* p = (char*)&be_len + r;
            while (need > 0) {
                int t = recv(sock, p, need, 0);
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
            int n = recv(sock, &payload[total], len - total, 0);
            if (n <= 0) return -1;
            total += n;
        }
        
        return 1;
    }
};

int main() {
    ChatServer server;
    
    if (!server.start()) {
        return 1;
    }
    
    // 设置Ctrl+C处理（这里输出用本地编码）
    SetConsoleCtrlHandler([](DWORD ctrlType) -> BOOL {
        if (ctrlType == CTRL_C_EVENT) {
            printLocal("\nShutting down server...\n");
            return TRUE;
        }
        return FALSE;
        }, TRUE);

    try {
        server.run();
    }
    catch (const std::exception& e) {
        std::cerr << "Server exception: " << e.what() << std::endl;
    }
    
    server.stop();
    return 0;
}