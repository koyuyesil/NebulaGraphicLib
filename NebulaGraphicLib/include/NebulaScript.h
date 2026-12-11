#pragma once

// =====================================================================================================================
// Nebula betik SDK'sı (C++). Oyun kodu bu başlıkla yazılır; düzenleyici "Derle" ile Visual Studio derleyicisi (MSVC)
// betikleri bir DLL'e çevirir ve oyun oynarken yeniden yükler (sıcak yükleme).
//
// Yöntem: yerel (native) betik bileşeni (Hazel "NativeScriptComponent"; Gregory, "Game Engine Architecture", 3. bs.,
// §16.9 "Scripting"). Motor ile betik DLL'i arasındaki sınır C ABI'li bir fonksiyon tablosudur (NebulaHost): betik
// DLL'i motorun hiçbir sembolüne bağlanmaz, yalnızca bu başlığa bağlıdır. Sınırdan yalnızca düz veri geçer
// (std::string, kap veya istisna geçmez); bu yüzden betik ile motorun C++ çalışma zamanı kitaplıkları farklı olabilir.
//
// Kullanım:
//     #include "NebulaScript.h"
//     using namespace Nebula::Scripting;
//
//     class Zipla : public Script
//     {
//     public:
//         void OnUpdate(float dt) override
//         {
//             if (IsKeyPressed(Key::Space)) AddImpulse({ 0.0f, 5.0f, 0.0f }); // N·s
//         }
//     };
//     NEBULA_SCRIPT(Zipla)
//
// Bir nesneye "Betik" bileşeni eklenip sınıf adı seçilince, Oynat sırasında OnCreate (ilk kare), OnUpdate (her kare,
// fizikten önce) ve OnDestroy (Durdur, nesne silinmesi veya yeniden derleme) çağrılır.
// Birimler SI'dır: m, kg, s, N, N·s. Açılar derecedir.
// =====================================================================================================================

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>

#define NEBULA_SCRIPT_API_VERSION 1u

extern "C"
{
    typedef uint32_t NebulaEntity;   // 0 = geçersiz

    struct NebulaVec3
    {
        float x, y, z;
    };

    // Motorun betiğe sunduğu işlevler. context her çağrıda ilk argüman olarak geri verilir.
    struct NebulaHost
    {
        uint32_t apiVersion;
        void* context;

        // Nesneler
        NebulaEntity (*findEntity)(void* context, const char* name);                 // ada göre ilk etkin nesne
        NebulaEntity (*createEntity)(void* context, const char* name, const char* mesh);
        void (*destroyEntity)(void* context, NebulaEntity entity);                   // kare sonunda silinir
        int (*isValid)(void* context, NebulaEntity entity);
        const char* (*getName)(void* context, NebulaEntity entity);                  // bir sonraki çağrıya kadar geçerli
        int (*isActive)(void* context, NebulaEntity entity);
        void (*setActive)(void* context, NebulaEntity entity, int active);

        // Dönüşüm
        NebulaVec3 (*getPosition)(void* context, NebulaEntity entity);               // m
        void (*setPosition)(void* context, NebulaEntity entity, NebulaVec3 value);
        NebulaVec3 (*getRotation)(void* context, NebulaEntity entity);               // derece (Z·Y·X)
        void (*setRotation)(void* context, NebulaEntity entity, NebulaVec3 value);
        NebulaVec3 (*getScale)(void* context, NebulaEntity entity);
        void (*setScale)(void* context, NebulaEntity entity, NebulaVec3 value);

        // Fizik (rijit cisim gerekir; yoksa çağrı etkisizdir)
        int (*hasRigidBody)(void* context, NebulaEntity entity);
        double (*getMass)(void* context, NebulaEntity entity);                       // kg
        NebulaVec3 (*getVelocity)(void* context, NebulaEntity entity);               // m/s
        void (*setVelocity)(void* context, NebulaEntity entity, NebulaVec3 value);
        void (*addForce)(void* context, NebulaEntity entity, NebulaVec3 newtons);   // bu karenin fizik adımlarında sabit
        void (*addImpulse)(void* context, NebulaEntity entity, NebulaVec3 newtonSeconds); // Δv = J / m
        void (*addRigidBody)(void* context, NebulaEntity entity, double mass);       // yoksa ekler (sahne yerçekimiyle)
        void (*addCollider)(void* context, NebulaEntity entity, int shape, float radius); // shape 0: küre, 1: düzlem

        // Görünüm
        void (*setColor)(void* context, NebulaEntity entity, float r, float g, float b);
        void (*setMesh)(void* context, NebulaEntity entity, const char* mesh);

        // Girdi (Windows sanal tuş kodları; bkz. Key)
        int (*isKeyDown)(void* context, int key);
        int (*isKeyPressed)(void* context, int key);                                // bu karede basıldı

        // Zaman, günlük, oyun
        double (*time)(void* context);                                               // Oynat'tan beri geçen süre (s)
        void (*log)(void* context, const char* message);                            // Konsol penceresine yazar
        void (*addScore)(void* context, int points);
        int (*score)(void* context);
    };
}

