#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace ols {

class JsonValue {
public:
    enum class Type {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    using ArrayType = std::vector<JsonValue>;
    using ObjectType = std::map<std::string, JsonValue>;

    JsonValue() : type_(Type::Null) {}
    explicit JsonValue(bool b) : type_(Type::Bool), boolVal_(b) {}
    explicit JsonValue(int v) : type_(Type::Number), numVal_(static_cast<double>(v)) {}
    explicit JsonValue(int64_t v) : type_(Type::Number), numVal_(static_cast<double>(v)) {}
    explicit JsonValue(double v) : type_(Type::Number), numVal_(v) {}
    explicit JsonValue(const char* s) : type_(Type::String), strVal_(s ? s : "") {}
    explicit JsonValue(const std::string& s) : type_(Type::String), strVal_(s) {}
    explicit JsonValue(ArrayType arr) : type_(Type::Array), arrVal_(std::move(arr)) {}
    explicit JsonValue(ObjectType obj) : type_(Type::Object), objVal_(std::move(obj)) {}

    static JsonValue MakeObject() { return JsonValue(ObjectType{}); }
    static JsonValue MakeArray() { return JsonValue(ArrayType{}); }

    Type GetType() const { return type_; }
    bool IsNull() const { return type_ == Type::Null; }
    bool IsBool() const { return type_ == Type::Bool; }
    bool IsNumber() const { return type_ == Type::Number; }
    bool IsString() const { return type_ == Type::String; }
    bool IsArray() const { return type_ == Type::Array; }
    bool IsObject() const { return type_ == Type::Object; }

    bool AsBool(bool def = false) const { return type_ == Type::Bool ? boolVal_ : def; }
    double AsNumber(double def = 0.0) const { return type_ == Type::Number ? numVal_ : def; }
    int64_t AsInt64(int64_t def = 0) const { return type_ == Type::Number ? static_cast<int64_t>(numVal_) : def; }
    int AsInt(int def = 0) const { return type_ == Type::Number ? static_cast<int>(numVal_) : def; }
    const std::string& AsString() const {
        static const std::string kEmpty;
        return type_ == Type::String ? strVal_ : kEmpty;
    }
    std::string AsStringOr(const std::string& def) const {
        return type_ == Type::String ? strVal_ : def;
    }
    const ArrayType& AsArray() const {
        static const ArrayType kEmpty;
        return type_ == Type::Array ? arrVal_ : kEmpty;
    }
    ArrayType& MutableArray() {
        if (type_ != Type::Array) {
            type_ = Type::Array;
            arrVal_.clear();
        }
        return arrVal_;
    }
    const ObjectType& AsObject() const {
        static const ObjectType kEmpty;
        return type_ == Type::Object ? objVal_ : kEmpty;
    }
    ObjectType& MutableObject() {
        if (type_ != Type::Object) {
            type_ = Type::Object;
            objVal_.clear();
        }
        return objVal_;
    }

    bool Has(const std::string& key) const {
        if (type_ != Type::Object) return false;
        return objVal_.find(key) != objVal_.end();
    }

    const JsonValue& Get(const std::string& key) const {
        static const JsonValue kNull;
        if (type_ != Type::Object) return kNull;
        auto it = objVal_.find(key);
        return it != objVal_.end() ? it->second : kNull;
    }

    void Set(const std::string& key, const JsonValue& val) {
        MutableObject()[key] = val;
    }

    void Push(const JsonValue& val) {
        MutableArray().push_back(val);
    }

    std::string Dump(bool pretty = false, int indent = 0) const;

    static bool Parse(const std::string& text, JsonValue& out, std::string* outError = nullptr);

private:
    Type type_ = Type::Null;
    bool boolVal_ = false;
    double numVal_ = 0.0;
    std::string strVal_;
    ArrayType arrVal_;
    ObjectType objVal_;
};

} // namespace ols
