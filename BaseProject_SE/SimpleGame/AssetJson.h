#pragma once
#include <map>
#include <string>
#include <vector>

namespace art
{
    struct Json
    {
        enum class Kind
        {
            Null,
            Boolean,
            Number,
            String,
            Array,
            Object
        } kind = Kind::Null;
        double number = 0;
        bool boolean = false;
        std::string string;
        std::vector<Json> array;
        std::map<std::string, Json> object;
        const Json& operator[](const std::string& key) const;
        const Json& operator[](size_t index) const;
        bool Has(const std::string& key) const;
        int Int(int fallback = 0) const;
        double Num(double fallback = 0) const;
        bool Bool(bool fallback = false) const;
        std::string Text(const std::string& fallback = {}) const;
        static Json Parse(const std::string& text);
        static Json File(const std::wstring& path);
    };
} // namespace art
