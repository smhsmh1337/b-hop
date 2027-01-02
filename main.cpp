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
        float jumpPenalty = 20.0f;    // % скорости за опоздание, один раз
        float groundFriction = 3.0f;  // как быстро гаснет разгон на земле
        float showHud = 1.0f;
        float hudX = 30.0f, hudY = 200.0f;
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
        { "minStrafeAngle", &cfg.minStrafeAngle, Type::Float },
        { "maxStrafeAngle", &cfg.maxStrafeAngle, Type::Float },
        { "strafeDeadzone", &cfg.strafeDeadzone, Type::Float },
        { "strafeSpeedMult", &cfg.strafeSpeedMult, Type::Float },
        { "minHeightLaunch", &cfg.minHeightLaunch, Type::Float },
        { "heightLaunchMult", &cfg.heightLaunchMult, Type::Float },
        { "launchWindow", &cfg.launchWindow, Type::Float },
        { "jumpWindowMs", &cfg.jumpWindowMs, Type::Float },
        { "jumpPenalty", &cfg.jumpPenalty, Type::Float },
        { "groundFriction", &cfg.groundFriction, Type::Float },
        { "showHud", &cfg.showHud, Type::Bool },
        { "hudX", &cfg.hudX, Type::Float },
        { "hudY", &cfg.hudY, Type::Float },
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

    bool ready = false;        // логика работает только в загруженной игре
    float initDelay = 0.0f;    // > 0: ждём перед запуском после загрузки

    // ---- данные для HUD ----
    float hudSpeed = 100.0f;
    float lastJumpMs = 0.0f;
    float debugReal = 0.0f;  // настоящая скорость по смещению персонажа
    float debugCtrl = 0.0f;  // скорость, которую сообщает контроллер

    void __stdcall RenderHud()
    {
        if (!ready || cfg.showHud == 0.0f || SKSEMenuFramework::IsAnyBlockingWindowOpened()) return;
        auto* ui = RE::UI::GetSingleton();
        if (!ui || ui->IsMenuOpen(RE::MainMenu::MENU_NAME)) return;
        const std::string text = "Speed: " + std::to_string(static_cast<int>(hudSpeed)) +
            "   Jump: " + std::to_string(static_cast<int>(lastJumpMs)) + " ms";
        ImGuiMCP::ImDrawListManager::AddText(ImGuiMCP::GetForegroundDrawList(),
            ImGuiMCP::ImVec2{ cfg.hudX, cfg.hudY }, 0xFFFFFFFF, text.c_str());

        const std::string debug = "Air  real: " + std::to_string(static_cast<int>(debugReal)) +
            "   ctrl: " + std::to_string(static_cast<int>(debugCtrl * 100.0f));
        ImGuiMCP::ImDrawListManager::AddText(ImGuiMCP::GetForegroundDrawList(),
            ImGuiMCP::ImVec2{ cfg.hudX, cfg.hudY + 20.0f }, 0xFFFFFFFF, debug.c_str());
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

        ImGuiMCP::Separator();
        ImGuiMCP::Text("Mouse strafe");
        Slider("Strafe strength", cfg.strafeSpeedMult, 0.0f, 3.0f);
        Slider("Min angle", cfg.minStrafeAngle, 0.0f, 90.0f);
        Slider("Max angle", cfg.maxStrafeAngle, 30.0f, 180.0f);
        Slider("Deadzone", cfg.strafeDeadzone, 0.0f, 90.0f);

        ImGuiMCP::Separator();
        ImGuiMCP::Text("Timing");
        Slider("Jump window, ms", cfg.jumpWindowMs, 30.0f, 500.0f);
        Slider("Late jump penalty, %", cfg.jumpPenalty, 0.0f, 100.0f);
        Slider("Ground friction", cfg.groundFriction, 0.5f, 15.0f);
        bool show = cfg.showHud != 0.0f;
        if (ImGuiMCP::Checkbox("Show HUD", &show)) cfg.showHud = show ? 1.0f : 0.0f;
        Slider("HUD X", cfg.hudX, 0.0f, 3000.0f);
        Slider("HUD Y", cfg.hudY, 0.0f, 2000.0f);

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
        SKSEMenuFramework::AddHudElement(RenderHud);
    }

    float baseSpeed = 100.0f;   // обычный SpeedMult персонажа
    float speed = 100.0f;       // текущий набранный
    int stillFrames = 0;
    RE::NiPoint3 jumpStart;
    bool wasInAir = false;      // для расчёта высоты падения
    float peak = 0.0f;
    float pendingBoost = 0.0f;  // буст, ждущий следующего прыжка
    float launchTimer = 0.0f;   // сколько ещё секунд он доступен

    float written = 0.0f;  // последнее значение, переданное игре

    void Apply(RE::PlayerCharacter* a_player)
    {
        hudSpeed = speed;
        // изменения меньше 1 не отправляем; возврат к обычной скорости - всегда
        if (speed != baseSpeed && std::abs(speed - written) < 1.0f) return;
        written = speed;
        auto* av = a_player->AsActorValueOwner();
        av->SetActorValue(RE::ActorValue::kSpeedMult, speed);
        // заставляет игру пересчитать скорость движения
        av->ModActorValue(RE::ActorValue::kCarryWeight, 0.1f);
        av->ModActorValue(RE::ActorValue::kCarryWeight, -0.1f);
    }

    void Add(RE::PlayerCharacter* a_player, float a_bonus)
    {
        speed = std::min(speed + a_bonus, cfg.maxSpeed);
        Apply(a_player);
    }

    void Reset(RE::PlayerCharacter* a_player)
    {
        if (speed != baseSpeed) {
            speed = baseSpeed;
            Apply(a_player);
        }
    }

    bool waitingJump = false;  // были в воздухе, ждём следующий прыжок
    float groundTime = 0.0f;   // секунд на земле
    float applyTimer = 0.0f;
    bool penaltyDone = false;

    // Как в Quake: после окна разгон плавно гаснет, прыжок сохраняет остаток
    void TrackGround(RE::PlayerCharacter* a_player, float a_delta, bool a_inAir)
    {
        if (a_inAir) {
            waitingJump = true;
            penaltyDone = false;
            groundTime = 0.0f;
            return;
        }

        groundTime += a_delta;
        if (groundTime * 1000.0f <= cfg.jumpWindowMs) return;
        if (speed <= baseSpeed) {
            waitingJump = false;  // разгона нет, время прыжка не считаем
            return;
        }

        if (!penaltyDone) {
            penaltyDone = true;
            const float keep = 1.0f - std::clamp(cfg.jumpPenalty, 0.0f, 100.0f) / 100.0f;
            speed = std::max(speed * keep, baseSpeed);
            applyTimer = 0.05f;  // применить сразу
        }

        speed = baseSpeed + (speed - baseSpeed) * std::exp(-cfg.groundFriction * a_delta);
        const bool finished = speed - baseSpeed < 0.5f;
        if (finished) {
            speed = baseSpeed;
        }

        // не чаще 20 раз в секунду, чтобы не дёргать игру каждый кадр
        applyTimer += a_delta;
        if (finished || applyTimer >= 0.05f) {
            applyTimer = 0.0f;
            Apply(a_player);
        }
    }

    void MeasureJump()
    {
        if (!waitingJump) return;
        waitingJump = false;
        lastJumpMs = groundTime * 1000.0f;
    }

    // Запоминает высоту падения; буст выдаётся только следующим прыжком вовремя
    void TrackFall(RE::PlayerCharacter* a_player, float a_delta, bool a_inAir, bool a_onGround)
    {
        const float z = a_player->GetPositionZ();

        if (a_inAir) {
            peak = wasInAir ? std::max(peak, z) : z;
        } else if (wasInAir && a_onGround) {
            const float drop = peak - z;
            if (drop >= cfg.minHeightLaunch) {
                pendingBoost = drop * cfg.heightLaunchMult * cfg.globalSpeedMult;
                launchTimer = cfg.launchWindow;
            }
        } else if (launchTimer > 0.0f) {
            launchTimer -= a_delta;
            if (launchTimer <= 0.0f) pendingBoost = 0.0f;
        }
        wasInAir = a_inAir;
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
    void TrackMouse(RE::PlayerCharacter* a_player, float a_turn, bool a_inAir)
    {
        if (!a_inAir) {
            if (swing != 0.0f) FinishStrafe(a_player);
            return;
        }

        if (a_turn * swing < 0.0f) {
            if (std::abs(a_turn) < 0.008f) return;  // мелкое дрожание мыши
            FinishStrafe(a_player);
        }
        swing += a_turn;
    }

    float groundVelocity = 0.0f;  // горизонтальная скорость перед прыжком

    // С оружием игра в прыжке берёт обычную скорость: возвращаем ту, что была на земле
    void KeepWeaponMomentum(RE::PlayerCharacter* a_player,
        RE::bhkCharacterController* a_controller, bool a_inAir)
    {
        if (speed <= baseSpeed || !a_player->AsActorState()->IsWeaponDrawn()) {
            groundVelocity = 0.0f;
            return;
        }

        RE::hkVector4 velocity;
        a_controller->GetLinearVelocityImpl(velocity);
        const float x = velocity.quad.m128_f32[0];
        const float y = velocity.quad.m128_f32[1];
        const float current = std::sqrt(x * x + y * y);

        if (!a_inAir) {
            groundVelocity = current;
            return;
        }
        if (current < 0.01f || current >= groundVelocity) return;

        // направление и вертикальная скорость остаются прежними
        const float scale = groundVelocity / current;
        velocity.quad.m128_f32[0] = x * scale;
        velocity.quad.m128_f32[1] = y * scale;
        a_controller->SetLinearVelocityImpl(velocity);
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
            if (!ready || !a_event || !player) return RE::BSEventNotifyControl::kContinue;
            const auto& tag = a_event->tag;

            if (tag == "JumpUp") {
                MeasureJump();
                jumpStart = player->GetPosition();
                swing = 0.0f;
                if (launchTimer > 0.0f && pendingBoost > 0.0f) {
                    Add(player, pendingBoost);
                }
                pendingBoost = 0.0f;
                launchTimer = 0.0f;
            } else if (tag == "JumpDown") {
                CrouchBonus(player);
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // Полный сброс: после загрузки мод как при первом запуске
    void ResetState()
    {
        speed = baseSpeed;
        written = baseSpeed;
        hudSpeed = baseSpeed;
        lastJumpMs = 0.0f;
        stillFrames = 0;
        jumpStart = {};
        wasInAir = false;
        peak = 0.0f;
        pendingBoost = 0.0f;
        launchTimer = 0.0f;
        waitingJump = false;
        groundTime = 0.0f;
        applyTimer = 0.0f;
        penaltyDone = false;
        crouchWait = 0;
        swing = 0.0f;
        groundVelocity = 0.0f;
    }

    // Запуск после того, как игра полностью загрузила персонажа
    void InitPlayer(RE::PlayerCharacter* a_player)
    {
        baseSpeed = 100.0f;
        ResetState();
        // пишем в персонажа, только если в сохранении испорченная скорость
        auto* av = a_player->AsActorValueOwner();
        if (std::abs(av->GetBaseActorValue(RE::ActorValue::kSpeedMult) - baseSpeed) > 0.1f) {
            av->SetBaseActorValue(RE::ActorValue::kSpeedMult, baseSpeed);
            Apply(a_player);
        }
        a_player->AddAnimationGraphEventSink(AnimSink::Get());
        ready = true;
    }

    // Сброс скорости, если игрок остановился
    struct PlayerUpdate
    {
        static void thunk(RE::PlayerCharacter* a_player, float a_delta)
        {
            func(a_player, a_delta);

            if (initDelay > 0.0f) {
                initDelay -= a_delta;
                if (initDelay <= 0.0f) InitPlayer(a_player);
            }
            if (!ready) return;
            auto* controller = a_player->GetCharController();
            if (!controller) return;

            // состояние спрашиваем один раз за кадр
            const auto state = controller->context.currentState;
            const bool onGround = state == RE::hkpCharacterStateType::kOnGround;
            const bool inAir = state == RE::hkpCharacterStateType::kInAir ||
                               state == RE::hkpCharacterStateType::kJumping;

            // поворот считаем всегда, иначе в первом кадре прыжка будет скачок
            static float lastYaw = 0.0f;
            const float yaw = a_player->data.angle.z;
            const float turn = std::remainder(yaw - lastYaw, 6.2831853f);
            lastYaw = yaw;

            // отладка: запоминаются значения из последнего кадра в воздухе
            static RE::NiPoint3 debugLast;
            const auto debugPos = a_player->GetPosition();
            if (inAir && a_delta > 0.0f) {
                debugReal = std::hypot(debugPos.x - debugLast.x, debugPos.y - debugLast.y) / a_delta;
                RE::hkVector4 v;
                controller->GetLinearVelocityImpl(v);
                debugCtrl = std::hypot(v.quad.m128_f32[0], v.quad.m128_f32[1]);
            }
            debugLast = debugPos;

            // на земле без разгона делать нечего
            if (!inAir && !wasInAir && !waitingJump && speed <= baseSpeed &&
                launchTimer <= 0.0f && swing == 0.0f) {
                return;
            }

            TrackMouse(a_player, turn, inAir);
            TrackGround(a_player, a_delta, inAir);
            KeepWeaponMomentum(a_player, controller, inAir);
            TrackFall(a_player, a_delta, inAir, onGround);

            if (speed <= baseSpeed) {
                stillFrames = 0;
                return;
            }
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

        // хук ставим, когда данные игры уже загружены
        if (a_msg->type == SKSE::MessagingInterface::kDataLoaded) {
            REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
            PlayerUpdate::func = vtbl.write_vfunc(0xAD, PlayerUpdate::thunk);
            return;
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;

        switch (a_msg->type) {
        case SKSE::MessagingInterface::kPreLoadGame:
            ready = false;
            initDelay = 0.0f;
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            LoadSettings();
            ready = false;
            initDelay = 1.0f;
            break;
        case SKSE::MessagingInterface::kSaveGame:
            if (ready) Reset(player);  // чтобы разгон не попал в сохранение
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse);
    LoadSettings();
    return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
}
