module;

#include <string>

export module cppreference.protocol:request_context;

namespace cppreference::server
{
    // Transport-level information needed to validate a 2026-07-28 request: the
    // streamable-HTTP headers that must mirror the body, and whether there is an
    // HTTP layer at all. Empty strings mean "not supplied", which is why they are
    // std::string rather than std::string_view -- the values outlive the call that
    // read them off the request.
    export struct RequestContext
    {
        bool http = false;
        std::string protocol_version;
        std::string method;
        std::string name;
    };
} // namespace cppreference::server
