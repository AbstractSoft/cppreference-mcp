export module cppreference.client;

// Primary module interface unit for the HTTP client layer: the client itself and
// the retry budget that bounds it.
//
// Both are exported, and for different reasons. RetryBudget and its two constants
// are part of what the server reads -- caller_wait_timeouts sizes the wait the
// thread pool commits to -- while the client's own shape is deliberately thinner
// than it used to be: no httplib type reaches past the implementation unit, so
// importing cppreference.client does not put cpp-httplib on a consumer's search
// path. The firewall target is what keeps that promise.

export import :retry_budget;
export import :client;
