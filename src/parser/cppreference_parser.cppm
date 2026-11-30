export module cppreference.parser;

// Primary module interface unit for the HTML-to-markdown layer.
//
// The interface names std::string and nothing else. The converter this layer is
// built on — html_md, and gumbo behind it — appears only in the implementation
// unit, so a consumer of the parser needs neither of them on its include path and
// instantiates none of their templates. That is the same boundary the storage
// module keeps over sqlite, and the firewall target is what holds both to it.

export import :section;
export import :html_to_md;
