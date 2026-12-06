/***************************************************************************
    A small property tree with XML load and save.

    Replaces the subset of boost::property_tree that config.cpp uses, so the
    engine builds without Boost (the Xbox 360 build has no Boost, and every
    other build loses a large dependency):

      get(path, default)          dotted path, value converted to default's type
      get<T>(path, default)
      get_optional<T>(path)       std::optional<T>
      put(path, value)            creates the nodes on the way
      read_xml(file, tree)        throws std::runtime_error when it can't
      write_xml(file, tree)       throws std::runtime_error when it can't

    "a.b.<xmlattr>.c" is attribute c of element b, as in Boost. The files are
    the same config.xml and hiscores*.xml Boost read and wrote.

    See license.txt for more details.
***************************************************************************/

#pragma once

#include <cstdint>
#include <cstdio>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace cbxml
{

class ptree
{
public:
    std::string data;
    std::vector<std::pair<std::string, ptree>> children; // "<xmlattr>" holds the attributes as children

    // --------------------------------------------------------------------------------------------
    // Lookup
    // --------------------------------------------------------------------------------------------
    const ptree* find(const std::string& path) const
    {
        const ptree* node = this;
        size_t start = 0;
        while (node)
        {
            const size_t dot = path.find('.', start);
            const std::string key = path.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
            const ptree* next = nullptr;
            for (const auto& c : node->children)
                if (c.first == key) { next = &c.second; break; }
            node = next;
            if (dot == std::string::npos) break;
            start = dot + 1;
        }
        return node;
    }

    ptree& create(const std::string& path)
    {
        ptree* node = this;
        size_t start = 0;
        for (;;)
        {
            const size_t dot = path.find('.', start);
            const std::string key = path.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
            ptree* next = nullptr;
            for (auto& c : node->children)
                if (c.first == key) { next = &c.second; break; }
            if (!next)
            {
                node->children.emplace_back(key, ptree());
                next = &node->children.back().second;
            }
            node = next;
            if (dot == std::string::npos) return *node;
            start = dot + 1;
        }
    }

    template <typename T>
    std::optional<T> get_optional(const std::string& path) const
    {
        const ptree* node = find(path);
        if (!node) return std::nullopt;
        return convert<T>(node->data);
    }

    template <typename T>
    T get(const std::string& path, const T& fallback) const
    {
        const std::optional<T> v = get_optional<T>(path);
        return v ? *v : fallback;
    }

    std::string get(const std::string& path, const char* fallback) const
    {
        return get<std::string>(path, std::string(fallback));
    }

    template <typename T>
    void put(const std::string& path, const T& value)
    {
        create(path).data = to_text(value);
    }

    void put(const std::string& path, const char* value)
    {
        create(path).data = value;
    }

private:
    template <typename T>
    static std::optional<T> convert(const std::string& text)
    {
        if constexpr (std::is_same_v<T, std::string>)
            return text;
        else if constexpr (std::is_same_v<T, bool>)
        {
            if (text == "true" || text == "1") return true;
            if (text == "false" || text == "0") return false;
            return std::nullopt;
        }
        else if constexpr (sizeof(T) == 1 && std::is_integral_v<T>)
        {
            // Boost reads a char as the character, not a number.
            if (text.size() != 1) return std::nullopt;
            return static_cast<T>(text[0]);
        }
        else
        {
            std::istringstream in(text);
            in.imbue(std::locale::classic());
            T value{};
            in >> value;
            if (in.fail()) return std::nullopt;
            in >> std::ws;
            if (!in.eof()) return std::nullopt;
            return value;
        }
    }

    template <typename T>
    static std::string to_text(const T& value)
    {
        if constexpr (std::is_same_v<T, std::string>)
            return value;
        else if constexpr (std::is_same_v<T, bool>)
            return value ? "true" : "false";
        else if constexpr (sizeof(T) == 1 && std::is_integral_v<T>)
            return std::string(1, static_cast<char>(value));
        else
        {
            std::ostringstream out;
            out.imbue(std::locale::classic());
            out << value;
            return out.str();
        }
    }
};

// ------------------------------------------------------------------------------------------------
// XML
// ------------------------------------------------------------------------------------------------

namespace detail
{
    inline std::string unescape(const std::string& s)
    {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); i++)
        {
            if (s[i] != '&') { out += s[i]; continue; }
            const size_t semi = s.find(';', i);
            if (semi == std::string::npos) { out += s[i]; continue; }
            const std::string ent = s.substr(i + 1, semi - i - 1);
            if      (ent == "amp")  out += '&';
            else if (ent == "lt")   out += '<';
            else if (ent == "gt")   out += '>';
            else if (ent == "quot") out += '"';
            else if (ent == "apos") out += '\'';
            else if (!ent.empty() && ent[0] == '#')
            {
                const unsigned long code = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X')
                    ? std::stoul(ent.substr(2), nullptr, 16) : std::stoul(ent.substr(1));
                out += code < 0x80 ? static_cast<char>(code) : '?';
            }
            else { out += s.substr(i, semi - i + 1); }
            i = semi;
        }
        return out;
    }

    inline std::string escape(const std::string& s)
    {
        std::string out;
        for (char c : s)
        {
            switch (c)
            {
                case '&': out += "&amp;";  break;
                case '<': out += "&lt;";   break;
                case '>': out += "&gt;";   break;
                case '"': out += "&quot;"; break;
                default:  out += c;
            }
        }
        return out;
    }

    inline std::string trim(const std::string& s)
    {
        const size_t a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return "";
        const size_t b = s.find_last_not_of(" \t\r\n");
        return s.substr(a, b - a + 1);
    }

    class Parser
    {
    public:
        explicit Parser(const std::string& text) : s(text), p(0) {}

        void document(ptree& root)
        {
            for (;;)
            {
                skip_misc();
                if (p >= s.size()) return;
                if (s[p] != '<') fail("text outside an element");
                element(root);
            }
        }

    private:
        const std::string& s;
        size_t p;

        [[noreturn]] void fail(const char* why)
        {
            throw std::runtime_error(std::string("XML parse error: ") + why);
        }

        void skip_ws()
        {
            while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) p++;
        }

        bool skip_special()
        {
            if (s.compare(p, 4, "<!--") == 0)
            {
                const size_t e = s.find("-->", p + 4);
                if (e == std::string::npos) fail("unterminated comment");
                p = e + 3;
                return true;
            }
            if (s.compare(p, 2, "<?") == 0)
            {
                const size_t e = s.find("?>", p + 2);
                if (e == std::string::npos) fail("unterminated declaration");
                p = e + 2;
                return true;
            }
            if (s.compare(p, 2, "<!") == 0)
            {
                const size_t e = s.find('>', p + 2);
                if (e == std::string::npos) fail("unterminated declaration");
                p = e + 1;
                return true;
            }
            return false;
        }

        void skip_misc()
        {
            for (;;)
            {
                skip_ws();
                if (!skip_special()) return;
            }
        }

        std::string name()
        {
            const size_t start = p;
            while (p < s.size() && s[p] != ' ' && s[p] != '\t' && s[p] != '\r' && s[p] != '\n' &&
                   s[p] != '>' && s[p] != '/' && s[p] != '=')
                p++;
            if (p == start) fail("expected a name");
            return s.substr(start, p - start);
        }

        void element(ptree& parent)
        {
            p++; // '<'
            const std::string tag = name();
            parent.children.emplace_back(tag, ptree());
            ptree& node = parent.children.back().second;

            // Attributes
            for (;;)
            {
                skip_ws();
                if (p >= s.size()) fail("unterminated tag");
                if (s[p] == '/')
                {
                    if (s.compare(p, 2, "/>") != 0) fail("bad empty tag");
                    p += 2;
                    return;
                }
                if (s[p] == '>') { p++; break; }
                const std::string attr = name();
                skip_ws();
                if (p >= s.size() || s[p] != '=') fail("expected =");
                p++;
                skip_ws();
                if (p >= s.size() || (s[p] != '"' && s[p] != '\'')) fail("expected a quote");
                const char q = s[p++];
                const size_t e = s.find(q, p);
                if (e == std::string::npos) fail("unterminated attribute");
                node.create("<xmlattr>").children.emplace_back(attr, ptree());
                node.create("<xmlattr>").children.back().second.data = unescape(s.substr(p, e - p));
                p = e + 1;
            }

            // Content
            std::string text;
            for (;;)
            {
                if (p >= s.size()) fail("unterminated element");
                if (s[p] == '<')
                {
                    if (s.compare(p, 9, "<![CDATA[") == 0)
                    {
                        const size_t e = s.find("]]>", p + 9);
                        if (e == std::string::npos) fail("unterminated CDATA");
                        text += s.substr(p + 9, e - p - 9);
                        p = e + 3;
                        continue;
                    }
                    if (skip_special()) continue;
                    if (s.compare(p, 2, "</") == 0)
                    {
                        p += 2;
                        const std::string end = name();
                        if (end != tag) fail("mismatched end tag");
                        skip_ws();
                        if (p >= s.size() || s[p] != '>') fail("bad end tag");
                        p++;
                        node.data = trim(unescape(text));
                        return;
                    }
                    element(node);
                }
                else
                {
                    const size_t e = s.find('<', p);
                    if (e == std::string::npos) fail("unterminated element");
                    text += s.substr(p, e - p);
                    p = e;
                }
            }
        }
    };

    inline void write_node(std::string& out, const std::string& tag, const ptree& node, int depth)
    {
        const std::string indent(depth, '\t');
        out += indent + "<" + tag;
        std::vector<const std::pair<std::string, ptree>*> elements;
        for (const auto& c : node.children)
        {
            if (c.first == "<xmlattr>")
                for (const auto& a : c.second.children)
                    out += " " + a.first + "=\"" + escape(a.second.data) + "\"";
            else
                elements.push_back(&c);
        }
        if (elements.empty())
        {
            out += node.data.empty() ? "/>\n" : ">" + escape(node.data) + "</" + tag + ">\n";
            return;
        }
        out += ">";
        if (!node.data.empty()) out += escape(node.data);
        out += "\n";
        for (const auto* c : elements)
            write_node(out, c->first, c->second, depth + 1);
        out += indent + "</" + tag + ">\n";
    }
}

inline void read_xml(const std::string& filename, ptree& tree)
{
    FILE* f = std::fopen(filename.c_str(), "rb");
    if (!f) throw std::runtime_error(filename + ": cannot open file");
    std::string text;
    char buffer[4096];
    size_t n;
    while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0) text.append(buffer, n);
    std::fclose(f);
    ptree parsed;
    detail::Parser(text).document(parsed);
    tree = std::move(parsed);
}

inline void write_xml(const std::string& filename, const ptree& tree)
{
    std::string out = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n";
    for (const auto& c : tree.children)
        detail::write_node(out, c.first, c.second, 0);
    FILE* f = std::fopen(filename.c_str(), "wb");
    if (!f) throw std::runtime_error(filename + ": cannot write file");
    const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    if (std::fclose(f) != 0 || !ok) throw std::runtime_error(filename + ": write failed");
}

} // namespace cbxml
