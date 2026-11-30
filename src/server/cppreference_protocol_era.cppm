export module cppreference.protocol:era;

namespace cppreference::server
{
    // Which revision a request is being served under. The transport consults this
    // to pick the HTTP status, because the two eras disagree about whether an
    // error may travel on a non-2xx response.
    //
    // This is the piece of the protocol the transport can be argued about without
    // mentioning JSON at all, which is why it belongs to the module and not to the
    // seam above it.
    export enum class Era
    {
        Modern,  // per-request params._meta, stateless
        Legacy,  // initialize handshake
        Unknown  // the body never named a revision: framing failures only
    };
} // namespace cppreference::server