namespace Nebula::Scripting
{
    // Windows sanal tuş kodları (WinUser.h VK_*). Harfler 'A'..'Z', rakamlar '0'..'9' doğrudan kullanılabilir.
    namespace Key
    {
        constexpr int Space = 0x20, Enter = 0x0D, Escape = 0x1B, Tab = 0x09, Backspace = 0x08;
        constexpr int Left = 0x25, Up = 0x26, Right = 0x27, Down = 0x28;
        constexpr int Shift = 0x10, Control = 0x11, Alt = 0x12;
        constexpr int A = 'A', D = 'D', E = 'E', F = 'F', Q = 'Q', R = 'R', S = 'S', W = 'W';
    }

    struct Vec3
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        Vec3() = default;
        Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
        Vec3(NebulaVec3 v) : x(v.x), y(v.y), z(v.z) {}
        operator NebulaVec3() const { return { x, y, z }; }
        Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
        Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
        Vec3 operator*(float s) const { return { x * s, y * s, z * s }; }
        Vec3 operator/(float s) const { return { x / s, y / s, z / s }; }
        Vec3 operator-() const { return { -x, -y, -z }; }
        Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
        Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
        Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
        float Dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
        Vec3 Cross(const Vec3& o) const { return { y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x }; }
        float Length() const { return std::sqrt(x * x + y * y + z * z); }
        Vec3 Normalized() const { const float l = Length(); return l > 0.0f ? *this / l : Vec3{}; }
    };

    // Bir nesneye kolay erişim (betik başka nesneleri de yönetebilir).
    class EntityRef
    {
    public:
        EntityRef() = default;
        EntityRef(const NebulaHost* host, NebulaEntity id) : m_host(host), m_id(id) {}

        bool Valid() const { return m_host && m_id && m_host->isValid(m_host->context, m_id); }
        explicit operator bool() const { return Valid(); }
        NebulaEntity Id() const { return m_id; }
        const char* Name() const { return m_host->getName(m_host->context, m_id); }
        bool Active() const { return m_host->isActive(m_host->context, m_id) != 0; }
        void SetActive(bool active) const { m_host->setActive(m_host->context, m_id, active ? 1 : 0); }
        void Destroy() const { m_host->destroyEntity(m_host->context, m_id); }

        Vec3 Position() const { return m_host->getPosition(m_host->context, m_id); }
        void SetPosition(const Vec3& p) const { m_host->setPosition(m_host->context, m_id, p); }
        Vec3 Rotation() const { return m_host->getRotation(m_host->context, m_id); }
        void SetRotation(const Vec3& r) const { m_host->setRotation(m_host->context, m_id, r); }
        Vec3 Scale() const { return m_host->getScale(m_host->context, m_id); }
        void SetScale(const Vec3& s) const { m_host->setScale(m_host->context, m_id, s); }

        bool HasRigidBody() const { return m_host->hasRigidBody(m_host->context, m_id) != 0; }
        double Mass() const { return m_host->getMass(m_host->context, m_id); }
        Vec3 Velocity() const { return m_host->getVelocity(m_host->context, m_id); }
        void SetVelocity(const Vec3& v) const { m_host->setVelocity(m_host->context, m_id, v); }
        void AddForce(const Vec3& f) const { m_host->addForce(m_host->context, m_id, f); }
        void AddImpulse(const Vec3& j) const { m_host->addImpulse(m_host->context, m_id, j); }
        void AddRigidBody(double mass) const { m_host->addRigidBody(m_host->context, m_id, mass); }
        // Küre çarpıştırıcı; yerel yarıçap (Ico Sphere mesh'i için 1). Dünya yarıçapı = radius × ölçek.
        void AddSphereCollider(float radius = 1.0f) const { m_host->addCollider(m_host->context, m_id, 0, radius); }

        void SetColor(float r, float g, float b) const { m_host->setColor(m_host->context, m_id, r, g, b); }
        void SetMesh(const char* mesh) const { m_host->setMesh(m_host->context, m_id, mesh); }

    private:
        const NebulaHost* m_host = nullptr;
        NebulaEntity m_id = 0;
    };

    // Tüm betiklerin taban sınıfı. Kendi nesnesine kısa yollar (Position, AddForce...) ve motor işlevleri sunar.
    class Script
    {
    public:
        virtual ~Script() = default;
        virtual void OnCreate() {}
        virtual void OnUpdate(float deltaSeconds) { (void)deltaSeconds; }
        virtual void OnDestroy() {}

        // ---- Kendi nesnesi ----
        EntityRef Self() const { return { m_host, m_self }; }
        Vec3 Position() const { return Self().Position(); }
        void SetPosition(const Vec3& p) const { Self().SetPosition(p); }
        Vec3 Rotation() const { return Self().Rotation(); }
        void SetRotation(const Vec3& r) const { Self().SetRotation(r); }
        Vec3 Scale() const { return Self().Scale(); }
        void SetScale(const Vec3& s) const { Self().SetScale(s); }
        Vec3 Velocity() const { return Self().Velocity(); }
        void SetVelocity(const Vec3& v) const { Self().SetVelocity(v); }
        void AddForce(const Vec3& f) const { Self().AddForce(f); }
        void AddImpulse(const Vec3& j) const { Self().AddImpulse(j); }
        double Mass() const { return Self().Mass(); }
        void SetColor(float r, float g, float b) const { Self().SetColor(r, g, b); }

        // ---- Sahne ----
        EntityRef Find(const char* name) const { return { m_host, m_host->findEntity(m_host->context, name) }; }
        EntityRef Create(const char* name, const char* mesh = "Ico Sphere") const
        {
            return { m_host, m_host->createEntity(m_host->context, name, mesh) };
        }

        // ---- Girdi, zaman, günlük, oyun ----
        bool IsKeyDown(int key) const { return m_host->isKeyDown(m_host->context, key) != 0; }
        bool IsKeyPressed(int key) const { return m_host->isKeyPressed(m_host->context, key) != 0; }
        double Time() const { return m_host->time(m_host->context); }
        void AddScore(int points) const { m_host->addScore(m_host->context, points); }
        int Score() const { return m_host->score(m_host->context); }
        void Log(const char* format, ...) const
        {
            char buffer[512];
            va_list args;
            va_start(args, format);
            std::vsnprintf(buffer, sizeof(buffer), format, args);
            va_end(args);
            m_host->log(m_host->context, buffer);
        }

        // Motor tarafından OnCreate'ten önce yazılır.
        const NebulaHost* m_host = nullptr;
        NebulaEntity m_self = 0;
    };

    // DLL içindeki sınıf kaydı (her betik dosyası NEBULA_SCRIPT ile ekler).
    struct ScriptClass
    {
        const char* name;
        Script* (*create)();
    };

    struct ScriptRegistry
    {
        static constexpr int Capacity = 256;
        ScriptClass classes[Capacity];
        int count = 0;
        bool Add(const char* name, Script* (*create)())
        {
            if (count < Capacity) classes[count++] = { name, create };
            return true;
        }
        static ScriptRegistry& Get()
        {
            static ScriptRegistry registry;
            return registry;
        }
    };
}

