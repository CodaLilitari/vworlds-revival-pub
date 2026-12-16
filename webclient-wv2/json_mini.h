#pragma once

#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace wv2json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    using Array = std::vector<Value>;
    using Object = std::map<std::string, Value>;

    Value() : type_(Type::Null) {}
    Value(std::nullptr_t) : type_(Type::Null) {}
    Value(bool b) : type_(Type::Bool), bool_val_(b) {}
    Value(int n) : type_(Type::Number), num_val_(static_cast<double>(n)) {}
    Value(long n) : type_(Type::Number), num_val_(static_cast<double>(n)) {}
    Value(long long n) : type_(Type::Number), num_val_(static_cast<double>(n)) {}
    Value(double d) : type_(Type::Number), num_val_(std::isfinite(d) ? d : 0.0) {}
    Value(const char* s) : type_(Type::String), str_val_(s ? s : "") {}
    Value(std::string s) : type_(Type::String), str_val_(std::move(s)) {}
    Value(Array a) : type_(Type::Array), arr_val_(std::move(a)) {}
    Value(Object o) : type_(Type::Object), obj_val_(std::move(o)) {}

    static Value MakeArray() { return Value(Array{}); }
    static Value MakeObject() { return Value(Object{}); }

    Type GetType() const { return type_; }
    bool IsNull() const { return type_ == Type::Null; }
    bool IsBool() const { return type_ == Type::Bool; }
    bool IsNumber() const { return type_ == Type::Number; }
    bool IsString() const { return type_ == Type::String; }
    bool IsArray() const { return type_ == Type::Array; }
    bool IsObject() const { return type_ == Type::Object; }

    bool AsBool(bool def = false) const { return type_ == Type::Bool ? bool_val_ : def; }
    double AsNumber(double def = 0.0) const { return type_ == Type::Number ? num_val_ : def; }
    int AsInt(int def = 0) const { return type_ == Type::Number ? static_cast<int>(num_val_) : def; }
    const std::string& AsString() const {
        static const std::string kEmpty;
        return type_ == Type::String ? str_val_ : kEmpty;
    }
    std::string AsStringOr(const std::string& def) const {
        return type_ == Type::String ? str_val_ : def;
    }
    const Array& AsArray() const {
        static const Array kEmpty;
        return type_ == Type::Array ? arr_val_ : kEmpty;
    }
    Array& MutableArray() {
        if (type_ != Type::Array) {
            type_ = Type::Array;
            arr_val_.clear();
        }
        return arr_val_;
    }
    const Object& AsObject() const {
        static const Object kEmpty;
        return type_ == Type::Object ? obj_val_ : kEmpty;
    }
    Object& MutableObject() {
        if (type_ != Type::Object) {
            type_ = Type::Object;
            obj_val_.clear();
        }
        return obj_val_;
    }

    void Push(Value v) { MutableArray().push_back(std::move(v)); }

    void Set(const std::string& key, Value v) { MutableObject()[key] = std::move(v); }

    bool Has(const std::string& key) const {
        return type_ == Type::Object && obj_val_.find(key) != obj_val_.end();
    }

    const Value& Get(const std::string& key) const {
        static const Value kNull;
        if (type_ != Type::Object) return kNull;
        auto it = obj_val_.find(key);
        return it == obj_val_.end() ? kNull : it->second;
    }

    std::string Dump() const {
        std::string out;
        DumpInto(out);
        return out;
    }

private:
    static void AppendEscaped(std::string& out, const std::string& s) {
        out.push_back('"');
        for (unsigned char c : s) {
            switch (c) {
                case '"':  out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20) {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                        out += buf;
                    } else {
                        out.push_back(static_cast<char>(c));
                    }
                    break;
            }
        }
        out.push_back('"');
    }

    void DumpInto(std::string& out) const {
        switch (type_) {
            case Type::Null:
                out += "null";
                break;
            case Type::Bool:
                out += bool_val_ ? "true" : "false";
                break;
            case Type::Number: {
                if (!std::isfinite(num_val_)) {
                    out += "null";
                } else {
                    int64_t iv = static_cast<int64_t>(num_val_);
                    if (static_cast<double>(iv) == num_val_ && std::abs(num_val_) < 9e15) {
                        out += std::to_string(iv);
                    } else {
                        char buf[64];
                        std::snprintf(buf, sizeof(buf), "%.10g", num_val_);
                        out += buf;
                    }
                }
                break;
            }
            case Type::String:
                AppendEscaped(out, str_val_);
                break;
            case Type::Array:
                out.push_back('[');
                for (size_t i = 0; i < arr_val_.size(); ++i) {
                    if (i > 0) out.push_back(',');
                    arr_val_[i].DumpInto(out);
                }
                out.push_back(']');
                break;
            case Type::Object: {
                out.push_back('{');
                bool first = true;
                for (const auto& kv : obj_val_) {
                    if (!first) out.push_back(',');
                    first = false;
                    AppendEscaped(out, kv.first);
                    out.push_back(':');
                    kv.second.DumpInto(out);
                }
                out.push_back('}');
                break;
            }
        }
    }

    Type type_ = Type::Null;
    bool bool_val_ = false;
    double num_val_ = 0.0;
    std::string str_val_;
    Array arr_val_;
    Object obj_val_;
};

