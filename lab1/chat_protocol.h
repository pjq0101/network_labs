// chat_protocol.h
// 聊天协议定义头文件

#ifndef CHAT_PROTOCOL_H
#define CHAT_PROTOCOL_H
#include <iostream>
#include <winsock2.h>
#include <string>
#include <vector>
#include <map>
#include <ctime>

// 协议常量定义
const int SERVER_PORT = 5555;
const int MAX_CLIENTS = 64;
const int BUF_SIZE = 8192;
const int ACK_TIMEOUT_SEC = 5;
const int HEARTBEAT_INTERVAL = 15;
const int MAX_MESSAGE_LEN = 4096;

// 消息类型枚举
enum class MessageType {
    LOGIN,
    MSG,
    ACK,
    HEARTBEAT,
    LOGOUT,
    USERLIST,
    ERR
};

// 消息结构体
struct ChatMessage {
    MessageType type;
    unsigned int seq;
    std::string from;
    std::string to;
    std::string timestamp;
    std::string body;
    unsigned int ack_seq;  // 用于ACK消息
    
    ChatMessage() : type(MessageType::MSG), seq(0), ack_seq(0) {}
};

// 待确认消息结构
struct PendingAck {
    unsigned int seq;
    std::string from;
    std::string to;
    time_t send_time;
    int ack_count;
    int total_targets;
    
    PendingAck() : seq(0), send_time(0), ack_count(0), total_targets(0) {}
};

// 客户端信息结构
struct ClientInfo {
    SOCKET sock;
    std::string name;
    bool alive;
    unsigned int last_seq_recv;
    time_t last_heartbeat;
    int id;
    int message_count;
    int ack_count;
    int lost_packets;
    
    ClientInfo() : sock(INVALID_SOCKET), alive(false), last_seq_recv(0), 
                   last_heartbeat(0), id(0), message_count(0), 
                   ack_count(0), lost_packets(0) {}
};

// 协议工具类
class ProtocolUtils {
public:
    // 获取ISO8601时间戳
    static std::string getTimestamp();
    
    // 消息序列化
    static std::string serializeMessage(const ChatMessage& msg);
    
    // 消息反序列化
    static ChatMessage parseMessage(const std::string& json);
    
    // JSON转义
    static std::string escapeJson(const std::string& str);
    
    // JSON反转义
    static std::string unescapeJson(const std::string& str);
};

#endif // CHAT_PROTOCOL_H
