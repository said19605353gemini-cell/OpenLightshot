#include "json_util.h"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ols {

namespace {

void AppendUtf8Codepoint(uint32_t cp, std::string& out) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

void AppendEscapedString(const std::string& s, std::string& out) {
    static const char kHex[] = "0123456789abcdef";
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                out += "\\u00";
                out.push_back(kHex[(c >> 4) & 0x0F]);
                out.push_back(kHex[c & 0x0F]);
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    out.push_back('"');
}

class JsonParser {
public:
    explicit JsonParser(const std::string& text) : src_(text), pos_(0) {}

    bool ParseRoot(JsonValue& out, std::string* err) {
        SkipWs();
        if (!ParseValue(out, 0)) {
            if (err) *err = err_;
            return false;
        }
        SkipWs();
        if (pos_ != src_.size()) {
            SetError("Unexpected trailing characters");
            if (err) *err = err_;
            return false;
        }
        return true;
    }

private:
    const std::string& src_;
    size_t pos_;
    std::string err_;

    void SetError(const std::string& msg) {
        if (err_.empty()) {
            char buf[64];
            sprintf(buf, " at offset %zu", pos_);
            err_ = msg + buf;
        }
    }

    void SkipWs() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool ParseValue(JsonValue& out, int depth) {
        if (depth > 128) {
            SetError("JSON nesting too deep");
            return false;
        }
        SkipWs();
        if (pos_ >= src_.size()) {
            SetError("Unexpected end of JSON");
            return false;
        }
        char c = src_[pos_];
        if (c == 'n') return ParseNull(out);
        if (c == 't' || c == 'f') return ParseBool(out);
        if (c == '"') {
            std::string s;
            if (!ParseString(s)) return false;
            out = JsonValue(s);
            return true;
        }
        if (c == '[') return ParseArray(out, depth);
        if (c == '{') return ParseObject(out, depth);
        if (c == '-' || (c >= '0' && c <= '9')) return ParseNumber(out);

        SetError("Invalid JSON value");
        return false;
    }

    bool ParseNull(JsonValue& out) {
        if (src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out = JsonValue();
            return true;
        }
        SetError("Expected 'null'");
        return false;
    }

    bool ParseBool(JsonValue& out) {
        if (src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out = JsonValue(true);
            return true;
        }
        if (src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out = JsonValue(false);
            return true;
        }
        SetError("Expected boolean");
        return false;
    }

    bool ParseHex4(uint32_t& outCode) {
        if (pos_ + 4 > src_.size()) {
            SetError("Incomplete \\uXXXX escape");
            return false;
        }
        uint32_t val = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(c - 'A' + 10);
            else {
                SetError("Invalid hex digit in \\u escape");
                return false;
            }
        }
        outCode = val;
        return true;
    }