class Parser {
public:
    explicit Parser(const std::string& input) : s_(input), pos_(0) {}

    bool Parse(Value* out) {
        SkipWs();
        if (!ParseValue(out)) return false;
        SkipWs();
        return pos_ == s_.size();
    }

private:
    const std::string& s_;
    size_t pos_;

    void SkipWs() {
        while (pos_ < s_.size() &&
               (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\r' || s_[pos_] == '\n')) {
            ++pos_;
        }
    }

    bool ParseValue(Value* out) {
        SkipWs();
        if (pos_ >= s_.size()) return false;
        char c = s_[pos_];
        if (c == '{') return ParseObject(out);
        if (c == '[') return ParseArray(out);
        if (c == '"') {
            std::string str;
            if (!ParseString(&str)) return false;
            *out = Value(std::move(str));
            return true;
        }
        if (c == 't' && s_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            *out = Value(true);
            return true;
        }
        if (c == 'f' && s_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            *out = Value(false);
            return true;
        }
        if (c == 'n' && s_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            *out = Value(nullptr);
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return ParseNumber(out);
        }
        return false;
    }

    bool ParseString(std::string* out) {
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        out->clear();
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= s_.size()) return false;
                char e = s_[pos_++];
                switch (e) {
                    case '"':  out->push_back('"'); break;
                    case '\\': out->push_back('\\'); break;
                    case '/':  out->push_back('/'); break;
                    case 'b':  out->push_back('\b'); break;
                    case 'f':  out->push_back('\f'); break;
                    case 'n':  out->push_back('\n'); break;
                    case 'r':  out->push_back('\r'); break;
                    case 't':  out->push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > s_.size()) return false;
                        unsigned cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            char h = s_[pos_++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= static_cast<unsigned>(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned>(h - 'A' + 10);
                            else return false;
                        }
                        if (cp < 0x80) {
                            out->push_back(static_cast<char>(cp));
                        } else if (cp < 0x800) {
                            out->push_back(static_cast<char>(0xC0 | (cp >> 6)));
                            out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            out->push_back(static_cast<char>(0xE0 | (cp >> 12)));
                            out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default:
                        return false;
                }
            } else {
                out->push_back(c);
            }
        }
        return false;
    }

    bool ParseNumber(Value* out) {
        size_t start = pos_;
        if (s_[pos_] == '-') ++pos_;
        if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) return false;
        while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) return false;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) return false;
            while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
        }
        double d = std::strtod(s_.substr(start, pos_ - start).c_str(), nullptr);
        *out = Value(d);
        return true;
    }

    bool ParseArray(Value* out) {
        ++pos_;  // '['
        Value arr = Value::MakeArray();
        SkipWs();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            *out = std::move(arr);
            return true;
        }
        while (pos_ < s_.size()) {
            Value elem;
            if (!ParseValue(&elem)) return false;
            arr.Push(std::move(elem));
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < s_.size() && s_[pos_] == ']') {
                ++pos_;
                *out = std::move(arr);
                return true;
            }
            return false;
        }
        return false;
    }

    bool ParseObject(Value* out) {
        ++pos_;  // '{'
        Value obj = Value::MakeObject();
        SkipWs();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            *out = std::move(obj);
            return true;
        }
        while (pos_ < s_.size()) {
            SkipWs();
            std::string key;
            if (!ParseString(&key)) return false;
            SkipWs();
            if (pos_ >= s_.size() || s_[pos_] != ':') return false;
            ++pos_;
            Value val;
            if (!ParseValue(&val)) return false;
            obj.Set(key, std::move(val));
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < s_.size() && s_[pos_] == '}') {
                ++pos_;
                *out = std::move(obj);
                return true;
            }
            return false;
        }
        return false;
    }
};

inline bool Parse(const std::string& input, Value* out) {
    Parser p(input);
    return p.Parse(out);
}

}  // namespace wv2json
