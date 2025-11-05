// chat_protocol.cpp
// 聊天协议实现文件

#include "chat_protocol.h"
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <iostream>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/time.h>
#endif

std::string ProtocolUtils::getTimestamp() {
    std::ostringstream oss;
    
#ifdef _WIN32
    SYSTEMTIME st;
    GetLocalTime(&st);
    oss << std::setfill('0') 
        << std::setw(4) << st.wYear << "-"
        << std::setw(2) << st.wMonth << "-"
        << std::setw(2) << st.wDay << "T"
        << std::setw(2) << st.wHour << ":"
        << std::setw(2) << st.wMinute << ":"
        << std::setw(2) << st.wSecond << "."
        << std::setw(3) << st.wMilliseconds;
#else
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    struct tm* tm_info = localtime(&tv.tv_sec);
    oss << std::put_time(tm_info, "%Y-%m-%dT%H:%M:%S");
    oss << "." << std::setfill('0') << std::setw(3) << (tv.tv_usec / 1000);
#endif
    
    return oss.str();
}

std::string ProtocolUtils::serializeMessage(const ChatMessage& msg) {
    std::ostringstream oss;
    oss << "{";
    
    // 消息类型
    oss << "\"type\":\"";
    switch (msg.type) {
        case MessageType::LOGIN: oss << "LOGIN"; break;
        case MessageType::MSG: oss << "MSG"; break;
        case MessageType::ACK: oss << "ACK"; break;
        case MessageType::HEARTBEAT: oss << "HEARTBEAT"; break;
        case MessageType::LOGOUT: oss << "LOGOUT"; break;
        case MessageType::USERLIST: oss << "USERLIST"; break;
        case MessageType::ERR: oss << "ERROR"; break;
    }
    oss << "\"";
    
    // 序列号
    if (msg.seq > 0) {
        oss << ",\"seq\":" << msg.seq;
    }
    
    // 发送者
    if (!msg.from.empty()) {
        oss << ",\"from\":\"" << escapeJson(msg.from) << "\"";
    }
    
    // 接收者
    if (!msg.to.empty()) {
        oss << ",\"to\":\"" << escapeJson(msg.to) << "\"";
    }
    
    // 时间戳
    if (!msg.timestamp.empty()) {
        oss << ",\"timestamp\":\"" << msg.timestamp << "\"";
    }
    
    // 消息体
    if (!msg.body.empty()) {
        oss << ",\"body\":\"" << escapeJson(msg.body) << "\"";
    }
    
    // ACK序列号
    if (msg.ack_seq > 0) {
        oss << ",\"ack_seq\":" << msg.ack_seq;
    }
    
    oss << "}";
    return oss.str();
}

ChatMessage ProtocolUtils::parseMessage(const std::string& json) {
    ChatMessage msg;
    
    // 简单的JSON解析（实际项目中应使用JSON库）
    size_t pos;
    
    // 解析消息类型
    pos = json.find("\"type\":\"");
    if (pos != std::string::npos) {
        pos += 8;
        size_t end = json.find("\"", pos);
        if (end != std::string::npos) {
            std::string type = json.substr(pos, end - pos);
            if (type == "LOGIN") msg.type = MessageType::LOGIN;
            else if (type == "MSG") msg.type = MessageType::MSG;
            else if (type == "ACK") msg.type = MessageType::ACK;
            else if (type == "HEARTBEAT") msg.type = MessageType::HEARTBEAT;
            else if (type == "LOGOUT") msg.type = MessageType::LOGOUT;
            else if (type == "USERLIST") msg.type = MessageType::USERLIST;
            else if (type == "ERROR") msg.type = MessageType::ERR;
        }
    }
    
    // 解析序列号
    pos = json.find("\"seq\":");
    if (pos != std::string::npos) {
        pos += 6;
        size_t end = json.find_first_of(",}", pos);
        if (end != std::string::npos) {
            msg.seq = std::stoul(json.substr(pos, end - pos));
        }
    }
    
    // 解析发送者
    pos = json.find("\"from\":\"");
    if (pos != std::string::npos) {
        pos += 8;
        size_t end = json.find("\"", pos);
        if (end != std::string::npos) {
            msg.from = unescapeJson(json.substr(pos, end - pos));
        }
    }
    
    // 解析接收者
    pos = json.find("\"to\":\"");
    if (pos != std::string::npos) {
        pos += 6;
        size_t end = json.find("\"", pos);
        if (end != std::string::npos) {
            msg.to = unescapeJson(json.substr(pos, end - pos));
        }
    }
    
    // 解析时间戳
    pos = json.find("\"timestamp\":\"");
    if (pos != std::string::npos) {
        pos += 13;
        size_t end = json.find("\"", pos);
        if (end != std::string::npos) {
            msg.timestamp = json.substr(pos, end - pos);
        }
    }
    
    // 解析消息体
    pos = json.find("\"body\":\"");
    if (pos != std::string::npos) {
        pos += 8;
        size_t end = json.find("\"", pos);
        if (end != std::string::npos) {
            msg.body = unescapeJson(json.substr(pos, end - pos));
        }
    }
    
    // 解析ACK序列号
    pos = json.find("\"ack_seq\":");
    if (pos != std::string::npos) {
        pos += 10;
        size_t end = json.find_first_of(",}", pos);
        if (end != std::string::npos) {
            msg.ack_seq = std::stoul(json.substr(pos, end - pos));
        }
    }
    
    return msg;
}

std::string ProtocolUtils::escapeJson(const std::string& str) {
    std::string result;
    result.reserve(str.length() * 2);
    
    for (char c : str) {
        switch (c) {
            case '"': result += "\\\""; break;
            case '\\': result += "\\\\"; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            default: result += c; break;
        }
    }
    
    return result;
}

std::string ProtocolUtils::unescapeJson(const std::string& str) {
    std::string result;
    result.reserve(str.length());
    
    for (size_t i = 0; i < str.length(); ++i) {
        if (str[i] == '\\' && i + 1 < str.length()) {
            switch (str[i + 1]) {
                case '"': result += '"'; ++i; break;
                case '\\': result += '\\'; ++i; break;
                case 'n': result += '\n'; ++i; break;
                case 'r': result += '\r'; ++i; break;
                case 't': result += '\t'; ++i; break;
                default: result += str[i]; break;
            }
        } else {
            result += str[i];
        }
    }
    
    return result;
}
