#pragma once

#include <cstddef>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace m35
{

// A small, dependency-free JSON value. NKA files are ordinary JSON; the .nka
// extension is only a file-type convention used by the preset browser.
class Json final
{
public:
    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json>;
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;

    Json() : storage_(nullptr) {}
    Json (std::nullptr_t) : storage_(nullptr) {}
    Json (bool value) : storage_(value) {}
    Json (int value) : storage_(static_cast<double> (value)) {}
    Json (double value) : storage_(value) {}
    Json (const char* value) : storage_(std::string (value)) {}
    Json (std::string value) : storage_(std::move (value)) {}
    Json (Array value) : storage_(std::move (value)) {}
    Json (Object value) : storage_(std::move (value)) {}

    static Json object (Object value = {}) { return Json (std::move (value)); }
    static Json array (Array value = {}) { return Json (std::move (value)); }

    bool isNull() const { return std::holds_alternative<std::nullptr_t> (storage_); }
    bool isBool() const { return std::holds_alternative<bool> (storage_); }
    bool isNumber() const { return std::holds_alternative<double> (storage_); }
    bool isString() const { return std::holds_alternative<std::string> (storage_); }
    bool isArray() const { return std::holds_alternative<Array> (storage_); }
    bool isObject() const { return std::holds_alternative<Object> (storage_); }

    bool asBool() const;
    double asNumber() const;
    int asInt() const;
    const std::string& asString() const;
    const Array& asArray() const;
    Array& asArray();
    const Object& asObject() const;
    Object& asObject();

    const Json* find (std::string_view key) const;
    Json* find (std::string_view key);
    bool contains (std::string_view key) const { return find (key) != nullptr; }

    const Storage& storage() const { return storage_; }
    Storage& storage() { return storage_; }

private:
    Storage storage_;
};

class JsonParseError final : public std::runtime_error
{
public:
    explicit JsonParseError (const std::string& message) : std::runtime_error (message) {}
};

Json parseJson (std::string_view text);
std::string stringifyJson (const Json& value, int indentation = 2);

} // namespace m35
