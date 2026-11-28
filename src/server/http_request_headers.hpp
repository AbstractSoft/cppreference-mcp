#ifndef CPPREFERENCE_HTTP_REQUEST_HEADERS_HPP
#define CPPREFERENCE_HTTP_REQUEST_HEADERS_HPP

#include <cstdint>
#include <string_view>

namespace cppreference::server::http_policy
{
    // The request facts the admission rules need, copied out of whatever HTTP
    // library is in front of them. Views only: the caller owns the storage for the
    // duration of the check.
    struct RequestHeaders
    {
        std::string_view method;
        std::string_view accept;
        std::string_view content_type;
        std::string_view transfer_encoding;
        bool has_content_length = false;
        std::uint64_t content_length = 0;
        std::uint64_t max_body_bytes = 0;
    };
} // namespace cppreference::server::http_policy

#endif // CPPREFERENCE_HTTP_REQUEST_HEADERS_HPP
