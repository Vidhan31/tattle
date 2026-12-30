#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace tattle::cleanup::json {

struct Value {
    using Null = std::monostate;
    using Array = std::vector<Value>;
    using Object = std::unordered_map<std::string, Value>;

    std::variant<Null, bool, double, std::string, Array, Object> data;

    [[nodiscard]] bool isNull() const noexcept { return std::holds_alternative<Null>(data); }
    [[nodiscard]] bool isBool() const noexcept { return std::holds_alternative<bool>(data); }
    [[nodiscard]] bool isNumber() const noexcept { return std::holds_alternative<double>(data); }
    [[nodiscard]] bool isString() const noexcept { return std::holds_alternative<std::string>(data); }
    [[nodiscard]] bool isArray() const noexcept { return std::holds_alternative<Array>(data); }
    [[nodiscard]] bool isObject() const noexcept { return std::holds_alternative<Object>(data); }

    [[nodiscard]] const bool* asBool() const noexcept { return std::get_if<bool>(&data); }
    [[nodiscard]] const double* asNumber() const noexcept { return std::get_if<double>(&data); }
    [[nodiscard]] const std::string* asString() const noexcept { return std::get_if<std::string>(&data); }
    [[nodiscard]] const Array* asArray() const noexcept { return std::get_if<Array>(&data); }
    [[nodiscard]] const Object* asObject() const noexcept { return std::get_if<Object>(&data); }

    [[nodiscard]] const Value* find(std::string_view key) const {
        const auto* obj = asObject();
        if (!obj) {
            return nullptr;
        }
        auto it = obj->find(std::string(key));
        return it == obj->end() ? nullptr : &it->second;
    }
};

bool parse(std::string_view input, Value& out, std::string& error);

} // namespace tattle::cleanup::json
