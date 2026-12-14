// Thread-safe line queues and std::streambuf adapters used to run a UCI engine
// in-process: the engine reads from InputBuffer and writes to OutputBuffer.
#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <streambuf>
#include <string>

namespace chessassist {

class LineQueue {
public:
    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        lines_.clear();
        closed_ = false;
    }

    void push(std::string line) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (closed_) return;
            lines_.push_back(std::move(line));
        }
        cv_.notify_all();
    }

    void close() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            closed_ = true;
        }
        cv_.notify_all();
    }

    // Blocks until a line arrives. Returns false once closed and drained.
    bool popBlocking(std::string& line) {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [&] { return !lines_.empty() || closed_; });
        if (lines_.empty()) return false;
        line = std::move(lines_.front());
        lines_.pop_front();
        return true;
    }

    // 1 = got a line, 0 = timed out, -1 = closed and drained.
    int popWait(std::string& line, int timeoutMs) {
        std::unique_lock<std::mutex> lock(mutex_);
        bool ready = cv_.wait_for(lock, std::chrono::milliseconds(timeoutMs < 0 ? 0 : timeoutMs),
                                  [&] { return !lines_.empty() || closed_; });
        if (!lines_.empty()) {
            line = std::move(lines_.front());
            lines_.pop_front();
            return 1;
        }
        return (ready && closed_) ? -1 : 0;
    }

    bool hasLine() {
        std::lock_guard<std::mutex> lock(mutex_);
        return !lines_.empty();
    }

private:
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::string> lines_;
    bool closed_ = false;
};

// Reads lines from a LineQueue; each line is delivered with a trailing newline.
class InputBuffer : public std::streambuf {
public:
    explicit InputBuffer(LineQueue& queue) : queue_(queue) {}

    void reset() {
        current_.clear();
        setg(nullptr, nullptr, nullptr);
    }

protected:
    int_type underflow() override {
        if (gptr() != nullptr && gptr() < egptr()) return traits_type::to_int_type(*gptr());
        std::string line;
        if (!queue_.popBlocking(line)) return traits_type::eof();
        current_ = std::move(line);
        current_ += '\n';
        char* begin = &current_[0];
        setg(begin, begin, begin + current_.size());
        return traits_type::to_int_type(*gptr());
    }

private:
    LineQueue& queue_;
    std::string current_;
};

// Collects characters and pushes each completed line to a LineQueue.
class OutputBuffer : public std::streambuf {
public:
    OutputBuffer(LineQueue& queue, std::string prefix) : queue_(queue), prefix_(std::move(prefix)) {}

    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_.clear();
    }

protected:
    int_type overflow(int_type ch) override {
        if (traits_type::eq_int_type(ch, traits_type::eof())) return traits_type::not_eof(ch);
        char c = traits_type::to_char_type(ch);
        xsputn(&c, 1);
        return ch;
    }

    std::streamsize xsputn(const char* s, std::streamsize n) override {
        std::lock_guard<std::mutex> lock(mutex_);
        for (std::streamsize i = 0; i < n; ++i) {
            if (s[i] == '\n') {
                queue_.push(prefix_ + pending_);
                pending_.clear();
            } else if (s[i] != '\r') {
                pending_ += s[i];
            }
        }
        return n;
    }

private:
    LineQueue& queue_;
    std::string prefix_;
    std::string pending_;
    std::mutex mutex_;
};

}  // namespace chessassist
