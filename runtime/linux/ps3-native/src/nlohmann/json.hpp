/*
 * Minimal nlohmann/json.hpp stub for the native config module.
 *
 * Provides just enough of the nlohmann::json interface for
 * native_config.cpp to load and query simple JSON config files.
 */

#ifndef NLOHMANN_JSON_HPP
#define NLOHMANN_JSON_HPP

#include <string>
#include <map>
#include <vector>
#include <stdexcept>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <algorithm>
#include <cctype>
#include <type_traits>
#include <cmath>

namespace nlohmann {

class json {
public:
    enum class value_t : uint8_t {
        null = 0, object, array, string,
        number_integer, number_unsigned, number_float, boolean,
    };

    json() : type_(value_t::null) {}
    json(std::nullptr_t) : type_(value_t::null) {}
    json(int val) : type_(value_t::number_integer), i_(val) {}
    json(int64_t val) : type_(value_t::number_integer), i_(val) {}
    json(uint32_t val) : type_(value_t::number_unsigned), u_(val) {}
    json(uint64_t val) : type_(value_t::number_unsigned), u_(val) {}
    json(double val) : type_(value_t::number_float), f_(val) {}
    json(float val) : type_(value_t::number_float), f_(val) {}
    json(const std::string& val) : type_(value_t::string), s_(val) {}
    json(const char* val) : type_(value_t::string), s_(val ? val : "") {}
    json(bool val) : type_(value_t::boolean), i_(val ? 1 : 0) {}

    value_t type() const { return type_; }
    bool is_string() const { return type_ == value_t::string; }
    bool is_number_integer() const { return type_ == value_t::number_integer || type_ == value_t::number_unsigned; }
    bool is_number_float() const { return type_ == value_t::number_float; }
    bool is_number() const { return is_number_integer() || is_number_float(); }
    bool is_boolean() const { return type_ == value_t::boolean; }
    bool is_object() const { return type_ == value_t::object; }
    bool is_array() const { return type_ == value_t::array; }
    bool is_null() const { return type_ == value_t::null; }

    // Typed value access
    template<typename T> T get() const;
    int32_t get_int32() const {
        if (type_ == value_t::number_integer) return (int32_t)i_;
        if (type_ == value_t::number_unsigned) return (int32_t)u_;
        throw std::runtime_error("json: cannot get as int32_t");
    }
    std::string get_string() const {
        if (type_ == value_t::string) return s_;
        throw std::runtime_error("json: cannot get as string");
    }

    void operator=(int val) { type_ = value_t::number_integer; i_ = (int64_t)val; s_.clear(); }
    void operator=(int64_t val) { type_ = value_t::number_integer; i_ = val; s_.clear(); }
    void operator=(uint32_t val) { type_ = value_t::number_unsigned; u_ = (uint64_t)val; s_.clear(); }
    void operator=(uint64_t val) { type_ = value_t::number_unsigned; u_ = val; s_.clear(); }
    void operator=(double val) { type_ = value_t::number_float; f_ = val; s_.clear(); }
    void operator=(float val) { type_ = value_t::number_float; f_ = (double)val; s_.clear(); }
    void operator=(const std::string& val) { type_ = value_t::string; s_ = val; }
    void operator=(const char* val) { type_ = value_t::string; s_ = val ? val : ""; }
    void operator=(bool val) { type_ = value_t::boolean; i_ = val ? 1 : 0; s_.clear(); }

    json& operator[](const std::string& key) {
        if (type_ != value_t::object) { type_ = value_t::object; o_.clear(); s_.clear(); }
        return o_[key];
    }
    const json& operator[](const std::string& key) const {
        static json null_val;
        auto it = o_.find(key);
        return it != o_.end() ? it->second : null_val;
    }

    static json parse(const std::string& str) {
        json result;
        result.type_ = value_t::object;
        const char* p = str.c_str();
        skip_ws(p);
        if (*p != '{') return result;
        ++p;
        while (*p) {
            skip_ws(p);
            if (*p == '}') { ++p; break; }
            if (*p == ',') { ++p; continue; }
            std::string key = parse_string(&p);
            skip_ws(p);
            if (*p == ':') ++p;
            skip_ws(p);
            result.o_[key] = parse_value(&p);
        }
        return result;
    }

