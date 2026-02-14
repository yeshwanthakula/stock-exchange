// ipc_server.hpp
// Unix Domain Socket IPC Server (C++17 compatible)

#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <utility>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// System headers
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <fmt/format.h>
#include<span>

// Forward declaration
namespace protocol {
    enum class MessageType : uint8_t;
}

namespace ipc {

// =============================================================================
// Constants
// =============================================================================

constexpr std::size_t READ_BUFFER_SIZE = 4096;
constexpr int BACKLOG = 5;

// =============================================================================
// Error Handling
// =============================================================================

enum class IPCError {
    SocketCreate,
    SocketBind,
    SocketListen,
    SocketAccept,
    ReadError,
    WriteError,
    ConnectionClosed,
    InvalidMessage,
    NoClient
};

[[nodiscard]] inline std::string_view errorToString(IPCError error) noexcept {
    switch (error) {
        case IPCError::SocketCreate:    return "Failed to create socket";
        case IPCError::SocketBind:      return "Failed to bind socket";
        case IPCError::SocketListen:    return "Failed to listen";
        case IPCError::SocketAccept:    return "Failed to accept connection";
        case IPCError::ReadError:       return "Read error";
        case IPCError::WriteError:      return "Write error";
        case IPCError::ConnectionClosed: return "Connection closed";
        case IPCError::InvalidMessage:  return "Invalid message";
        case IPCError::NoClient:        return "No client connected";
    }
    return "Unknown error";
}

// =============================================================================
// RAII File Descriptor Wrapper
// =============================================================================

class FileDescriptor {
public:
    FileDescriptor() = default;
    explicit FileDescriptor(int fd) : fd_{fd} {}
    
    ~FileDescriptor() { close(); }
    
    // Non-copyable
    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;
    
    // Movable
    FileDescriptor(FileDescriptor&& other) noexcept 
        : fd_{std::exchange(other.fd_, -1)} {}
    
    FileDescriptor& operator=(FileDescriptor&& other) noexcept {
        if (this != &other) {
            close();
            fd_ = std::exchange(other.fd_, -1);
        }
        return *this;
    }
    
    [[nodiscard]] int get() const noexcept { return fd_; }
    [[nodiscard]] bool isValid() const noexcept { return fd_ >= 0; }
    
    void reset(int new_fd = -1) noexcept {
        close();
        fd_ = new_fd;
    }
    
private:
    void close() noexcept {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }
    
    int fd_ = -1;
};

// =============================================================================
// IPCServer Class
// =============================================================================

class IPCServer;

// Handler type: server, client_fd, message_type, payload_ptr, payload_len
using MessageHandler = std::function<void(
    IPCServer& server,
    int client_fd,
    protocol::MessageType type,
    std::span<const uint8_t> payload,
    std::size_t len
)>;

class IPCServer {
public:
    explicit IPCServer(std::string_view socket_path)
        : socket_path_{socket_path} {}
    
    ~IPCServer() { stop(); }
    
    // Non-copyable, movable
    IPCServer(const IPCServer&) = delete;
    IPCServer& operator=(const IPCServer&) = delete;
    IPCServer(IPCServer&&) = default;
    IPCServer& operator=(IPCServer&&) = default;
    
    void setHandler(MessageHandler handler) {
        handler_ = std::move(handler);
    }
    
    // Returns true on success, false on failure
    // Sets last_error_ on failure
    [[nodiscard]] bool start() {
        // Remove existing socket file
        ::unlink(socket_path_.c_str());
        
        // Create socket
        int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) {
            last_error_ = IPCError::SocketCreate;
            return false;
        }
        server_fd_.reset(fd);
        
        // Bind
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::strncpy(addr.sun_path, socket_path_.c_str(), sizeof(addr.sun_path) - 1);
        
        if (::bind(server_fd_.get(), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
            last_error_ = IPCError::SocketBind;
            return false;
        }
        
        // Listen
        if (::listen(server_fd_.get(), BACKLOG) < 0) {
            last_error_ = IPCError::SocketListen;
            return false;
        }
        
        std::cout << fmt::format("[IPC] Listening on {}\n", socket_path_);
        running_ = true;
        return true;
    }
    
