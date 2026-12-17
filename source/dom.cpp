#include "dom.h"
#include "http.h"

#include <algorithm>
#include <cctype>
#include <cstring>

HtmlDoc::HtmlDoc(std::string text) : html(std::move(text))
{
    output = gumbo_parse(html.c_str());
}

HtmlDoc::~HtmlDoc()
{
    if (output)
        gumbo_destroy_output(&kGumboDefaultOptions, output);
}

namespace {

bool is_element(const Node *n)
{
    return n && n->type == GUMBO_NODE_ELEMENT;
}

bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

void select_rec(const Node *n, const std::function<bool(const Node *)> &match,
                std::vector<const Node *> &out, bool first_only)
{
    if (!n)
        return;
    if (is_element(n)) {
        if (match(n)) {
            out.push_back(n);
            if (first_only)
                return;
        }
    }
    if (n->type == GUMBO_NODE_ELEMENT) {
        const GumboVector &children = n->v.element.children;
        for (unsigned i = 0; i < children.length; ++i) {
            select_rec(static_cast<const Node *>(children.data[i]), match, out, first_only);
            if (first_only && !out.empty())
                return;
        }
    } else if (n->type == GUMBO_NODE_DOCUMENT) {
        const GumboVector &children = n->v.document.children;
        for (unsigned i = 0; i < children.length; ++i) {
            select_rec(static_cast<const Node *>(children.data[i]), match, out, first_only);
            if (first_only && !out.empty())
                return;
        }
    }
}

bool skip_element(const Node *n)
{
    if (!is_element(n))
        return false;
    std::string tag = dom_tag(n);
    return tag == "script" || tag == "style" || tag == "noscript" || tag == "template";
}

void text_rec(const Node *n, std::string &out, const std::vector<std::string> *excluded)
{
    if (!n)
        return;
    if (n->type == GUMBO_NODE_TEXT) {
        out += n->v.text.text;
        return;
    }
    if (n->type == GUMBO_NODE_WHITESPACE) {
        out += ' ';
        return;
    }
    if (!is_element(n) && n->type != GUMBO_NODE_DOCUMENT)
        return;
    if (is_element(n)) {
        if (skip_element(n))
            return;
        if (excluded) {
            for (const auto &cls : *excluded) {
                if (dom_class(n, cls.c_str()))
                    return;
            }
        }
    }
    const GumboVector &children =
        n->type == GUMBO_NODE_ELEMENT ? n->v.element.children : n->v.document.children;
    for (unsigned i = 0; i < children.length; ++i)
        text_rec(static_cast<const Node *>(children.data[i]), out, excluded);
}

std::string normalize_space(const std::string &raw)
{
    std::string out;
    out.reserve(raw.size());
    bool pending_space = false;
    for (char c : raw) {
        if (is_space(c)) {
            pending_space = !out.empty();
        } else {
            if (pending_space) {
                out += ' ';
                pending_space = false;
            }
            out += c;
        }
    }
    return out;
}

} // namespace

std::string dom_tag(const Node *n)
{
    if (!is_element(n))
        return {};
    const GumboElement &el = n->v.element;
    if (el.tag != GUMBO_TAG_UNKNOWN) {
        const char *name = gumbo_normalized_tagname(el.tag);
        if (name)
            return std::string(name);
    }
    std::string out(el.original_tag.data, el.original_tag.length);
    auto sp = out.find_first_of(" \t\r\n/");
    if (sp != std::string::npos)
        out = out.substr(0, sp);
    auto colon = out.rfind(':');
    if (colon != std::string::npos)
        out = out.substr(colon + 1);
    return to_lower(out);
}

bool dom_has_attr(const Node *n, const char *name)
{
    if (!is_element(n))
        return false;
    return gumbo_get_attribute(&n->v.element.attributes, name) != nullptr;
}

std::string dom_attr(const Node *n, const char *name)
{
    if (!is_element(n))
        return {};
    GumboAttribute *attr = gumbo_get_attribute(&n->v.element.attributes, name);
    return attr ? std::string(attr->value) : std::string();
}

bool dom_class(const Node *n, const char *cls)
{
    if (!is_element(n))
        return false;
    std::string classes = dom_attr(n, "class");
    if (classes.empty())
        return false;
    size_t target_len = std::strlen(cls);
    size_t i = 0;
    while (i < classes.size()) {
        while (i < classes.size() && is_space(classes[i]))
            ++i;
        size_t start = i;
        while (i < classes.size() && !is_space(classes[i]))
            ++i;
        if (i - start == target_len && classes.compare(start, target_len, cls) == 0)
            return true;
    }
    return false;
}

