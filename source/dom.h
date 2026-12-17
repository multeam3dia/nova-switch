#pragma once

#include <functional>
#include <string>
#include <vector>

#include <gumbo.h>

using Node = GumboNode;

// Duenne Huelle um den Gumbo-HTML-Parser.
struct HtmlDoc {
    std::string html;
    GumboOutput *output = nullptr;

    explicit HtmlDoc(std::string text);
    ~HtmlDoc();

    HtmlDoc(const HtmlDoc &) = delete;
    HtmlDoc &operator=(const HtmlDoc &) = delete;

    const Node *root() const { return output ? output->root : nullptr; }
};

std::string dom_tag(const Node *n);
bool dom_has_attr(const Node *n, const char *name);
std::string dom_attr(const Node *n, const char *name);
bool dom_class(const Node *n, const char *cls);
bool dom_attr_equals(const Node *n, const char *name, const char *value);
bool dom_attr_contains(const Node *n, const char *name, const char *needle);
const Node *dom_next_element_sibling(const Node *n);

std::vector<const Node *> dom_select(const Node *root,
                                     const std::function<bool(const Node *)> &match);
const Node *dom_select_first(const Node *root,
                             const std::function<bool(const Node *)> &match);

std::string dom_text(const Node *n);
std::string dom_text_excluding(const Node *n, const std::vector<std::string> &excluded_classes);
std::string dom_text_skip_tags(const Node *n, const std::vector<std::string> &skip_tags);
std::string dom_outer_html(const Node *n);