    void run() {
        while (running_) {
            // Accept connection if needed
            if (!client_fd_.isValid()) {
                std::cout << "[IPC] Waiting for connection...\n";
                
                int fd = ::accept(server_fd_.get(), nullptr, nullptr);
                if (fd < 0) {
                    if (errno == EINTR) continue;
                    std::cerr << fmt::format("[IPC] Accept failed: {}\n", strerror(errno));
                    continue;
                }
                
                client_fd_.reset(fd);
                std::cout << fmt::format("[IPC] Client connected (fd={})\n", fd);
            }
            
            // Process messages
            if (!processMessages()) {
                std::cout << "[IPC] Client disconnected\n";
                client_fd_.reset();
            }
        }
    }
    
    void stop() {
        running_ = false;
        client_fd_.reset();
        server_fd_.reset();
        ::unlink(socket_path_.c_str());
    }
    
    // Send raw data - returns true on success
    [[nodiscard]] bool send(const std::vector<uint8_t>& data) {
        if (!client_fd_.isValid()) {
            last_error_ = IPCError::NoClient;
            return false;
        }
        
        std::size_t total_sent = 0;
        while (total_sent < data.size()) {
            ssize_t sent = ::write(
                client_fd_.get(),
                data.data() + total_sent,
                data.size() - total_sent
            );
            
            if (sent < 0) {
                if (errno == EINTR) continue;
                last_error_ = IPCError::WriteError;
                return false;
            }
            
            total_sent += static_cast<std::size_t>(sent);
        }
        
        return true;
    }
    
    [[nodiscard]] IPCError lastError() const noexcept { return last_error_; }

private:
    // Read exactly n bytes into buffer
    [[nodiscard]] bool readExact(uint8_t* buffer, std::size_t size) {
        std::size_t total_read = 0;
        
        while (total_read < size) {
            ssize_t bytes = ::read(
                client_fd_.get(),
                buffer + total_read,
                size - total_read
            );
            
            if (bytes < 0) {
                if (errno == EINTR) continue;
                last_error_ = IPCError::ReadError;
                return false;
            }
            
            if (bytes == 0) {
                last_error_ = IPCError::ConnectionClosed;
                return false;
            }
            
            total_read += static_cast<std::size_t>(bytes);
        }
        
        return true;
    }
    
    // Process one incoming message
    [[nodiscard]] bool processMessages() {
        // Read 4-byte length header
        std::array<uint8_t, 4> header{};
        if (!readExact(header.data(), header.size())) {
            return false;
        }
        
        // Parse length (big-endian)
        uint32_t length = (static_cast<uint32_t>(header[0]) << 24) |
                          (static_cast<uint32_t>(header[1]) << 16) |
                          (static_cast<uint32_t>(header[2]) << 8)  |
                          (static_cast<uint32_t>(header[3]));
        
        if (length == 0 || length > READ_BUFFER_SIZE) {
            last_error_ = IPCError::InvalidMessage;
            return false;
        }
        
        // Read payload
        std::vector<uint8_t> payload(length);
        if (!readExact(payload.data(), payload.size())) {
            return false;
        }
        
        // Extract message type (first byte)
        auto type = static_cast<protocol::MessageType>(payload[0]);
        
        // Payload data starts after type byte
        const uint8_t* data_ptr = payload.data() + 1;
        std::size_t data_len = payload.size() - 1;
        
        std::cout << fmt::format("[IPC] Received type=0x{:02X} len={}\n",
                                static_cast<int>(payload[0]), data_len);
        
        // Call handler
        if (handler_) {
            handler_(*this, client_fd_.get(), type, std::span<const uint8_t>(data_ptr, data_len), data_len);
        }
        
        return true;
    }
    
    std::string socket_path_;
    FileDescriptor server_fd_;
    FileDescriptor client_fd_;
    bool running_ = false;
    MessageHandler handler_;
    IPCError last_error_ = IPCError::SocketCreate;
};

}  // namespace ipc