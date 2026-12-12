#include "NebulaScript.h"

using namespace Nebula::Scripting;

// xzc: bir nesneye "Betik" bileşeniyle eklenir; Oynat sırasında çalışır.
class xzc : public Script
{
public:
    // İlk karede bir kez.
    void OnCreate() override
    {
        Log("%s başladı", Self().Name());
    }

    // Her karede, fizikten önce. dt: saniye.
    void OnUpdate(float dt) override
    {
        (void)dt;
        // Örnek: Boşluk tuşunda yukarı dürtü (rijit cisim gerekir), J = m Δv
        if (IsKeyPressed(Key::Space)) AddImpulse({ 0.0f, 4.0f, 0.0f });
    }

    // Durdur'da, nesne silinince veya yeniden derlemede.
    void OnDestroy() override {}
};
NEBULA_SCRIPT(xzc)
