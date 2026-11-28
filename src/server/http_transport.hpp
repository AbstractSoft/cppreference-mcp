#ifndef CPPREFERENCE_HTTP_TRANSPORT_HPP
#define CPPREFERENCE_HTTP_TRANSPORT_HPP

#include <httplib.h>

#include "protocol.hpp"

namespace cppreference::server
{
    // Serves one JSON-RPC request over HTTP. Header-level admission (method,
    // Accept, Content-Type, body framing) is enforced by the server's
    // pre-routing handler; this function assumes those checks passed. It is a
    // free function so the status/era wiring can be tested without a socket.
    void handle_http_request(const Protocol& protocol, const httplib::Request& req,
                             httplib::Response& res);
} // namespace cppreference::server

#endif // CPPREFERENCE_HTTP_TRANSPORT_HPP
