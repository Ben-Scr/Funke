#include <Funke/Scripting.hpp>
#include <optional>

using namespace Funke;

// Logs every callback of the native host; scripts/ci/script_host_lifecycle.py compares the log with expected/native.log.
class NativeHostProbe : public NativeScript {
public:
    std::string Label = "unset";

    void OnAwake() override { Say("awake"); }
    void OnEnable() override { Say("enable"); }
    void Start() override { Say("start"); }
    void Update() override { if (++m_Updates == 1) Say("update"); }
    void FixedUpdate() override { if (++m_FixedUpdates == 1) Say("fixed"); }
    void OnDisable() override { Say("disable"); }
    void OnDestroy() override {
        Say("destroy updates=" + std::to_string(m_Updates) + " fixed=" + std::to_string(m_FixedUpdates) + " stays=" + std::to_string(m_Stays));
    }
    void OnApplicationQuit() override { Say("quit"); }

    void OnCollisionEnter2D(const ScriptHostContact&) override { Say("collision2d enter"); }
    void OnCollisionStay2D(const ScriptHostContact&) override { ++m_Stays; }
    void OnCollisionExit2D(const ScriptHostContact&) override { Say("collision2d exit"); }
    void OnTriggerEnter2D(const ScriptHostContact&) override { Say("trigger2d enter"); }
    void OnTriggerExit2D(const ScriptHostContact&) override { Say("trigger2d exit"); }
    void OnCollisionEnter3D(const ScriptHostContact&) override { Say("collision3d enter"); }
    void OnCollisionStay3D(const ScriptHostContact&) override { ++m_Stays; }
    void OnCollisionExit3D(const ScriptHostContact&) override { Say("collision3d exit"); }
    void OnTriggerEnter3D(const ScriptHostContact&) override { Say("trigger3d enter"); }
    void OnTriggerExit3D(const ScriptHostContact&) override { Say("trigger3d exit"); }

private:
    void Say(const std::string& text) { Print("[Probe] native " + Label + " " + text); }

    int m_Updates = 0;
    int m_FixedUpdates = 0;
    int m_Stays = 0;
};
REGISTER_SCRIPT(NativeHostProbe)

class NativeHostDriver : public NativeScript {
public:
    void Update() override {
        Scene* scene = GetScene();
        switch (++m_Frame) {
        case 3:
            m_Added = scene->CreateRuntimeEntity("Added");
            m_Added->AddComponent<NativeHostProbe>()->Label = "added";
            Print("[Probe] native driver added");
            break;
        case 6: m_Added->SetEnabled(false); break;
        case 9: m_Added->SetEnabled(true); break;
        case 12: m_Added->RemoveComponent<NativeHostProbe>(); break;
        case 15: Find("Native Victim").Destroy(); break;
        case 18: Find("Native Asleep").SetEnabled(true); break;
        default: break;
        }
    }

private:
    Entity Find(std::string_view name) {
        for (auto [entity, component] : GetScene()->GetRegistry().view<NameComponent>().each()) {
            if (component.Name == name) return GetScene()->GetEntity(entity);
        }
        throw std::runtime_error("Probe entity not found");
    }

    int m_Frame = 0;
    std::optional<Entity> m_Added;
};
REGISTER_SCRIPT(NativeHostDriver)

class NativeHostSystem : public NativeScript {
public:
    void OnAwake() override { Print("[Probe] native system awake"); }
    void OnEnable() override { Print("[Probe] native system enable"); }
    void Start() override { Print("[Probe] native system start"); }
    void Update() override { if (++m_Updates == 1) Print("[Probe] native system update"); }
    void OnDisable() override { Print("[Probe] native system disable"); }
    void OnDestroy() override { Print("[Probe] native system destroy"); }

private:
    int m_Updates = 0;
};
REGISTER_SCENE_SYSTEM(NativeHostSystem)
