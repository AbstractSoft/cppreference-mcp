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

    // Consume every structured decision first. ConsumeRemainingBytesAsString()
    // takes everything that is left, so the raw payload has to come last:
    // otherwise every later Consume* call sees an empty provider, the envelope
    // degenerates to a fixed shape, and the harness only exercises the JSON
    // parser instead of the era split and the validation branches.
    const bool wrap_in_envelope = provider.ConsumeBool();

    const int id = provider.ConsumeIntegralInRange<int>(0, 4);
    const std::string method = provider.PickValueInArray({
        std::string{""}, std::string{"initialize"}, std::string{"server/discover"},
        std::string{"tools/list"}, std::string{"tools/call"}, std::string{"ping"},
        std::string{"notifications/initialized"}, std::string{"resources/list"},
        std::string{"unknown/method"}
    });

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

    cppreference::server::RequestContext ctx;
    ctx.http = provider.ConsumeBool();
    ctx.protocol_version = provider.ConsumeBool()
                               ? provider.PickValueInArray({std::string{"2026-07-28"},
                                                            std::string{"2025-11-25"}, std::string{""}})
                               : std::string{};
    ctx.method = provider.ConsumeBool() ? provider.ConsumeRandomLengthString(24) : std::string{};
    ctx.name = provider.ConsumeBool() ? provider.ConsumeRandomLengthString(24) : std::string{};

    // Raw bytes last: either the request itself or the parser input that a
    // well-formed envelope wraps.
    const std::string raw = provider.ConsumeRemainingBytesAsString();
    nlohmann::json request = nlohmann::json::parse(raw, nullptr, /*allow_exceptions=*/false);

    if (wrap_in_envelope)
    {
        request = nlohmann::json{
            {"jsonrpc", "2.0"},
            {"id", id},
            {"method", method},
            {"params", std::move(params)}
        };
    }
    else if (request.is_discarded())
    {
        return 0;
    }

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