#define NEBULA_SCRIPT_CONCAT_(a, b) a##b
#define NEBULA_SCRIPT_CONCAT(a, b) NEBULA_SCRIPT_CONCAT_(a, b)
// Sınıfı düzenleyiciye tanıtır (dosya kapsamında, sınıf tanımından sonra).
#define NEBULA_SCRIPT(ClassName)                                                                                       \
    static const bool NEBULA_SCRIPT_CONCAT(nebulaScriptRegistered_, ClassName) =                                       \
        ::Nebula::Scripting::ScriptRegistry::Get().Add(#ClassName, []() -> ::Nebula::Scripting::Script* { return new ClassName(); });

// DLL'in dışa aktardığı işlevler: derleyici bunları üretilen tek bir kaynak dosyasında tanımlar
// (NEBULA_SCRIPT_MODULE_IMPLEMENTATION). Motor yalnızca bu adlarla DLL'e erişir.
#if defined(NEBULA_SCRIPT_MODULE_IMPLEMENTATION)
extern "C"
{
    __declspec(dllexport) uint32_t NebulaScript_ApiVersion() { return NEBULA_SCRIPT_API_VERSION; }
    __declspec(dllexport) int NebulaScript_ClassCount() { return ::Nebula::Scripting::ScriptRegistry::Get().count; }
    __declspec(dllexport) const char* NebulaScript_ClassName(int index)
    {
        auto& r = ::Nebula::Scripting::ScriptRegistry::Get();
        return index >= 0 && index < r.count ? r.classes[index].name : nullptr;
    }
    __declspec(dllexport) ::Nebula::Scripting::Script* NebulaScript_Create(int index)
    {
        auto& r = ::Nebula::Scripting::ScriptRegistry::Get();
        return index >= 0 && index < r.count ? r.classes[index].create() : nullptr;
    }
    __declspec(dllexport) void NebulaScript_Destroy(::Nebula::Scripting::Script* script) { delete script; }
}
#endif
