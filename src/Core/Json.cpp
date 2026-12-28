#include "Json.hpp"

#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <utility>

namespace m35
{
namespace
{

void appendUtf8 (std::string& out, unsigned codepoint)
{
    if (codepoint <= 0x7f)
    {
        out.push_back (static_cast<char> (codepoint));
    }
    else if (codepoint <= 0x7ff)
    {
        out.push_back (static_cast<char> (0xc0 | (codepoint >> 6)));
        out.push_back (static_cast<char> (0x80 | (codepoint & 0x3f)));
    }
    else if (codepoint <= 0xffff)
    {
        out.push_back (static_cast<char> (0xe0 | (codepoint >> 12)));
        out.push_back (static_cast<char> (0x80 | ((codepoint >> 6) & 0x3f)));
        out.push_back (static_cast<char> (0x80 | (codepoint & 0x3f)));
    }
    else
    {
        out.push_back (static_cast<char> (0xf0 | (codepoint >> 18)));
        out.push_back (static_cast<char> (0x80 | ((codepoint >> 12) & 0x3f)));
        out.push_back (static_cast<char> (0x80 | ((codepoint >> 6) & 0x3f)));
        out.push_back (static_cast<char> (0x80 | (codepoint & 0x3f)));
    }
}

class Parser final
{
public:
    explicit Parser (std::string_view text) : text_ (text) {}

    Json parse()
    {
        skipWhitespace();
        auto result = parseValue();
        skipWhitespace();
        if (position_ != text_.size())
            fail ("unexpected characters after JSON value");
        return result;
    }

private:
    std::string_view text_;
    std::size_t position_ = 0;

    [[noreturn]] void fail (const std::string& message) const
    {
        auto line = std::size_t { 1 };
        auto column = std::size_t { 1 };
        for (std::size_t i = 0; i < position_ && i < text_.size(); ++i)
        {
            if (text_[i] == '\n') { ++line; column = 1; }
            else { ++column; }
        }
        throw JsonParseError (message + " at line " + std::to_string (line)
                              + ", column " + std::to_string (column));
    }

    void skipWhitespace()
    {
        while (position_ < text_.size())
        {
            const auto c = text_[position_];
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
            ++position_;
        }
    }

    bool consume (char c)
    {
        if (position_ < text_.size() && text_[position_] == c)
        {
            ++position_;
            return true;
        }
        return false;
    }

    void expect (char c)
    {
        if (! consume (c)) fail (std::string ("expected '") + c + "'");
    }

    bool consumeLiteral (std::string_view literal)
    {
        if (text_.substr (position_, literal.size()) == literal)
        {
            position_ += literal.size();
            return true;
        }
        return false;
    }

    Json parseValue()
    {
        if (position_ >= text_.size()) fail ("expected a JSON value");
        switch (text_[position_])
        {
            case 'n':
                if (consumeLiteral ("null")) return Json (nullptr);
                break;
            case 't':
                if (consumeLiteral ("true")) return Json (true);
                break;
            case 'f':
                if (consumeLiteral ("false")) return Json (false);
                break;
            case '"': return Json (parseString());
            case '[': return parseArray();
            case '{': return parseObject();
            default:
                if (text_[position_] == '-' || (text_[position_] >= '0' && text_[position_] <= '9'))
                    return parseNumber();
                break;
        }
        fail ("invalid JSON value");
    }

