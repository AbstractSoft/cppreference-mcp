#ifndef CPPREFERENCE_ERA_HPP
#define CPPREFERENCE_ERA_HPP

namespace cppreference::server
{
    // Which revision a request is being served under. The transport consults this
    // to pick the HTTP status, because the two eras disagree about whether an
    // error may travel on a non-2xx response.
    enum class Era
    {
        Modern,  // per-request params._meta, stateless
        Legacy,  // initialize handshake
        Unknown  // the body never named a revision: framing failures only
    };
} // namespace cppreference::server

#endif // CPPREFERENCE_ERA_HPP
