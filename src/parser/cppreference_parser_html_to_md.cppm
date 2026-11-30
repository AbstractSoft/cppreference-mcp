module;

#include <string>

export module cppreference.parser:html_to_md;

namespace cppreference::parser
{
    // HTML in, markdown out: the layer's single entry point, and the only one the
    // server calls. Everything it does on the way — the url rewrite, the keyword
    // spacing, the MathJax pass, the noise filtering and the section trimming — is
    // an implementation detail of the module.
    //
    // The three fix_* functions are exported because the parser suite tests each
    // post-processing step on its own; a bug in one of them is invisible in the
    // whole-page output, and re-testing the whole page three times over would not
    // make it any easier to find. They are not part of what a consumer is meant to
    // reach for.
    export std::string convert_html_to_markdown(const std::string& html);

    export std::string fix_urls(const std::string& input);
    export std::string fix_cpp_spacing(const std::string& input);
    export std::string fix_mathjax(const std::string& input);
} // namespace cppreference::parser