bool dom_attr_equals(const Node *n, const char *name, const char *value)
{
    return dom_attr(n, name) == value;
}

bool dom_attr_contains(const Node *n, const char *name, const char *needle)
{
    if (!dom_has_attr(n, name))
        return false;
    return dom_attr(n, name).find(needle) != std::string::npos;
}

const Node *dom_next_element_sibling(const Node *n)
{
    if (!n || !n->parent)
        return nullptr;
    const Node *parent = n->parent;
    const GumboVector *children = nullptr;
    if (parent->type == GUMBO_NODE_ELEMENT)
        children = &parent->v.element.children;
    else if (parent->type == GUMBO_NODE_DOCUMENT)
        children = &parent->v.document.children;
    if (!children)
        return nullptr;
    for (unsigned i = 0; i < children->length; ++i) {
        const Node *child = static_cast<const Node *>(children->data[i]);
        if (child == n) {
            for (unsigned j = i + 1; j < children->length; ++j) {
                const Node *next = static_cast<const Node *>(children->data[j]);
                if (is_element(next))
                    return next;
            }
            return nullptr;
        }
    }
    return nullptr;
}

std::vector<const Node *> dom_select(const Node *root,
                                     const std::function<bool(const Node *)> &match)
{
    std::vector<const Node *> out;
    select_rec(root, match, out, false);
    return out;
}

const Node *dom_select_first(const Node *root,
                             const std::function<bool(const Node *)> &match)
{
    std::vector<const Node *> out;
    select_rec(root, match, out, true);
    return out.empty() ? nullptr : out.front();
}

std::string dom_text(const Node *n)
{
    std::string raw;
    text_rec(n, raw, nullptr);
    return normalize_space(raw);
}

std::string dom_text_excluding(const Node *n, const std::vector<std::string> &excluded_classes)
{
    std::string raw;
    text_rec(n, raw, &excluded_classes);
    return normalize_space(raw);
}

std::string dom_text_skip_tags(const Node *n, const std::vector<std::string> &skip_tags)
{
    std::string raw;
    std::function<void(const Node *)> walk = [&](const Node *cur) {
        if (!cur)
            return;
        if (cur->type == GUMBO_NODE_TEXT) {
            raw += cur->v.text.text;
            return;
        }
        if (cur->type == GUMBO_NODE_WHITESPACE) {
            raw += ' ';
            return;
        }
        if (!is_element(cur) && cur->type != GUMBO_NODE_DOCUMENT)
            return;
        if (is_element(cur)) {
            if (skip_element(cur))
                return;
            std::string tag = dom_tag(cur);
            for (const auto &skip : skip_tags) {
                if (tag == skip)
                    return;
            }
        }
        const GumboVector &children =
            cur->type == GUMBO_NODE_ELEMENT ? cur->v.element.children : cur->v.document.children;
        for (unsigned i = 0; i < children.length; ++i)
            walk(static_cast<const Node *>(children.data[i]));
    };
    walk(n);
    return normalize_space(raw);
}

std::string dom_outer_html(const Node *n)
{
    if (!n)
        return {};
    if (n->type == GUMBO_NODE_TEXT || n->type == GUMBO_NODE_WHITESPACE)
        return std::string(n->v.text.text);
    if (n->type == GUMBO_NODE_DOCUMENT) {
        std::string out;
        const GumboVector &children = n->v.document.children;
        for (unsigned i = 0; i < children.length; ++i)
            out += dom_outer_html(static_cast<const Node *>(children.data[i]));
        return out;
    }
    if (n->type != GUMBO_NODE_ELEMENT)
        return {};
    std::string tag = dom_tag(n);
    std::string out = "<" + tag;
    const GumboVector &attrs = n->v.element.attributes;
    for (unsigned i = 0; i < attrs.length; ++i) {
        const GumboAttribute *a = static_cast<const GumboAttribute *>(attrs.data[i]);
        out += " ";
        out += a->name;
        out += "=\"";
        for (const char *p = a->value; *p; ++p) {
            if (*p == '"')
                out += "&quot;";
            else if (*p == '&')
                out += "&amp;";
            else
                out += *p;
        }
        out += "\"";
    }
    out += ">";
    const GumboVector &children = n->v.element.children;
    for (unsigned i = 0; i < children.length; ++i)
        out += dom_outer_html(static_cast<const Node *>(children.data[i]));
    out += "</" + tag + ">";
    return out;
}
