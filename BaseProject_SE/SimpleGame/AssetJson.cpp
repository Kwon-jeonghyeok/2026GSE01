#include "stdafx.h"
#include "AssetJson.h"
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <sstream>
#include <locale>
#include <stdexcept>

namespace art
{
    const Json& Json::operator[](const std::string& key) const
    {
        static const Json empty;
        const auto found = object.find(key);
        return found == object.end() ? empty : found->second;
    }

    const Json& Json::operator[](size_t index) const
    {
        static const Json empty;
        return index < array.size() ? array[index] : empty;
    }

    bool Json::Has(const std::string& key) const
    {
        return object.count(key) != 0;
    }

    int Json::Int(int fallback) const
    {
        if (kind != Kind::Number)
            return fallback;
        if (number < std::numeric_limits<int>::min() || number > std::numeric_limits<int>::max() ||
            std::floor(number) != number)
            throw std::runtime_error("JSON integer out of range");
        return int(number);
    }

    double Json::Num(double fallback) const
    {
        return kind == Kind::Number ? number : fallback;
    }

    bool Json::Bool(bool fallback) const
    {
        return kind == Kind::Boolean ? boolean : fallback;
    }

    std::string Json::Text(const std::string& fallback) const
    {
        return kind == Kind::String ? string : fallback;
    }

    namespace
    {
        struct Parser
        {
            const std::string& source;
            size_t cursor = 0, tokens = 0;

            [[noreturn]] void Error() const
            {
                throw std::runtime_error("Invalid asset JSON at byte " + std::to_string(cursor));
            }

            void Space()
            {
                while (cursor < source.size() && (source[cursor] == ' ' || source[cursor] == '\r' ||
                                                  source[cursor] == '\n' || source[cursor] == '\t'))
                    ++cursor;
            }

            bool Take(char c)
            {
                Space();
                if (cursor < source.size() && source[cursor] == c)
                {
                    ++cursor;
                    return true;
                }
                return false;
            }

            unsigned Hex()
            {
                unsigned n = 0;
                for (int i = 0; i < 4; ++i)
                {
                    if (cursor >= source.size())
                        Error();
                    const char c = source[cursor++];
                    unsigned digit = c >= '0' && c <= '9'   ? c - '0'
                                     : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                     : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                            : 99;
                    if (digit > 15)
                        Error();
                    n = n * 16 + digit;
                }
                return n;
            }

            void UTF8(std::string& s, unsigned n)
            {
                if (n <= 0x7f)
                    s += char(n);
                else if (n <= 0x7ff)
                {
                    s += char(0xc0 | (n >> 6));
                    s += char(0x80 | (n & 63));
                }
                else if (n <= 0xffff)
                {
                    s += char(0xe0 | (n >> 12));
                    s += char(0x80 | ((n >> 6) & 63));
                    s += char(0x80 | (n & 63));
                }
                else
                {
                    s += char(0xf0 | (n >> 18));
                    s += char(0x80 | ((n >> 12) & 63));
                    s += char(0x80 | ((n >> 6) & 63));
                    s += char(0x80 | (n & 63));
                }
            }

            std::string String()
            {
                if (!Take('"'))
                    Error();
                std::string out;
                while (cursor < source.size())
                {
                    unsigned char c = source[cursor++];
                    if (c == '"')
                        return out;
                    if (c < 32)
                        Error();
                    if (c != '\\')
                    {
                        out += char(c);
                        continue;
                    }
                    if (cursor >= source.size())
                        Error();
                    const char e = source[cursor++];
                    switch (e)
                    {
                    case '"':
                    case '\\':
                    case '/':
                        out += e;
                        break;
                    case 'b':
                        out += '\b';
                        break;
                    case 'f':
                        out += '\f';
                        break;
                    case 'n':
                        out += '\n';
                        break;
                    case 'r':
                        out += '\r';
                        break;
                    case 't':
                        out += '\t';
                        break;
                    case 'u':
                    {
                        unsigned n = Hex();
                        if (n >= 0xd800 && n <= 0xdbff)
                        {
                            if (cursor + 2 > source.size() || source[cursor++] != '\\' ||
                                source[cursor++] != 'u')
                                Error();
                            const unsigned low = Hex();
                            if (low < 0xdc00 || low > 0xdfff)
                                Error();
                            n = 0x10000 + ((n - 0xd800) << 10) + (low - 0xdc00);
                        }
                        else if (n >= 0xdc00 && n <= 0xdfff)
                            Error();
                        UTF8(out, n);
                        break;
                    }
                    default:
                        Error();
                    }
                }
                Error();
            }

