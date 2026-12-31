#define NOMINMAX
#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>
#include "SKSEMenuFramework.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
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
        float minStrafeAngle = 15.0f;
        float maxStrafeAngle = 95.0f;
        float strafeDeadzone = 15.0f;
        float strafeSpeedMult = 0.5f;
        float minHeightLaunch = 140.0f;  // с какой высоты падения есть буст
        float heightLaunchMult = 0.2f;   // скорость за единицу высоты
        float launchWindow = 0.4f;       // секунд после приземления на прыжок
        float crouchSpeedBoost = 32.0f;    // бонус за приземление в приседе
        float crouchBoostMult = 1.0f;
        float crouchBoostCooldown = 0.0f;  // минимум прыжков между бонусами
        float jumpWindowMs = 75.0f;  // окно на следующий прыжок после приземления
        float recoveryMult = 1.4f;     // recovery = jumpWindowMs * recoveryMult
        float recoveryPenalty = 0.2f;  // какую долю скорости отнять
        float showTiming = 1.0f;     // показывать своё время на экране
    } cfg;

    enum class Type { Float, Int, Bool };

    struct Entry
    {
        const char* key;
        float* value;
        Type type;
    };

    // Все настройки: имена те же, что в .json
    const Entry entries[] = {
        { "globalSpeedMult", &cfg.globalSpeedMult, Type::Float },
        { "maxSpeed", &cfg.maxSpeed, Type::Float },
        { "baseSpeedBoost", &cfg.baseSpeedBoost, Type::Float },
        { "baseSpeedMult", &cfg.baseSpeedMult, Type::Float },
        { "minStrafeAngle", &cfg.minStrafeAngle, Type::Float },
        { "maxStrafeAngle", &cfg.maxStrafeAngle, Type::Float },
        { "strafeDeadzone", &cfg.strafeDeadzone, Type::Float },
        { "strafeSpeedMult", &cfg.strafeSpeedMult, Type::Float },
        { "minHeightLaunch", &cfg.minHeightLaunch, Type::Float },
        { "heightLaunchMult", &cfg.heightLaunchMult, Type::Float },
        { "launchWindow", &cfg.launchWindow, Type::Float },
        { "jumpWindowMs", &cfg.jumpWindowMs, Type::Float },
        { "recoveryMult", &cfg.recoveryMult, Type::Float },
        { "recoveryPenalty", &cfg.recoveryPenalty, Type::Float },
        { "showTiming", &cfg.showTiming, Type::Bool },
        { "crouchSpeedBoost", &cfg.crouchSpeedBoost, Type::Float },
        { "crouchBoostMult", &cfg.crouchBoostMult, Type::Float },
        { "crouchBoostCooldown", &cfg.crouchBoostCooldown, Type::Int },
    };

    constexpr auto kSettingsPath = "Data/SKSE/Plugins/MyBhop.json";

    void LoadSettings()
    {
        std::ifstream file(kSettingsPath);
        if (!file) return;
        const std::string text{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
        for (const auto& e : entries) {
            auto pos = text.find("\"" + std::string(e.key) + "\"");
            if (pos == std::string::npos) continue;
            pos = text.find(':', pos);
            if (pos == std::string::npos) continue;
            pos = text.find_first_not_of(" \t\r\n", pos + 1);
            if (pos == std::string::npos) continue;
            if (text.compare(pos, 4, "true") == 0) *e.value = 1.0f;
            else if (text.compare(pos, 5, "false") == 0) *e.value = 0.0f;
            else *e.value = std::strtof(text.c_str() + pos, nullptr);
        }
    }

    bool SaveSettings()
    {
        std::ofstream file(kSettingsPath);
        if (!file) return false;
        file << "{\n";
        const char* separator = "";
        for (const auto& e : entries) {
            file << separator << "  \"" << e.key << "\": ";
            if (e.type == Type::Bool) file << (*e.value != 0.0f ? "true" : "false");
            else if (e.type == Type::Int) file << static_cast<int>(*e.value);
            else file << *e.value;
            separator = ",\n";
        }
        file << "\n}\n";
        return static_cast<bool>(file);
    }

    // ---- страница настроек в SKSE Menu Framework ----

    void Slider(const char* a_label, float& a_value, float a_min, float a_max)
    {
        ImGuiMCP::SliderFloat(a_label, &a_value, a_min, a_max);
    }

    void __stdcall RenderMenu()
    {
        ImGuiMCP::Text("Speed");
        Slider("Max speed", cfg.maxSpeed, 100.0f, 1500.0f);
        Slider("Global multiplier", cfg.globalSpeedMult, 0.0f, 5.0f);
        Slider("Speed per jump", cfg.baseSpeedBoost, 0.0f, 20.0f);
        Slider("Speed per jump multiplier", cfg.baseSpeedMult, 0.0f, 5.0f);

        ImGuiMCP::Separator();
        ImGuiMCP::Text("Mouse strafe");
        Slider("Strafe strength", cfg.strafeSpeedMult, 0.0f, 3.0f);
        Slider("Min angle", cfg.minStrafeAngle, 0.0f, 90.0f);
        Slider("Max angle", cfg.maxStrafeAngle, 30.0f, 180.0f);
        Slider("Deadzone", cfg.strafeDeadzone, 0.0f, 90.0f);

        ImGuiMCP::Separator();
        ImGuiMCP::Text("Timing");
        Slider("Jump window, ms", cfg.jumpWindowMs, 30.0f, 500.0f);
        Slider("Recovery multiplier", cfg.recoveryMult, 1.0f, 3.0f);
        Slider("Recovery penalty (0.2 = 20%)", cfg.recoveryPenalty, 0.0f, 1.0f);
        bool show = cfg.showTiming != 0.0f;
        if (ImGuiMCP::Checkbox("Show timing", &show)) cfg.showTiming = show ? 1.0f : 0.0f;

        ImGuiMCP::Separator();
        ImGuiMCP::Text("Fall boost");
        Slider("Min fall height", cfg.minHeightLaunch, 0.0f, 1000.0f);
        Slider("Fall boost strength", cfg.heightLaunchMult, 0.0f, 2.0f);
        Slider("Time to jump, seconds", cfg.launchWindow, 0.05f, 2.0f);

        ImGuiMCP::Separator();
        ImGuiMCP::Text("Crouch boost");
        Slider("Crouch bonus", cfg.crouchSpeedBoost, 0.0f, 100.0f);
        Slider("Crouch multiplier", cfg.crouchBoostMult, 0.0f, 5.0f);
        Slider("Crouch cooldown, jumps", cfg.crouchBoostCooldown, 0.0f, 20.0f);

        ImGuiMCP::Separator();
        if (ImGuiMCP::Button("Save")) SaveSettings();
        if (ImGuiMCP::Button("Reload from file")) LoadSettings();
        if (ImGuiMCP::Button("Defaults")) cfg = Settings{};
    }

    void RegisterMenu()
    {
        if (!SKSEMenuFramework::IsInstalled()) return;
        SKSEMenuFramework::SetSection("My Bhop");
        SKSEMenuFramework::AddSectionItem("Settings", RenderMenu);
    }

    float baseSpeed = 100.0f;   // обычный SpeedMult персонажа
    float speed = 100.0f;       // текущий набранный
    int stillFrames = 0;
    RE::NiPoint3 jumpStart;
    float pendingBoost = 0.0f;  // буст, ждущий следующего прыжка
    float launchTimer = 0.0f;   // сколько ещё секунд он доступен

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
        if (speed != baseSpeed) {
            speed = baseSpeed;
            Apply(a_player);
        }
    }

    bool waitingJump = false;  // приземлились и ждём следующий прыжок
    float groundTime = 0.0f;   // секунд на земле после приземления
    float takeoffGrace = 0.0f; // время на отрыв от земли после нажатия прыжка

    float RecoveryMs()
    {
        return cfg.jumpWindowMs * std::max(cfg.recoveryMult, 1.0f);
    }

    void TrackTiming(RE::PlayerCharacter* a_player, float a_delta)
    {
        static bool wasInAir = false;
        auto* controller = a_player->GetCharController();
        if (!controller) return;
        const auto state = controller->context.currentState;
        const bool inAir = state == RE::hkpCharacterStateType::kInAir ||
                           state == RE::hkpCharacterStateType::kJumping;

        if (inAir) {
            waitingJump = false;
            groundTime = 0.0f;
            takeoffGrace = 0.0f;
        } else {
            if (wasInAir) {
                waitingJump = true;
                groundTime = 0.0f;
            } else {
                groundTime += a_delta;
            }
            takeoffGrace = std::max(takeoffGrace - a_delta, 0.0f);

            // Не зависит от событий анимации: долго на земле = разгона нет
            if (takeoffGrace == 0.0f && speed > baseSpeed &&
                groundTime * 1000.0f > RecoveryMs()) {
                Reset(a_player);
                if (cfg.showTiming != 0.0f) RE::DebugNotification("Bhop: reset");
            }
            if (groundTime > RecoveryMs() / 1000.0f + 0.5f) waitingJump = false;
        }
        wasInAir = inAir;
    }

    // Проверяет тайминг в момент прыжка
    void CheckTiming(RE::PlayerCharacter* a_player)
    {
        if (!waitingJump) return;
        waitingJump = false;
        const float ms = groundTime * 1000.0f;
        const char* result = " - OK";

        if (ms > RecoveryMs()) {
            result = " - late";  // скорость уже сброшена
        } else if (ms > cfg.jumpWindowMs) {
            result = " - recovery";
            // штраф, но не ниже обычной скорости персонажа
            speed = std::max(speed * (1.0f - cfg.recoveryPenalty), baseSpeed);
            Apply(a_player);
        }

        if (cfg.showTiming == 0.0f) return;
        const std::string text = "Bhop: " + std::to_string(static_cast<int>(ms)) + " ms" + result;
        RE::DebugNotification(text.c_str());
    }

    // Запоминает высоту падения; буст выдаётся только следующим прыжком вовремя
    void TrackFall(RE::PlayerCharacter* a_player, float a_delta)
    {
        static bool wasInAir = false;
        static float peak = 0.0f;

        auto* controller = a_player->GetCharController();
        if (!controller) return;
        const auto state = controller->context.currentState;
        const bool inAir = state == RE::hkpCharacterStateType::kInAir ||
                           state == RE::hkpCharacterStateType::kJumping;
        const float z = a_player->GetPositionZ();

        if (inAir) {
            peak = wasInAir ? std::max(peak, z) : z;
        } else if (wasInAir && state == RE::hkpCharacterStateType::kOnGround) {
            const float drop = peak - z;
            if (drop >= cfg.minHeightLaunch) {
                pendingBoost = drop * cfg.heightLaunchMult * cfg.globalSpeedMult;
                launchTimer = cfg.launchWindow;
            }
        } else if (launchTimer > 0.0f) {
            launchTimer -= a_delta;
            if (launchTimer <= 0.0f) pendingBoost = 0.0f;
        }
        wasInAir = inAir;
    }

    int crouchWait = 0;  // сколько прыжков осталось ждать

    void CrouchBonus(RE::PlayerCharacter* a_player)
    {
        if (crouchWait > 0) --crouchWait;
        if (crouchWait > 0 || !a_player->IsSneaking()) return;
        Add(a_player, cfg.crouchSpeedBoost * cfg.crouchBoostMult * cfg.globalSpeedMult);
        crouchWait = static_cast<int>(cfg.crouchBoostCooldown);
    }

    float swing = 0.0f;  // текущий поворот в одну сторону, радианы

    // Выдаёт бонус за законченный стрейф
    void FinishStrafe(RE::PlayerCharacter* a_player)
    {
        const float angle = std::abs(swing) * 57.29578f;
        swing = 0.0f;
        const auto pos = a_player->GetPosition();
        const float dx = pos.x - jumpStart.x;
        const float dy = pos.y - jumpStart.y;
        if (dx * dx + dy * dy < 1.0f || angle < cfg.minStrafeAngle) return;
        const float used = std::max(std::min(angle, cfg.maxStrafeAngle) - cfg.strafeDeadzone, 0.0f);
        const float bonus = cfg.strafeSpeedMult * cfg.globalSpeedMult * used / 3.0f;
        speed = std::min(speed + bonus, cfg.maxSpeed);
        Apply(a_player);
    }

    // Следит за мышью в воздухе: смена направления начинает новый стрейф
    void TrackMouse(RE::PlayerCharacter* a_player)
    {
        static float lastYaw = 0.0f;
        const float yaw = a_player->data.angle.z;
        const float turn = std::remainder(yaw - lastYaw, 6.2831853f);
        lastYaw = yaw;

        auto* controller = a_player->GetCharController();
        if (!controller) return;
        const auto state = controller->context.currentState;
        if (state != RE::hkpCharacterStateType::kInAir &&
            state != RE::hkpCharacterStateType::kJumping) {
            if (swing != 0.0f) FinishStrafe(a_player);
            return;
        }

        if (turn * swing < 0.0f) {
            if (std::abs(turn) < 0.008f) return;  // мелкое дрожание мыши
            FinishStrafe(a_player);
        }
        swing += turn;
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
                CheckTiming(player);
                takeoffGrace = 0.4f;
                jumpStart = player->GetPosition();
                swing = 0.0f;
                if (launchTimer > 0.0f && pendingBoost > 0.0f) {
                    Add(player, pendingBoost);
                }
                pendingBoost = 0.0f;
                launchTimer = 0.0f;
            } else if (tag == "JumpFall") {
                Add(player, 0.0f);
            } else if (tag == "JumpDown") {
                CrouchBonus(player);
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
            TrackMouse(a_player);
            TrackTiming(a_player, a_delta);
            TrackFall(a_player, a_delta);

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
        // все плагины уже загружены, можно подключаться к меню
        if (a_msg->type == SKSE::MessagingInterface::kPostLoad) {
            RegisterMenu();
            return;
        }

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
                pendingBoost = 0.0f;
                launchTimer = 0.0f;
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
    LoadSettings();
    REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
    PlayerUpdate::func = vtbl.write_vfunc(0xAD, PlayerUpdate::thunk);
    return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
}
