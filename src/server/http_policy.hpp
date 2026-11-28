#ifndef CPPREFERENCE_HTTP_POLICY_HPP
#define CPPREFERENCE_HTTP_POLICY_HPP

#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

// Transport-level admission rules for the JSON-RPC endpoint. These are
// deliberately free functions with no httplib dependency: the same rules run
// in the server's pre-routing handler (before the body is read) and in the
// unit tests.
namespace cppreference::server::http_policy
{
    inline constexpr int status_ok = 200;
    inline constexpr int status_bad_request = 400;
    inline constexpr int status_method_not_allowed = 405;
    inline constexpr int status_not_acceptable = 406;
    inline constexpr int status_length_required = 411;
    inline constexpr int status_payload_too_large = 413;

    // JSON-RPC code used for transport rejections. The body still has to be a
    // JSON-RPC error object: a client that gets a bare text body cannot tell
    // the failure apart from a proxy error.
    inline constexpr int invalid_request = -32600;

    struct Verdict
    {
        bool accepted = true;
        int status = status_ok;
        int jsonrpc_code = 0;
        std::string message;

        explicit operator bool() const noexcept
        {
            return accepted;
        }

        nlohmann::json body() const
        {
            return nlohmann::json{
                {"jsonrpc", "2.0"},
                {"id", nullptr},
                {"error", nlohmann::json{{"code", jsonrpc_code}, {"message", message}}}
            };
        }
    };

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

    namespace detail
    {
        inline char ascii_lower(char chr)
        {
            return (chr >= 'A' && chr <= 'Z') ? static_cast<char>(chr - 'A' + 'a') : chr;
        }

        inline bool contains_case_insensitive(std::string_view haystack, std::string_view needle)
        {
            if (needle.empty() || needle.size() > haystack.size())
            {
                return false;
            }
            for (std::size_t offset = 0; offset + needle.size() <= haystack.size(); ++offset)
            {
                std::size_t matched = 0;
                while (matched < needle.size() &&
                       ascii_lower(haystack[offset + matched]) == ascii_lower(needle[matched]))
                {
                    ++matched;
                }
                if (matched == needle.size())
                {
                    return true;
                }
            }
            return false;
        }
    } // namespace detail

    // Streamable HTTP asks clients to accept both encodings. A client that
    // sends */* is deferring the choice to the server and is accepted too;
    // requiring the explicit pair would reject otherwise usable clients.
    inline bool accepts_response_types(std::string_view accept)
    {
        if (accept.find("*/*") != std::string_view::npos)
        {
            return true;
        }
        return accept.find("application/json") != std::string_view::npos &&
               accept.find("text/event-stream") != std::string_view::npos;
    }

    inline Verdict check_request(const RequestHeaders& headers)
    {
        if (headers.method != "POST")
        {
            return Verdict{false, status_method_not_allowed, invalid_request,
                           "Method Not Allowed: the JSON-RPC endpoint accepts POST only"};
        }

        if (!accepts_response_types(headers.accept))
        {
            return Verdict{false, status_not_acceptable, invalid_request,
                           "Not Acceptable: send Accept: application/json, text/event-stream"};
        }

        if (headers.content_type.find("application/json") == std::string_view::npos)
        {
            return Verdict{false, status_bad_request, invalid_request,
                           "Content-Type must be application/json"};
        }

        // cpp-httplib only applies payload_max_length to Content-Length
        // bodies. Chunked and length-less bodies are read unbounded, so they
        // are rejected here, before any of the body is buffered.
        if (detail::contains_case_insensitive(headers.transfer_encoding, "chunked"))
        {
            return Verdict{false, status_length_required, invalid_request,
                           "Length Required: chunked transfer encoding is not supported; send Content-Length"};
        }

        if (!headers.has_content_length)
        {
            return Verdict{false, status_length_required, invalid_request,
                           "Length Required: a Content-Length header is required"};
        }

        if (headers.content_length > headers.max_body_bytes)
        {
            return Verdict{false, status_payload_too_large, invalid_request,
                           "Payload Too Large: request body exceeds the 1 MiB limit"};
        }

        return Verdict{};
    }
} // namespace cppreference::server::http_policy

#endif // CPPREFERENCE_HTTP_POLICY_HPP
