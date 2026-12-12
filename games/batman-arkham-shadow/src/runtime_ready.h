#pragma once

namespace comfort {

// On the supported Unity build, domain_get can *create* the domain. Calling
// it before IL2CPP has initialized its core types crashes instead of returning
// null. The assembly list is process-wide and can be read without a domain.
template<class Api, class Delay>
void* WaitForBatmanDomain(Api& api, Delay delay, int attempts = 400) {
    void* lastCore = nullptr;
    void* lastGame = nullptr;
    for (int i = 0; i < attempts; ++i) {
        void* core = api.get_corlib();
        void* game = core ? api.FindImage(nullptr, "Assembly-CSharp.dll") : nullptr;
        if (game && core == lastCore && game == lastGame &&
            api.FindImage(nullptr, "UnityEngine.CoreModule.dll")) {
            return api.domain_get();
        }
        lastCore = core;
        lastGame = game;
        delay();
    }
    return nullptr;
}

}  // namespace comfort
