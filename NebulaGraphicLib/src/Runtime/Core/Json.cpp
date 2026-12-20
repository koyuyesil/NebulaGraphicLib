#include "Json.h"

#include "../../Engine/Core/Utf8Path.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace NebulaApp
{
    namespace
    {
        const Json& NullJson()
        {
            static const Json null;
            return null;
        }

        void AppendUtf8(std::string& out, uint32_t cp)
        {
            if (cp < 0x80) out += static_cast<char>(cp);
            else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
            else if (cp < 0x10000)
            {
                out += static_cast<char>(0xE0 | (cp >> 12));
                out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            }
            else
            {
                out += static_cast<char>(0xF0 | (cp >> 18));
                out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            }
        }

        class Parser
        {
        public:
            explicit Parser(const std::string& text) : m_text(text) {}

            bool Run(Json& out, std::string* error)
            {
                // UTF-8 BOM atlanır.
                if (m_text.size() >= 3 && static_cast<unsigned char>(m_text[0]) == 0xEF && static_cast<unsigned char>(m_text[1]) == 0xBB &&
                    static_cast<unsigned char>(m_text[2]) == 0xBF) m_pos = 3;
                SkipSpace();
                if (!Value(out, 0)) return Fail(error);
                SkipSpace();
                if (m_pos != m_text.size()) { m_message = "Değerden sonra fazladan karakter"; return Fail(error); }
                return true;
            }

        private:
            static constexpr int MaxDepth = 256;

            bool Fail(std::string* error) const
            {
                if (error)
                {
                    int line = 1, column = 1;
                    for (size_t i = 0; i < m_pos && i < m_text.size(); ++i)
                    {
                        if (m_text[i] == '\n') { ++line; column = 1; }
                        else ++column;
                    }
                    *error = "JSON " + std::to_string(line) + ":" + std::to_string(column) + ": " + m_message;
                }
                return false;
            }

            void SkipSpace()
            {
                while (m_pos < m_text.size())
                {
                    const char c = m_text[m_pos];
                    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++m_pos;
                    else break;
                }
            }

            bool Literal(const char* word)
            {
                size_t i = 0;
                while (word[i])
                {
                    if (m_pos + i >= m_text.size() || m_text[m_pos + i] != word[i]) { m_message = "Geçersiz değer"; return false; }
                    ++i;
                }
                m_pos += i;
                return true;
            }

            bool Value(Json& out, int depth)
            {
                if (depth > MaxDepth) { m_message = "Çok derin iç içe yapı"; return false; }
                if (m_pos >= m_text.size()) { m_message = "Beklenmeyen dosya sonu"; return false; }
                const char c = m_text[m_pos];
                if (c == '{') return ObjectValue(out, depth);
                if (c == '[') return ArrayValue(out, depth);
                if (c == '"') { std::string s; if (!String(s)) return false; out = Json(std::move(s)); return true; }
                if (c == 't') { if (!Literal("true")) return false; out = Json(true); return true; }
                if (c == 'f') { if (!Literal("false")) return false; out = Json(false); return true; }
                if (c == 'n') { if (!Literal("null")) return false; out = Json(); return true; }
                if (c == '-' || (c >= '0' && c <= '9')) return Number(out);
                m_message = std::string("Beklenmeyen karakter '") + c + "'";
                return false;
            }

            bool Number(Json& out)
            {
                const size_t start = m_pos;
                if (m_text[m_pos] == '-') ++m_pos;
                auto digits = [&]() { const size_t s = m_pos; while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') ++m_pos; return m_pos > s; };
                if (!digits()) { m_message = "Sayı bekleniyordu"; return false; }
                if (m_pos < m_text.size() && m_text[m_pos] == '.') { ++m_pos; if (!digits()) { m_message = "Ondalık basamak bekleniyordu"; return false; } }
                if (m_pos < m_text.size() && (m_text[m_pos] == 'e' || m_text[m_pos] == 'E'))
                {
                    ++m_pos;
                    if (m_pos < m_text.size() && (m_text[m_pos] == '+' || m_text[m_pos] == '-')) ++m_pos;
                    if (!digits()) { m_message = "Üs basamağı bekleniyordu"; return false; }
                }
                // strtod yerel ayardan bağımsız olsun diye "C" biçimli sayı zaten '.' kullanır; MSVC strtod "C" yerelinde.
                out = Json(std::strtod(m_text.substr(start, m_pos - start).c_str(), nullptr));
                return true;
            }

            bool Hex4(uint32_t& out)
            {
                if (m_pos + 4 > m_text.size()) { m_message = "Eksik \\u kaçışı"; return false; }
                out = 0;
                for (int i = 0; i < 4; ++i)
                {
                    const char c = m_text[m_pos++];
                    out <<= 4;
                    if (c >= '0' && c <= '9') out |= static_cast<uint32_t>(c - '0');
                    else if (c >= 'a' && c <= 'f') out |= static_cast<uint32_t>(c - 'a' + 10);
                    else if (c >= 'A' && c <= 'F') out |= static_cast<uint32_t>(c - 'A' + 10);
                    else { m_message = "Geçersiz onaltılık basamak"; return false; }
                }
                return true;
            }

            bool String(std::string& out)
            {
                ++m_pos; // "
                while (m_pos < m_text.size())
                {
                    const char c = m_text[m_pos++];
                    if (c == '"') return true;
                    if (static_cast<unsigned char>(c) < 0x20) { m_message = "Dizgide denetim karakteri"; return false; }
                    if (c != '\\') { out += c; continue; }
                    if (m_pos >= m_text.size()) break;
                    const char e = m_text[m_pos++];
                    switch (e)
                    {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u':
                    {
                        uint32_t cp = 0;
                        if (!Hex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF) // vekil çift
                        {
                            uint32_t low = 0;
                            if (m_pos + 2 <= m_text.size() && m_text[m_pos] == '\\' && m_text[m_pos + 1] == 'u')
                            {
                                m_pos += 2;
                                if (!Hex4(low)) return false;
                                if (low >= 0xDC00 && low <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                                else cp = 0xFFFD;
                            }
                            else cp = 0xFFFD;
                        }
                        AppendUtf8(out, cp);
                        break;
                    }
                    default: m_message = "Geçersiz kaçış dizisi"; return false;
                    }
                }
                m_message = "Kapanmamış dizgi";
                return false;
            }

            bool ArrayValue(Json& out, int depth)
            {
                ++m_pos; // [
                out = Json::MakeArray();
                SkipSpace();
                if (m_pos < m_text.size() && m_text[m_pos] == ']') { ++m_pos; return true; }
                for (;;)
                {
                    SkipSpace();
                    Json item;
                    if (!Value(item, depth + 1)) return false;
                    out.Push(std::move(item));
                    SkipSpace();
                    if (m_pos >= m_text.size()) { m_message = "Kapanmamış dizi"; return false; }
                    if (m_text[m_pos] == ',') { ++m_pos; continue; }
                    if (m_text[m_pos] == ']') { ++m_pos; return true; }
                    m_message = "Dizide ',' veya ']' bekleniyordu";
                    return false;
                }
            }

            bool ObjectValue(Json& out, int depth)
            {
                ++m_pos; // {
                out = Json::MakeObject();
                SkipSpace();
                if (m_pos < m_text.size() && m_text[m_pos] == '}') { ++m_pos; return true; }
                for (;;)
                {
                    SkipSpace();
                    if (m_pos >= m_text.size() || m_text[m_pos] != '"') { m_message = "Nesne anahtarı (dizgi) bekleniyordu"; return false; }
                    std::string key;
                    if (!String(key)) return false;
                    SkipSpace();
                    if (m_pos >= m_text.size() || m_text[m_pos] != ':') { m_message = "':' bekleniyordu"; return false; }
                    ++m_pos;
                    SkipSpace();
                    Json value;
                    if (!Value(value, depth + 1)) return false;
                    out.Set(key, std::move(value));
                    SkipSpace();
                    if (m_pos >= m_text.size()) { m_message = "Kapanmamış nesne"; return false; }
                    if (m_text[m_pos] == ',') { ++m_pos; continue; }
                    if (m_text[m_pos] == '}') { ++m_pos; return true; }
                    m_message = "Nesnede ',' veya '}' bekleniyordu";
                    return false;
                }
            }

            const std::string& m_text;
            size_t m_pos = 0;
            std::string m_message;
        };

        void EscapeString(std::string& out, const std::string& s)
        {
            out += '"';
            for (const char c : s)
            {
                switch (c)
                {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20)
                    {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                        out += buf;
                    }
                    else out += c; // UTF-8 baytları olduğu gibi
                }
            }
            out += '"';
        }
    }

    const std::string& Json::AsString() const
    {
        static const std::string empty;
        return m_type == Type::String ? m_string : empty;
    }

    const Json::Array& Json::Items() const
    {
        static const Array empty;
        return m_type == Type::Array ? m_array : empty;
    }

    const Json::Object& Json::Members() const
    {
        static const Object empty;
        return m_type == Type::Object ? m_object : empty;
    }

    const Json& Json::operator[](const std::string& key) const
    {
        if (m_type != Type::Object) return NullJson();
        for (const auto& [k, v] : m_object)
            if (k == key) return v;
        return NullJson();
    }

    bool Json::Has(const std::string& key) const
    {
        if (m_type != Type::Object) return false;
        for (const auto& [k, v] : m_object)
            if (k == key) return true;
        return false;
    }

    Json& Json::Set(const std::string& key, Json value)
    {
        if (m_type != Type::Object) { *this = MakeObject(); }
        for (auto& [k, v] : m_object)
            if (k == key) { v = std::move(value); return v; }
        m_object.emplace_back(key, std::move(value));
        return m_object.back().second;
    }

    Json& Json::Push(Json value)
    {
        if (m_type != Type::Array) { *this = MakeArray(); }
        m_array.push_back(std::move(value));
        return m_array.back();
    }

    bool Json::Parse(const std::string& text, Json& out, std::string* error)
    {
        Parser parser(text);
        Json result;
        if (!parser.Run(result, error)) return false;
        out = std::move(result);
        return true;
    }

    void Json::DumpTo(std::string& out, int indent, int depth) const
    {
        const std::string pad = indent > 0 ? std::string(static_cast<size_t>(indent * (depth + 1)), ' ') : std::string();
        const std::string padEnd = indent > 0 ? std::string(static_cast<size_t>(indent * depth), ' ') : std::string();
        const char* nl = indent > 0 ? "\n" : "";
        switch (m_type)
        {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += m_bool ? "true" : "false"; break;
        case Type::Number:
        {
            if (!std::isfinite(m_number)) { out += "null"; break; }
            char buf[32];
            if (std::fabs(m_number) < 1e15 && m_number == std::floor(m_number)) std::snprintf(buf, sizeof(buf), "%.0f", m_number);
            else
            {
                // Gidiş-dönüşte değeri koruyan en kısa yazım (≤ 17 anlamlı basamak; Jülyen günü gibi büyük sayılarda %.9g
                // dakikaları keser).
                for (int digits = 9; digits <= 17; ++digits)
                {
                    std::snprintf(buf, sizeof(buf), "%.*g", digits, m_number);
                    if (std::strtod(buf, nullptr) == m_number) break;
                }
            }
            out += buf;
            break;
        }
        case Type::String: EscapeString(out, m_string); break;
        case Type::Array:
        {
            if (m_array.empty()) { out += "[]"; break; }
            // Kısa sayı dizileri (renk, vektör) tek satırda.
            bool flat = m_array.size() <= 4;
            for (const Json& j : m_array) flat = flat && j.m_type == Type::Number;
            if (flat)
            {
                out += '[';
                for (size_t i = 0; i < m_array.size(); ++i) { if (i) out += ", "; m_array[i].DumpTo(out, 0, 0); }
                out += ']';
                break;
            }
            out += '[';
            out += nl;
            for (size_t i = 0; i < m_array.size(); ++i)
            {
                out += pad;
                m_array[i].DumpTo(out, indent, depth + 1);
                if (i + 1 < m_array.size()) out += ',';
                out += nl;
            }
            out += padEnd;
            out += ']';
            break;
        }
        case Type::Object:
        {
            if (m_object.empty()) { out += "{}"; break; }
            out += '{';
            out += nl;
            for (size_t i = 0; i < m_object.size(); ++i)
            {
                out += pad;
                EscapeString(out, m_object[i].first);
                out += indent > 0 ? ": " : ":";
                m_object[i].second.DumpTo(out, indent, depth + 1);
                if (i + 1 < m_object.size()) out += ',';
                out += nl;
            }
            out += padEnd;
            out += '}';
            break;
        }
        }
    }

    std::string Json::Dump(int indent) const
    {
        std::string out;
        DumpTo(out, indent, 0);
        if (indent > 0) out += '\n';
        return out;
    }

    bool Json::LoadFile(const std::string& utf8Path, Json& out, std::string* error)
    {
        std::ifstream in(Nebula::Core::Utf8Path(utf8Path), std::ios::binary);
        if (!in) { if (error) *error = "Dosya açılamadı: " + utf8Path; return false; }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        if (!Parse(buffer.str(), out, error)) { if (error) *error = utf8Path + ": " + *error; return false; }
        return true;
    }

    bool Json::SaveFile(const std::string& utf8Path, std::string* error) const
    {
        std::ofstream out(Nebula::Core::Utf8Path(utf8Path), std::ios::binary);
        if (!out) { if (error) *error = "Dosya yazılamadı: " + utf8Path; return false; }
        out << Dump(2);
        return static_cast<bool>(out);
    }

    void ReadColor(const Json& j, float out[4])
    {
        const Json::Array& a = j.Items();
        for (size_t i = 0; i < a.size() && i < 4; ++i) out[i] = static_cast<float>(a[i].AsNumber(out[i]));
    }

    Json ColorToJson(const float c[4])
    {
        Json a = Json::MakeArray();
        for (int i = 0; i < 4; ++i) a.Push(Json(std::round(c[i] * 1000.0) / 1000.0));
        return a;
    }
}
