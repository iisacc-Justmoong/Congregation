#pragma once

#include <deque>
#include <string>
#include <string_view>
#include <utility>

namespace congregation::ui {
// Holds individual error occurrences until the user dismisses each presentation.
class ErrorNotificationQueue final {
public:
    // Ignore empty messages; preserve the order and identity of all other occurrences.
    void push(std::string message) {
        if (!message.empty()) messages_.push_back(std::move(message));
    }
    // Return whether there is an error waiting to be shown.
    [[nodiscard]] bool empty() const noexcept { return messages_.empty(); }
    // Expose the first pending error without changing the originating operation.
    [[nodiscard]] std::string_view current() const noexcept {
        return messages_.empty() ? std::string_view{} : std::string_view{messages_.front()};
    }
    // Remove only the current presentation, leaving any later errors in order.
    void dismiss() noexcept { if (!messages_.empty()) messages_.pop_front(); }
private:
    std::deque<std::string> messages_;
};
}