    static int hexDigit (char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    unsigned parseHex4()
    {
        if (position_ + 4 > text_.size()) fail ("incomplete unicode escape");
        unsigned value = 0;
        for (int i = 0; i < 4; ++i)
        {
            const auto digit = hexDigit (text_[position_++]);
            if (digit < 0) fail ("invalid unicode escape");
            value = (value << 4) | static_cast<unsigned> (digit);
        }
        return value;
    }

    std::string parseString()
    {
        expect ('"');
        std::string result;
        while (position_ < text_.size())
        {
            const auto c = text_[position_++];
            if (c == '"') return result;
            if (static_cast<unsigned char> (c) < 0x20) fail ("control character in string");
            if (c != '\\')
            {
                result.push_back (c);
                continue;
            }
            if (position_ >= text_.size()) fail ("incomplete string escape");
            switch (text_[position_++])
            {
                case '"': result.push_back ('"'); break;
                case '\\': result.push_back ('\\'); break;
                case '/': result.push_back ('/'); break;
                case 'b': result.push_back ('\b'); break;
                case 'f': result.push_back ('\f'); break;
                case 'n': result.push_back ('\n'); break;
                case 'r': result.push_back ('\r'); break;
                case 't': result.push_back ('\t'); break;
                case 'u':
                {
                    auto codepoint = parseHex4();
                    if (codepoint >= 0xd800 && codepoint <= 0xdbff)
                    {
                        if (position_ + 2 > text_.size() || text_[position_] != '\\' || text_[position_ + 1] != 'u')
                            fail ("missing low unicode surrogate");
                        position_ += 2;
                        const auto low = parseHex4();
                        if (low < 0xdc00 || low > 0xdfff) fail ("invalid low unicode surrogate");
                        codepoint = 0x10000 + ((codepoint - 0xd800) << 10) + (low - 0xdc00);
                    }
                    else if (codepoint >= 0xdc00 && codepoint <= 0xdfff)
                    {
                        fail ("unexpected low unicode surrogate");
                    }
                    appendUtf8 (result, codepoint);
                    break;
                }
                default: fail ("invalid string escape");
            }
        }
        fail ("unterminated string");
    }

    Json parseNumber()
    {
        const auto start = position_;
        consume ('-');
        if (consume ('0'))
        {
            if (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9')
                fail ("leading zero in number");
        }
        else
        {
            if (position_ >= text_.size() || text_[position_] < '1' || text_[position_] > '9')
                fail ("invalid number");
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') ++position_;
        }
        if (consume ('.'))
        {
            if (position_ >= text_.size() || text_[position_] < '0' || text_[position_] > '9')
                fail ("invalid fractional number");
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') ++position_;
        }
        if (position_ < text_.size() && (text_[position_] == 'e' || text_[position_] == 'E'))
        {
            ++position_;
            if (position_ < text_.size() && (text_[position_] == '+' || text_[position_] == '-')) ++position_;
            if (position_ >= text_.size() || text_[position_] < '0' || text_[position_] > '9')
                fail ("invalid exponent");
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') ++position_;
        }
        const auto token = std::string (text_.substr (start, position_ - start));
        try
        {
            std::size_t consumed = 0;
            const auto value = std::stod (token, &consumed);
            if (consumed != token.size() || ! std::isfinite (value)) fail ("number is out of range");
            return Json (value);
        }
        catch (const JsonParseError&) { throw; }
        catch (...) { fail ("invalid number"); }
    }

    Json parseArray()
    {
        expect ('[');
        skipWhitespace();
        Json::Array result;
        if (consume (']')) return Json (std::move (result));
        while (true)
        {
            skipWhitespace();
            result.push_back (parseValue());
            skipWhitespace();
            if (consume (']')) break;
            expect (',');
        }
        return Json (std::move (result));
    }

    Json parseObject()
    {
        expect ('{');
        skipWhitespace();
        Json::Object result;
        if (consume ('}')) return Json (std::move (result));
        while (true)
        {
            skipWhitespace();
            if (position_ >= text_.size() || text_[position_] != '"') fail ("expected object key");
            auto key = parseString();
            skipWhitespace();
            expect (':');
            skipWhitespace();
            auto value = parseValue();
            if (! result.emplace (std::move (key), std::move (value)).second)
                fail ("duplicate object key");
            skipWhitespace();
            if (consume ('}')) break;
            expect (',');
        }
        return Json (std::move (result));
    }
};

void writeString (std::string& out, const std::string& value)
{
    static constexpr char hex[] = "0123456789abcdef";
    out.push_back ('"');
    for (const auto c : value)
    {
        const auto uc = static_cast<unsigned char> (c);
        switch (c)
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (uc < 0x20)
                {
                    out += "\\u00";
                    out.push_back (hex[(uc >> 4) & 0xf]);
                    out.push_back (hex[uc & 0xf]);
                }
                else out.push_back (c);
        }
    }
    out.push_back ('"');
}

void writeValue (std::string& out, const Json& value, int indentation, int depth)
{
    const auto indent = [indentation, depth] (int extra = 0)
    {
        return std::string (static_cast<std::size_t> ((depth + extra) * indentation), ' ');
    };

    if (value.isNull()) { out += "null"; return; }
    if (value.isBool()) { out += std::get<bool> (value.storage()) ? "true" : "false"; return; }
    if (value.isNumber())
    {
        if (! std::isfinite (std::get<double> (value.storage())))
            throw std::runtime_error ("Cannot serialize a non-finite JSON number");
        std::ostringstream stream;
        stream.imbue (std::locale::classic());
        stream << std::setprecision (17) << std::get<double> (value.storage());
        out += stream.str();
        return;
    }
    if (value.isString()) { writeString (out, value.asString()); return; }
    if (value.isArray())
    {
        const auto& array = value.asArray();
        if (array.empty()) { out += "[]"; return; }
        out += "[\n";
        for (std::size_t i = 0; i < array.size(); ++i)
        {
            out += indent (1);
            writeValue (out, array[i], indentation, depth + 1);
            if (i + 1 < array.size()) out.push_back (',');
            out.push_back ('\n');
        }
        out += indent();
        out.push_back (']');
        return;
    }

    const auto& object = value.asObject();
    if (object.empty()) { out += "{}"; return; }
    out += "{\n";
    std::size_t index = 0;
    for (const auto& [key, child] : object)
    {
        out += indent (1);
        writeString (out, key);
        out += ": ";
        writeValue (out, child, indentation, depth + 1);
        if (++index < object.size()) out.push_back (',');
        out.push_back ('\n');
    }
    out += indent();
    out.push_back ('}');
}

} // namespace

bool Json::asBool() const
{
    if (auto* value = std::get_if<bool> (&storage_)) return *value;
    throw std::runtime_error ("JSON value is not a boolean");
}

double Json::asNumber() const
{
    if (auto* value = std::get_if<double> (&storage_)) return *value;
    throw std::runtime_error ("JSON value is not a number");
}

int Json::asInt() const
{
    const auto value = asNumber();
    if (! std::isfinite (value)
        || value < static_cast<double> (std::numeric_limits<int>::min())
        || value > static_cast<double> (std::numeric_limits<int>::max())
        || std::trunc (value) != value)
        throw std::runtime_error ("JSON value is not an integer");
    return static_cast<int> (value);
}

const std::string& Json::asString() const
{
    if (auto* value = std::get_if<std::string> (&storage_)) return *value;
    throw std::runtime_error ("JSON value is not a string");
}

const Json::Array& Json::asArray() const
{
    if (auto* value = std::get_if<Array> (&storage_)) return *value;
    throw std::runtime_error ("JSON value is not an array");
}

Json::Array& Json::asArray()
{
    if (auto* value = std::get_if<Array> (&storage_)) return *value;
    throw std::runtime_error ("JSON value is not an array");
}

const Json::Object& Json::asObject() const
{
    if (auto* value = std::get_if<Object> (&storage_)) return *value;
    throw std::runtime_error ("JSON value is not an object");
}

Json::Object& Json::asObject()
{
    if (auto* value = std::get_if<Object> (&storage_)) return *value;
    throw std::runtime_error ("JSON value is not an object");
}

const Json* Json::find (std::string_view key) const
{
    if (! isObject()) return nullptr;
    const auto& object = asObject();
    const auto it = object.find (std::string (key));
    return it == object.end() ? nullptr : &it->second;
}

Json* Json::find (std::string_view key)
{
    if (! isObject()) return nullptr;
    auto& object = asObject();
    const auto it = object.find (std::string (key));
    return it == object.end() ? nullptr : &it->second;
}

Json parseJson (std::string_view text)
{
    return Parser (text).parse();
}

std::string stringifyJson (const Json& value, int indentation)
{
    std::string result;
    writeValue (result, value, indentation < 0 ? 0 : indentation, 0);
    result.push_back ('\n');
    return result;
}

} // namespace m35
