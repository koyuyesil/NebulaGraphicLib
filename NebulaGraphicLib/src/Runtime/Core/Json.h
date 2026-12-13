#pragma once

// Küçük JSON (RFC 8259) değeri, ayrıştırıcı ve biçimli yazıcı. Proje (game.json) ve oyuncu ayarları için.
// Ayrıştırıcı özyinelemeli inişlidir; dizgiler UTF-8 tutulur (\uXXXX kaçışları, vekil çiftler dahil, UTF-8'e çevrilir).
// Nesne anahtarlarının sırası korunur (dosyalar okunaklı kalsın diye).

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace NebulaApp
{
    class Json
    {
    public:
        enum class Type { Null, Bool, Number, String, Array, Object };
        using Array = std::vector<Json>;
        using Object = std::vector<std::pair<std::string, Json>>;

        Json() = default;
        Json(std::nullptr_t) {}
        Json(bool b) : m_type(Type::Bool), m_bool(b) {}
        Json(double n) : m_type(Type::Number), m_number(n) {}
        Json(float n) : Json(static_cast<double>(n)) {}
        Json(int n) : Json(static_cast<double>(n)) {}
        Json(uint32_t n) : Json(static_cast<double>(n)) {}
        Json(const char* s) : m_type(Type::String), m_string(s) {}
        Json(std::string s) : m_type(Type::String), m_string(std::move(s)) {}
        static Json MakeArray() { Json j; j.m_type = Type::Array; return j; }
        static Json MakeObject() { Json j; j.m_type = Type::Object; return j; }

        Type GetType() const { return m_type; }
        bool IsNull() const { return m_type == Type::Null; }
        bool IsObject() const { return m_type == Type::Object; }
        bool IsArray() const { return m_type == Type::Array; }

        // Tür uymazsa varsayılan döner.
        bool AsBool(bool fallback = false) const { return m_type == Type::Bool ? m_bool : fallback; }
        double AsNumber(double fallback = 0.0) const { return m_type == Type::Number ? m_number : fallback; }
        const std::string& AsString() const;
        std::string AsString(const std::string& fallback) const { return m_type == Type::String ? m_string : fallback; }
        const Array& Items() const;
        const Object& Members() const;

        // Nesne üyesi (yoksa Null).
        const Json& operator[](const std::string& key) const;
        bool Has(const std::string& key) const;
        // Nesneye üye ekler/değiştirir; tür Null ise nesneye dönüşür.
        Json& Set(const std::string& key, Json value);
        // Diziye ekler; tür Null ise diziye dönüşür.
        Json& Push(Json value);

        // Ayrıştırma: hata varsa false ve error'da satır/sütun.
        static bool Parse(const std::string& text, Json& out, std::string* error);
        std::string Dump(int indent = 2) const;

        static bool LoadFile(const std::string& utf8Path, Json& out, std::string* error);
        bool SaveFile(const std::string& utf8Path, std::string* error) const;

    private:
        void DumpTo(std::string& out, int indent, int depth) const;

        Type m_type = Type::Null;
        bool m_bool = false;
        double m_number = 0.0;
        std::string m_string;
        Array m_array;
        Object m_object;
    };

    // Renk dizisi [r, g, b, a] okuma/yazma yardımcıları.
    void ReadColor(const Json& j, float out[4]);
    Json ColorToJson(const float c[4]);
}