            Json Value(unsigned depth)
            {
                if (depth > 64 || ++tokens > 2000000)
                    Error();
                Space();
                if (cursor >= source.size())
                    Error();
                Json value;
                const char c = source[cursor];
                if (c == '{')
                {
                    ++cursor;
                    value.kind = Json::Kind::Object;
                    if (Take('}'))
                        return value;
                    do
                    {
                        const auto key = String();
                        if (!Take(':'))
                            Error();
                        if (!value.object.emplace(key, Value(depth + 1)).second)
                            Error();
                    } while (Take(','));
                    if (!Take('}'))
                        Error();
                    return value;
                }
                if (c == '[')
                {
                    ++cursor;
                    value.kind = Json::Kind::Array;
                    if (Take(']'))
                        return value;
                    do
                    {
                        value.array.push_back(Value(depth + 1));
                    } while (Take(','));
                    if (!Take(']'))
                        Error();
                    return value;
                }
                if (c == '"')
                {
                    value.kind = Json::Kind::String;
                    value.string = String();
                    return value;
                }
                for (const auto& word : {"true", "false", "null"})
                {
                    const std::string literal(word);
                    if (source.compare(cursor, literal.size(), literal) == 0)
                    {
                        cursor += literal.size();
                        if (literal != "null")
                        {
                            value.kind = Json::Kind::Boolean;
                            value.boolean = literal == "true";
                        }
                        return value;
                    }
                }
                const size_t start = cursor;
                if (source[cursor] == '-')
                    ++cursor;
                if (cursor >= source.size())
                    Error();
                if (source[cursor] == '0')
                    ++cursor;
                else
                {
                    if (source[cursor] < '1' || source[cursor] > '9')
                        Error();
                    while (cursor < source.size() && source[cursor] >= '0' && source[cursor] <= '9')
                        ++cursor;
                }
                if (cursor < source.size() && source[cursor] == '.')
                {
                    ++cursor;
                    const size_t first = cursor;
                    while (cursor < source.size() && source[cursor] >= '0' && source[cursor] <= '9')
                        ++cursor;
                    if (cursor == first)
                        Error();
                }
                if (cursor < source.size() && (source[cursor] == 'e' || source[cursor] == 'E'))
                {
                    ++cursor;
                    if (cursor < source.size() && (source[cursor] == '+' || source[cursor] == '-'))
                        ++cursor;
                    const size_t first = cursor;
                    while (cursor < source.size() && source[cursor] >= '0' && source[cursor] <= '9')
                        ++cursor;
                    if (cursor == first)
                        Error();
                }
                const std::string n = source.substr(start, cursor - start);
                value.kind = Json::Kind::Number;
                std::istringstream input(n);
                input.imbue(std::locale::classic());
                input >> value.number;
                if (!input || !std::isfinite(value.number))
                    Error();
                return value;
            }
        };
    } // namespace

    Json Json::Parse(const std::string& text)
    {
        if (text.size() > 32 * 1024 * 1024)
            throw std::runtime_error("Asset JSON too large");
        Parser p{text};
        if (text.compare(0, 3, "\xef\xbb\xbf") == 0)
            p.cursor = 3;
        auto value = p.Value(0);
        p.Space();
        if (p.cursor != text.size())
            p.Error();
        return value;
    }

    Json Json::File(const std::wstring& path)
    {
        std::ifstream in(path.c_str(), std::ios::binary | std::ios::ate);
        if (!in)
            throw std::runtime_error("Cannot open asset metadata");
        const auto length = in.tellg();
        if (length < 0 || length > 32 * 1024 * 1024)
            throw std::runtime_error("Invalid metadata size");
        std::string bytes(size_t(length), '\0');
        in.seekg(0);
        if (!bytes.empty() && !in.read(&bytes[0], bytes.size()))
            throw std::runtime_error("Truncated metadata");
        return Parse(bytes);
    }
} // namespace art
