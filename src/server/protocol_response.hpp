#ifndef CPPREFERENCE_PROTOCOL_RESPONSE_HPP
#define CPPREFERENCE_PROTOCOL_RESPONSE_HPP

import cppreference.protocol;

#include <nlohmann/json.hpp>

namespace cppreference::server
{
    // A JSON-RPC response together with the era it was served under, so the
    // transport can pick the right HTTP status. The era travels with the body
    // because the same error code means a different status in each era.
    struct ProtocolResponse
    {
        nlohmann::json body;
        Era era = Era::Modern;
    };
} // namespace cppreference::server

#endif // CPPREFERENCE_PROTOCOL_RESPONSE_HPP
