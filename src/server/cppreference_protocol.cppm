export module cppreference.protocol;

// Primary module interface unit for the JSON-free half of the protocol: the era a
// request is served under, the mirrored streamable-HTTP headers a modern request
// must carry, and the seven facts the transport admission rules read.
//
// The dispatcher itself stays on the other side of this line for now. Protocol,
// ProtocolResponse, Verdict and the transport each carry a nlohmann::json through
// their signatures, and a module interface cannot export a type that only the
// global module fragment knows about — the same wall the configuration library hit
// and answered with an opaque view over its JSON. Until that firewall is designed,
// this module holds what needs no JSON, and the seam that does stays header-based
// and imports it.

export import :era;
export import :request_context;
export import :request_headers;