    std::string dump(int = 0) const {
        std::stringstream ss;
        switch (type_) {
            case value_t::null: ss << "null"; break;
            case value_t::object:
                ss << "{";
                { bool first = true;
                  for (const auto& kv : o_) {
                      if (!first) ss << ",";
                      ss << "\"" << kv.first << "\":" << kv.second.dump(0);
                      first = false;
                  }
                }
                ss << "}";
                break;
            case value_t::array:
                ss << "[";
                for (size_t i = 0; i < a_.size(); ++i) {
                    if (i) ss << ",";
                    ss << a_[i].dump(0);
                }
                ss << "]";
                break;
            case value_t::string: ss << "\"" << escape(s_) << "\""; break;
            case value_t::number_integer: ss << i_; break;
            case value_t::number_unsigned: ss << u_; break;
            case value_t::number_float: {
                std::ostringstream oss; oss << f_; ss << oss.str(); break;
            }
            case value_t::boolean: ss << (i_ ? "true" : "false"); break;
        }
        return ss.str();
    }

private:
    value_t type_;
    int64_t i_ = 0;
    uint64_t u_ = 0;
    double f_ = 0.0;
    std::string s_;
    std::map<std::string, json> o_;
    std::vector<json> a_;

    static void skip_ws(const char*& p) {
        while (*p && isspace((unsigned char)*p)) ++p;
    }
    static std::string parse_string(const char** pp) {
        const char* p = *pp;
        ++p;
        std::string val;
        while (*p && *p != '"') {
            if (*p == '\\' && *(p+1)) { ++p; if (*p == 'n') val += '\n'; else if (*p == 't') val += '\t'; else if (*p == '"') val += '"'; else if (*p == '\\') val += '\\'; else val += *p; }
            else val += *p;
            ++p;
        }
        if (*p == '"') ++p;
        *pp = p;
        return val;
    }
    static json parse_value(const char** pp) {
        const char* p = *pp;
        skip_ws(p);
        if (!*p) { *pp = p; return json(); }
        if (*p == '{') {
            json obj; obj.type_ = value_t::object; ++p;
            while (*p) { skip_ws(p); if (*p == '}') { ++p; break; } if (*p == ',') { ++p; continue; }
                std::string key = parse_string(&p); skip_ws(p); if (*p == ':') ++p; skip_ws(p);
                obj.o_[key] = parse_value(&p);
            }
            *pp = p; return obj;
        }
        if (*p == '[') {
            json arr; arr.type_ = value_t::array; ++p;
            while (*p) { skip_ws(p); if (*p == ']') { ++p; break; } if (*p == ',') { ++p; continue; }
                arr.a_.push_back(parse_value(&p));
            }
            *pp = p; return arr;
        }
        if (*p == '"') { *pp = p + 1; json j; j.type_ = value_t::string; j.s_ = parse_string(pp); return j; }
        if (strncmp(p, "true", 4) == 0 && !isalnum((unsigned char)p[4])) { *pp = p + 4; json j; j.type_ = value_t::boolean; j.i_ = 1; return j; }
        if (strncmp(p, "false", 5) == 0 && !isalnum((unsigned char)p[5])) { *pp = p + 5; json j; j.type_ = value_t::boolean; j.i_ = 0; return j; }
        if (strncmp(p, "null", 4) == 0 && !isalnum((unsigned char)p[4])) { *pp = p + 4; return json(); }
        {
            const char* start = p; bool is_float = false; bool is_neg = false;
            if (*p == '-') { is_neg = true; ++p; }
            while (*p && (isdigit((unsigned char)*p) || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-')) { if (*p == '.' || *p == 'e' || *p == 'E') is_float = true; ++p; }
            std::string num(start, p - start); *pp = p;
            if (is_float) { json j; j.type_ = value_t::number_float; j.f_ = strtod(num.c_str(), nullptr); return j; }
            if (is_neg) { json j; j.type_ = value_t::number_integer; j.i_ = strtoll(num.c_str(), nullptr, 10); return j; }
            json j; j.type_ = value_t::number_unsigned; j.u_ = strtoull(num.c_str(), nullptr, 10); return j;
        }
    }
    static std::string escape(const std::string& s) {
        std::string out;
        for (char c : s) {
            if (c == '"') out += "\\\"";
            else if (c == '\\') out += "\\\\";
            else if (c == '\n') out += "\\n";
            else if (c == '\t') out += "\\t";
            else out += c;
        }
        return out;
    }

    friend std::ostream& operator<<(std::ostream& os, const json& j);
};

// get<T> specializations
template<> inline int32_t json::get<int32_t>() const {
    if (type_ == value_t::number_integer) return (int32_t)i_;
    if (type_ == value_t::number_unsigned) return (int32_t)u_;
    if (type_ == value_t::number_float) return (int32_t)f_;
    throw std::runtime_error("json: cannot get as int32_t");
}
template<> inline int64_t json::get<int64_t>() const {
    if (type_ == value_t::number_integer) return i_;
    if (type_ == value_t::number_unsigned) return (int64_t)u_;
    if (type_ == value_t::number_float) return (int64_t)f_;
    throw std::runtime_error("json: cannot get as int64_t");
}
template<> inline uint32_t json::get<uint32_t>() const {
    if (type_ == value_t::number_integer) return (uint32_t)i_;
    if (type_ == value_t::number_unsigned) return (uint32_t)u_;
    if (type_ == value_t::number_float) return (uint32_t)f_;
    throw std::runtime_error("json: cannot get as uint32_t");
}
template<> inline uint64_t json::get<uint64_t>() const {
    if (type_ == value_t::number_integer) return (uint64_t)i_;
    if (type_ == value_t::number_unsigned) return u_;
    if (type_ == value_t::number_float) return (uint64_t)f_;
    throw std::runtime_error("json: cannot get as uint64_t");
}
template<> inline std::string json::get<std::string>() const {
    if (type_ == value_t::string) return s_;
    if (type_ == value_t::number_integer) return std::to_string(i_);
    if (type_ == value_t::number_unsigned) return std::to_string(u_);
    if (type_ == value_t::number_float) { std::ostringstream oss; oss << f_; return oss.str(); }
    if (type_ == value_t::boolean) return i_ ? "true" : "false";
    if (type_ == value_t::null) return "null";
    throw std::runtime_error("json: cannot get as string");
}
template<> inline double json::get<double>() const {
    if (type_ == value_t::number_float) return f_;
    if (type_ == value_t::number_integer) return (double)i_;
    if (type_ == value_t::number_unsigned) return (double)u_;
    throw std::runtime_error("json: cannot get as double");
}
template<> inline float json::get<float>() const {
    if (type_ == value_t::number_float) return (float)f_;
    if (type_ == value_t::number_integer) return (float)i_;
    if (type_ == value_t::number_unsigned) return (float)u_;
    throw std::runtime_error("json: cannot get as float");
}
template<> inline bool json::get<bool>() const {
    if (type_ == value_t::boolean) return i_ != 0;
    throw std::runtime_error("json: cannot get as bool");
}

inline std::ostream& operator<<(std::ostream& os, const json& j) {
    switch (j.type_) {
        case json::value_t::null: os << "null"; break;
        case json::value_t::object:
            os << "{";
            { bool first = true;
              for (const auto& kv : j.o_) {
                  if (!first) os << ",";
                  os << "\"" << kv.first << "\":" << kv.second;
                  first = false;
              }
            }
            os << "}";
            break;
        case json::value_t::array:
            os << "[";
            for (size_t i = 0; i < j.a_.size(); ++i) {
                if (i) os << ",";
                os << j.a_[i];
            }
            os << "]";
            break;
        case json::value_t::string: os << "\"" << j.escape(j.s_) << "\""; break;
        case json::value_t::number_integer: os << j.i_; break;
        case json::value_t::number_unsigned: os << j.u_; break;
        case json::value_t::number_float: {
            std::ostringstream oss; oss << j.f_; os << oss.str(); break;
        }
        case json::value_t::boolean: os << (j.i_ ? "true" : "false"); break;
    }
    return os;
}

inline json parse_from_stream(std::istream& is) {
    std::string content((std::istreambuf_iterator<char>(is)),
                         std::istreambuf_iterator<char>());
    return json::parse(content);
}

} // namespace nlohmann

#endif // NLOHMANN_JSON_HPP
