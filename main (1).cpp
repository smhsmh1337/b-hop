#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

SKSEPluginInfo(
    .Version = REL::Version{ 1, 0, 0, 0 },
    .Name = "MyBhop"
)

namespace
{
    struct Settings
    {
        float globalSpeedMult = 1.0f;
        float baseSpeedBoost = 1.0f;
        float baseSpeedMult = 1.0f;
        float maxSpeed = 600.0f;
        float minStrafeAngle = 35.0f;
        float maxStrafeAngle = 95.0f;
        float strafeDeadzone = 35.0f;
        float strafeSpeedMult = 0.5f;
        float misstepAllowed = 3.0f;
    } cfg;

    // Простое чтение чисел из плоского .json
    void Read(const std::string& a_text, const std::string& a_key, float& a_value)
    {
        auto pos = a_text.find("\"" + a_key + "\"");
        if (pos == std::string::npos) return;
        pos = a_text.find(':', pos);
        if (pos != std::string::npos) a_value = std::strtof(a_text.c_str() + pos + 1, nullptr);
    }

    void LoadSettings()
    {
        std::ifstream file("Data/SKSE/Plugins/BunnyHopperOfSkyrim.json");
        if (!file) return;
        const std::string text{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
#define READ(name) Read(text, #name, cfg.name)
        READ(globalSpeedMult);
        READ(baseSpeedBoost);
        READ(baseSpeedMult);
        READ(maxSpeed);
        READ(minStrafeAngle);
        READ(maxStrafeAngle);
        READ(strafeDeadzone);
        READ(strafeSpeedMult);
        READ(misstepAllowed);
#undef READ
    }

    float baseSpeed = 100.0f;   // обычный SpeedMult персонажа
    float speed = 100.0f;       // текущий набранный
    int missteps = 0;
    int stillFrames = 0;
    RE::NiPoint3 jumpStart;

    void Apply(RE::PlayerCharacter* a_player)
    {
        auto* av = a_player->AsActorValueOwner();
        av->SetActorValue(RE::ActorValue::kSpeedMult, speed);
        // заставляет игру пересчитать скорость движения
        av->ModActorValue(RE::ActorValue::kCarryWeight, 0.1f);
        av->ModActorValue(RE::ActorValue::kCarryWeight, -0.1f);
    }

    void Add(RE::PlayerCharacter* a_player, float a_bonus)
    {
        const float base = cfg.baseSpeedBoost * cfg.baseSpeedMult * cfg.globalSpeedMult;
        speed = std::min(speed + base + a_bonus, cfg.maxSpeed);
        Apply(a_player);
    }

    void Reset(RE::PlayerCharacter* a_player)
    {
        missteps = 0;
        if (speed != baseSpeed) {
            speed = baseSpeed;
            Apply(a_player);
        }
    }

    // Как в исправленной DLL: любое движение считается стрейфом на 90 градусов
    void Strafe(RE::PlayerCharacter* a_player)
    {
        const auto pos = a_player->GetPosition();
        const float dx = pos.x - jumpStart.x;
        const float dy = pos.y - jumpStart.y;
        constexpr float angle = 90.0f;
        if (dx * dx + dy * dy < 1.0f || angle < cfg.minStrafeAngle) return;
        const float used = std::min(angle, cfg.maxStrafeAngle) - cfg.strafeDeadzone;
        Add(a_player, cfg.strafeSpeedMult * cfg.globalSpeedMult * std::max(used, 0.0f) / 3.0f);
    }

    class AnimSink : public RE::BSTEventSink<RE::BSAnimationGraphEvent>
    {
    public:
        static AnimSink* Get()
        {
            static AnimSink sink;
            return &sink;
        }

        RE::BSEventNotifyControl ProcessEvent(
            const RE::BSAnimationGraphEvent* a_event,
            RE::BSTEventSource<RE::BSAnimationGraphEvent>*) override
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!a_event || !player) return RE::BSEventNotifyControl::kContinue;
            const auto& tag = a_event->tag;

            if (tag == "JumpUp") {
                missteps = 0;
                jumpStart = player->GetPosition();
            } else if (tag == "JumpFall") {
                Add(player, 0.0f);
                Strafe(player);
            } else if (tag == "JumpDown") {
                Strafe(player);
            } else if (tag == "FootLeft" || tag == "FootRight" || tag == "JumpLandEnd") {
                if (++missteps >= static_cast<int>(cfg.misstepAllowed)) Reset(player);
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // Сброс скорости, если игрок остановился
    struct PlayerUpdate
    {
        static void thunk(RE::PlayerCharacter* a_player, float a_delta)
        {
            func(a_player, a_delta);

            static RE::NiPoint3 last;
            const auto pos = a_player->GetPosition();
            const float dx = pos.x - last.x;
            const float dy = pos.y - last.y;
            last = pos;
            stillFrames = (dx * dx + dy * dy < 0.25f) ? stillFrames + 1 : 0;
            if (stillFrames == 20) Reset(a_player);
        }

        static inline REL::Relocation<decltype(thunk)> func;
    };

    void OnMessage(SKSE::MessagingInterface::Message* a_msg)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;

        switch (a_msg->type) {
        case SKSE::MessagingInterface::kPostLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            LoadSettings();
            SKSE::GetTaskInterface()->AddTask([]() {
                auto* p = RE::PlayerCharacter::GetSingleton();
                baseSpeed = p->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeedMult);
                speed = baseSpeed;
                missteps = 0;
                p->AddAnimationGraphEventSink(AnimSink::Get());
            });
            break;
        case SKSE::MessagingInterface::kSaveGame:
            Reset(player);  // чтобы разгон не попал в сохранение
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse);
    REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
    PlayerUpdate::func = vtbl.write_vfunc(0xAD, PlayerUpdate::thunk);
    return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
}
