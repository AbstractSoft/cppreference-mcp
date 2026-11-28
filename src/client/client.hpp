#ifndef CPPREFERENCE_CLIENT_HPP
#define CPPREFERENCE_CLIENT_HPP

#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include <httplib.h>

namespace cppreference::client {

// A tool call may spend this many per-request timeouts on HTTP attempts,
// retries and backoff together. The retry loops stop as soon as another
// attempt would not fit, so a backed-off request cannot outlive the wait its
// caller committed to.
inline constexpr int request_budget_timeouts = 5;

// The caller waits one timeout longer than the client's own budget: the
// client then reports its own failure, and the caller's timeout stays the
// last resort for a request that wedged inside cpp-httplib.
inline constexpr int caller_wait_timeouts = request_budget_timeouts + 1;

// True when waiting out `backoff` and then running one more full request still
// ends before `deadline`. Split out from RetryBudget so it can be tested
// against fixed time points.
[[nodiscard]] bool fits_before_deadline(
    std::chrono::steady_clock::time_point now,
    std::chrono::steady_clock::time_point deadline,
    std::chrono::milliseconds request_timeout,
    std::chrono::milliseconds backoff);

// Wall-clock budget for a single Client call, started when the call starts.
class RetryBudget {
public:
    // request_timeout * request_budget_timeouts.
    explicit RetryBudget(std::chrono::seconds request_timeout);

    // Same budget with an explicit window. Production calls use the ctor above;
    // tests pass a window short enough to exercise the deadline arithmetic
    // without waiting out five real timeouts.
    RetryBudget(std::chrono::seconds request_timeout, std::chrono::milliseconds total);

    // False once a backoff of `backoff` plus one more attempt would cross the
    // deadline. The callers return their failure on false instead of sleeping.
    [[nodiscard]] bool has_room_for(std::chrono::milliseconds backoff) const;

private:
    std::chrono::milliseconds request_timeout_;
    std::chrono::steady_clock::time_point deadline_;
};

class Client {
public:
    // max_retries: number of extra attempts after the first request
    Client(std::string base_url, std::chrono::seconds timeout, std::size_t max_retries,
           std::size_t retry_delay_ms);
    ~Client() = default;
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;
    Client(Client&&) = delete;
    Client& operator=(Client&&) = delete;

    // Returns the first matching cppreference page title (e.g., "cpp/algorithm/find")
    // Returns {title, retries} where retries is the number of retry attempts made
    std::pair<std::optional<std::string>, std::size_t> search(std::string_view query);
    // Returns raw MediaWiki wikitext for a given page title
    std::optional<std::string> get_page_content(std::string_view title);
    // Returns rendered HTML for a given page title
    std::optional<std::string> get_page_html(std::string_view title);

private:
    std::string base_url_;
    std::chrono::seconds timeout_;
    std::size_t max_retries_;
    std::chrono::milliseconds retry_delay_;
    std::unique_ptr<httplib::Client> http_;
    std::mutex http_mutex_;
};

} // namespace cppreference::client

#endif // CPPREFERENCE_CLIENT_HPP
