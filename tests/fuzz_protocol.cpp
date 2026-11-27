#include "server/protocol.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <fuzzer/FuzzedDataProvider.h>
#include <string>

// Fuzz target for the request boundary: Protocol::handle_request consumes JSON
// straight off the network, from clients we do not trust. Built with
// -DBUILD_FUZZ_TARGETS=ON and run for a fixed budget.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, const std::size_t size)
{
    cppreference::server::Protocol protocol{[](const nlohmann::json& params) -> nlohmann::json
                                            {
                                                // Stand in for the real tool: echo the shape the
                                                // protocol layer is expected to post-process.
                                                return nlohmann::json{
                                                    {"resultType", "complete"},
                                                    {"content", nlohmann::json::array(
                                                        {nlohmann::json{{"type", "text"},
                                                         {"text", params.value("name", std::string{})}}})},
                                                    {"isError", false},
                                                    {"_meta", cppreference::server::Protocol::result_meta()}
                                                };
                                            }};

    FuzzedDataProvider provider{data, size};

    // Alternate between raw bytes and a well-formed envelope carrying the bytes,
    // so the fuzzed input reaches the validation branches instead of only the
    // JSON parser.
    const bool wrap_in_envelope = provider.ConsumeBool();

    nlohmann::json request = nlohmann::json::parse(provider.ConsumeBytesAsString(size),
                                                   nullptr, /*allow_exceptions=*/false);
    if (request.is_discarded())
    {
        if (!wrap_in_envelope)
        {
            return 0;
        }
        request = nlohmann::json::object();
    }

    if (wrap_in_envelope)
    {
        nlohmann::json envelope{
            {"jsonrpc", "2.0"},
            {"id", provider.ConsumeIntegralInRange<int>(0, 4)},
            {"method", provider.PickValueInArray({
                "", "initialize", "server/discover", "tools/list", "tools/call", "ping",
                "notifications/initialized", "resources/list", "unknown/method"})},
        };

        nlohmann::json params = nlohmann::json::object();
        if (provider.ConsumeBool())
        {
            nlohmann::json meta = nlohmann::json::object();
            if (provider.ConsumeBool())
            {
                meta[cppreference::server::meta_protocol_version] =
                    provider.PickValueInArray({std::string{"2026-07-28"}, std::string{"2025-11-25"},
                                               std::string{"2024-11-05"}, std::string{""}});
            }
            if (provider.ConsumeBool())
            {
                meta[cppreference::server::meta_client_info] = nlohmann::json::object();
            }
            if (provider.ConsumeBool())
            {
                meta[cppreference::server::meta_client_capabilities] = nlohmann::json::object();
            }
            params["_meta"] = std::move(meta);
        }
        if (provider.ConsumeBool())
        {
            params["name"] = provider.PickValueInArray({
                std::string{"cppreference-lookup"}, std::string{""}, std::string{"other"}});
        }
        if (provider.ConsumeBool())
        {
            params["arguments"] = nlohmann::json{{"query", provider.ConsumeRandomLengthString(32)}};
        }
        if (provider.ConsumeBool())
        {
            params["protocolVersion"] = provider.ConsumeRandomLengthString(16);
        }
        envelope["params"] = std::move(params);
        request = std::move(envelope);
    }

    cppreference::server::RequestContext ctx;
    ctx.http = provider.ConsumeBool();
    ctx.protocol_version = provider.ConsumeBool()
                               ? provider.PickValueInArray({std::string{"2026-07-28"},
                                                            std::string{"2025-11-25"}, std::string{""}})
                               : std::string{};
    ctx.method = provider.ConsumeBool() ? provider.ConsumeRandomLengthString(24) : std::string{};
    ctx.name = provider.ConsumeBool() ? provider.ConsumeRandomLengthString(24) : std::string{};

    const auto response = protocol.handle_request(request, ctx);
    if (response.has_value())
    {
        // The status mapping is part of the boundary contract too.
        const int status = cppreference::server::http_status_for(response->body, response->era);
        if (status < 100 || status > 599)
        {
            __builtin_trap();
        }
    }

    return 0;
}