    bool ParseString(std::string& out) {
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            SetError("Expected '\"'");
            return false;
        }
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            unsigned char c = static_cast<unsigned char>(src_[pos_++]);
            if (c == '"') {
                return true;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    SetError("Unterminated escape sequence");
                    return false;
                }
                char esc = src_[pos_++];
                switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!ParseHex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            uint32_t low = 0;
                            if (!ParseHex4(low)) return false;
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                            }
                        }
                    }
                    AppendUtf8Codepoint(cp, out);
                    break;
                }
                default:
                    SetError("Invalid escape character");
                    return false;
                }
            } else if (c < 0x20) {
                SetError("Unescaped control character in string");
                return false;
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
        SetError("Unterminated string");
        return false;
    }

    bool ParseNumber(JsonValue& out) {
        size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            SetError("Invalid number");
            return false;
        }
        if (src_[pos_] == '0') {
            ++pos_;
        } else {
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                SetError("Invalid fraction in number");
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                SetError("Invalid exponent in number");
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }

        std::string numStr = src_.substr(start, pos_ - start);
        char* endPtr = nullptr;
        double val = std::strtod(numStr.c_str(), &endPtr);
        if (endPtr != numStr.c_str() + numStr.size()) {
            SetError("Failed to parse number");
            return false;
        }
        out = JsonValue(val);
        return true;
    }

    bool ParseArray(JsonValue& out, int depth) {
        ++pos_; // '['
        JsonValue::ArrayType arr;
        SkipWs();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            out = JsonValue(std::move(arr));
            return true;
        }
        while (true) {
            JsonValue elem;
            if (!ParseValue(elem, depth + 1)) return false;
            arr.push_back(std::move(elem));
            SkipWs();
            if (pos_ >= src_.size()) {
                SetError("Unterminated array");
                return false;
            }
            if (src_[pos_] == ']') {
                ++pos_;
                out = JsonValue(std::move(arr));
                return true;
            }
            if (src_[pos_] != ',') {
                SetError("Expected ',' or ']' in array");
                return false;
            }
            ++pos_;
        }
    }

    bool ParseObject(JsonValue& out, int depth) {
        ++pos_; // '{'
        JsonValue::ObjectType obj;
        SkipWs();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            out = JsonValue(std::move(obj));
            return true;
        }
        while (true) {
            SkipWs();
            std::string key;
            if (!ParseString(key)) return false;
            SkipWs();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                SetError("Expected ':' after object key");
                return false;
            }
            ++pos_;
            JsonValue val;
            if (!ParseValue(val, depth + 1)) return false;
            obj[key] = std::move(val);
            SkipWs();
            if (pos_ >= src_.size()) {
                SetError("Unterminated object");
                return false;
            }
            if (src_[pos_] == '}') {
                ++pos_;
                out = JsonValue(std::move(obj));
                return true;
            }
            if (src_[pos_] != ',') {
                SetError("Expected ',' or '}' in object");
                return false;
            }
            ++pos_;
        }
    }
};

void DumpIndent(int indent, std::string& out) {
    out.append(static_cast<size_t>(indent) * 2, ' ');
}

} // namespace

std::string JsonValue::Dump(bool pretty, int indent) const {
    std::string out;
    switch (type_) {
    case Type::Null:
        out = "null";
        break;
    case Type::Bool:
        out = boolVal_ ? "true" : "false";
        break;
    case Type::Number: {
        char buf[64];
        double intPart = 0.0;
        if (std::modf(numVal_, &intPart) == 0.0 && numVal_ >= -9007199254740992.0 && numVal_ <= 9007199254740992.0) {
            sprintf(buf, "%lld", static_cast<long long>(intPart));
        } else {
            sprintf(buf, "%.15g", numVal_);
        }
        out = buf;
        break;
    }
    case Type::String:
        AppendEscapedString(strVal_, out);
        break;
    case Type::Array: {
        if (arrVal_.empty()) {
            out = "[]";
            break;
        }
        out.push_back('[');
        for (size_t i = 0; i < arrVal_.size(); ++i) {
            if (i > 0) out.push_back(',');
            if (pretty) {
                out.push_back('\n');
                DumpIndent(indent + 1, out);
            }
            out += arrVal_[i].Dump(pretty, indent + 1);
        }
        if (pretty) {
            out.push_back('\n');
            DumpIndent(indent, out);
        }
        out.push_back(']');
        break;
    }
    case Type::Object: {
        if (objVal_.empty()) {
            out = "{}";
            break;
        }
        out.push_back('{');
        size_t i = 0;
        for (const auto& kv : objVal_) {
            if (i++ > 0) out.push_back(',');
            if (pretty) {
                out.push_back('\n');
                DumpIndent(indent + 1, out);
            }
            AppendEscapedString(kv.first, out);
            out.push_back(':');
            if (pretty) out.push_back(' ');
            out += kv.second.Dump(pretty, indent + 1);
        }
        if (pretty) {
            out.push_back('\n');
            DumpIndent(indent, out);
        }
        out.push_back('}');
        break;
    }
    }
    return out;
}

bool JsonValue::Parse(const std::string& text, JsonValue& out, std::string* outError) {
    JsonParser parser(text);
    return parser.ParseRoot(out, outError);
}

} // namespace ols
