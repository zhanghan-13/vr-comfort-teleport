#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>
#include <unordered_map>
#include <vector>

#include "../quest-common/arm64_hook.h"

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, fmt, ...) do { \
    if (cond) { ++g_pass; std::printf("[PASS] " fmt "\n", ##__VA_ARGS__); } \
    else { ++g_fail; std::printf("[FAIL] " fmt "\n", ##__VA_ARGS__); } \
} while (0)

struct ElfInfo {
    void* base = nullptr;
    size_t size = 0;
    std::unordered_map<std::string, uint64_t> dynsyms; // name -> vaddr
    std::vector<Elf64_Phdr> loads;

    bool Load(const char* path) {
        int fd = open(path, O_RDONLY);
        if (fd < 0) return false;
        struct stat st{};
        if (fstat(fd, &st) != 0 || st.st_size < static_cast<off_t>(sizeof(Elf64_Ehdr))) {
            close(fd);
            return false;
        }
        size = static_cast<size_t>(st.st_size);
        base = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
        close(fd);
        if (base == MAP_FAILED) { base = nullptr; return false; }

        auto* eh = reinterpret_cast<const Elf64_Ehdr*>(base);
        if (std::memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0 || eh->e_machine != EM_AARCH64) {
            return false;
        }
        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(base);
        for (uint16_t i = 0; i < eh->e_phnum; ++i) {
            auto* ph = reinterpret_cast<const Elf64_Phdr*>(bytes + eh->e_phoff + i * eh->e_phentsize);
            if (ph->p_type == PT_LOAD) loads.push_back(*ph);
        }
        for (uint16_t i = 0; i < eh->e_shnum; ++i) {
            auto* sh = reinterpret_cast<const Elf64_Shdr*>(bytes + eh->e_shoff + i * eh->e_shentsize);
            if (sh->sh_type == SHT_DYNSYM && sh->sh_link < eh->e_shnum) {
                auto* strsh = reinterpret_cast<const Elf64_Shdr*>(bytes + eh->e_shoff + sh->sh_link * eh->e_shentsize);
                const char* strtab = reinterpret_cast<const char*>(bytes + strsh->sh_offset);
                size_t cnt = sh->sh_size / sizeof(Elf64_Sym);
                auto* syms = reinterpret_cast<const Elf64_Sym*>(bytes + sh->sh_offset);
                for (size_t k = 0; k < cnt; ++k) {
                    if (syms[k].st_shndx != SHN_UNDEF && syms[k].st_name < strsh->sh_size) {
                        dynsyms.emplace(strtab + syms[k].st_name, syms[k].st_value);
                    }
                }
            }
        }
        return true;
    }

    const uint8_t* VaddrToPtr(uint64_t vaddr, size_t need) const {
        for (const auto& ph : loads) {
            if (vaddr >= ph.p_vaddr && vaddr + need <= ph.p_vaddr + ph.p_filesz) {
                return reinterpret_cast<const uint8_t*>(base) + ph.p_offset + (vaddr - ph.p_vaddr);
            }
        }
        return nullptr;
    }

    ~ElfInfo() {
        if (base) munmap(base, size);
    }
};

static void DummyDetour() {}

static bool TestRealPrologueHook(const ElfInfo& elf, const char* sym_name) {
    auto it = elf.dynsyms.find(sym_name);
    if (it == elf.dynsyms.end()) return false;
    const uint8_t* code = elf.VaddrToPtr(it->second, 32);
    if (!code) return false;
    // Copy exact 32-byte real game function prologue into an RX page on Quest 3 and hook it!
    void* page = mmap(nullptr, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED) return false;
    std::memcpy(page, code, 32);
    __builtin___clear_cache(reinterpret_cast<char*>(page), reinterpret_cast<char*>(page) + 32);
    mprotect(page, 4096, PROT_READ | PROT_EXEC);

    void* orig = nullptr;
    bool ok = comfort::Arm64Hook::Install(page, reinterpret_cast<void*>(&DummyDetour), &orig);
    uint32_t patched0 = *reinterpret_cast<const uint32_t*>(page);
    bool branch_written = (patched0 == 0x58000050u); // LDR X16, #8
    munmap(page, 4096);
    return ok && orig != nullptr && branch_written;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("Usage: %s <batman_lib_dir> <wrath2_lib_dir>\n", argv[0]);
        return 2;
    }
    std::string bat_dir = argv[1];
    std::string w2_dir = argv[2];

    std::printf("=== 1. Android Bionic dlopen(RTLD_NOW) Verification ===\n");
    {
        void* h = dlopen((bat_dir + "/libcomfort_batman.so").c_str(), RTLD_NOW);
        CHECK(h != nullptr, "dlopen(RTLD_NOW) libcomfort_batman.so (err=%s)", h ? "none" : dlerror());
        if (h) {
            void* init = dlsym(h, "ComfortMod_Init");
            CHECK(init != nullptr, "dlsym(ComfortMod_Init) = %p", init);
            dlclose(h);
        }
    }
    {
        void* h = dlopen((w2_dir + "/libcomfort_wrath2.so").c_str(), RTLD_NOW);
        CHECK(h != nullptr, "dlopen(RTLD_NOW) libcomfort_wrath2.so (err=%s)", h ? "none" : dlerror());
        if (h) {
            void* init = dlsym(h, "ComfortWrath2_Init");
            CHECK(init != nullptr, "dlsym(ComfortWrath2_Init) = %p", init);
            dlclose(h);
        }
    }
    {
        void* h = dlopen((bat_dir + "/libmain.so").c_str(), RTLD_NOW);
        CHECK(h != nullptr, "dlopen(RTLD_NOW) Batman proxy libmain.so (err=%s)", h ? "none" : dlerror());
        if (h) {
            void* jni = dlsym(h, "JNI_OnLoad");
            CHECK(jni != nullptr, "Batman libmain.so exports JNI_OnLoad = %p", jni);
            dlclose(h);
        }
    }

    if (argc == 4 && std::strcmp(argv[3], "--mod-only") == 0) {
        std::printf("MOD-ONLY SUMMARY: %d passed, %d failed (game libraries not checked)\n", g_pass, g_fail);
        return g_fail == 0 ? 0 : 1;
    }

    std::printf("\n=== 2. Batman Installed ELF & IL2CPP Export Verification ===\n");
    {
        ElfInfo orig_main;
        CHECK(orig_main.Load((bat_dir + "/libmain_orig.so").c_str()) && orig_main.dynsyms.count("JNI_OnLoad"),
              "Batman libmain_orig.so valid ARM64 ELF with JNI_OnLoad");

        ElfInfo il2cpp;
        CHECK(il2cpp.Load((bat_dir + "/libil2cpp.so").c_str()), "Loaded installed Batman libil2cpp.so");
        const char* req_il2cpp[] = {
            "il2cpp_get_corlib", "il2cpp_domain_get", "il2cpp_thread_attach", "il2cpp_thread_detach",
            "il2cpp_domain_get_assemblies", "il2cpp_assembly_get_image", "il2cpp_image_get_name",
            "il2cpp_class_from_name", "il2cpp_class_get_name", "il2cpp_class_get_method_from_name",
            "il2cpp_class_get_methods", "il2cpp_method_get_name", "il2cpp_method_get_param_count",
            "il2cpp_method_get_param", "il2cpp_type_get_name", "il2cpp_class_get_type",
            "il2cpp_type_get_object", "il2cpp_class_get_field_from_name", "il2cpp_field_get_offset",
            "il2cpp_field_static_get_value", "il2cpp_class_value_size", "il2cpp_object_get_class",
            "il2cpp_object_new", "il2cpp_object_unbox", "il2cpp_string_new",
            "il2cpp_runtime_invoke", "il2cpp_resolve_icall", "il2cpp_gchandle_new",
            "il2cpp_gchandle_get_target", "il2cpp_gchandle_free", "il2cpp_free"
        };
        int missing = 0;
        for (const char* s : req_il2cpp) {
            if (!il2cpp.dynsyms.count(s)) {
                std::printf("  MISSING in libil2cpp.so: %s\n", s);
                ++missing;
            }
        }
        CHECK(missing == 0, "Checked %zu il2cpp_* exports in installed libil2cpp.so (missing=%d)",
              sizeof(req_il2cpp) / sizeof(req_il2cpp[0]), missing);
    }

    std::printf("\n=== 3. Asgard's Wrath 2 Installed ELF, Proxy & Real Prologue Hook Verification ===\n");
    {
        ElfInfo pc_proxy, pc_orig;
        CHECK(pc_proxy.Load((w2_dir + "/libplaycore.so").c_str()), "Loaded installed Wrath2 proxy libplaycore.so");
        CHECK(pc_orig.Load((w2_dir + "/libplaycore_orig.so").c_str()), "Loaded installed Wrath2 libplaycore_orig.so");
        const char* req_pc[] = {
            "AssetPackDownloadState_destroy", "AssetPackDownloadState_getBytesDownloaded",
            "AssetPackDownloadState_getStatus", "AssetPackDownloadState_getTotalBytesToDownload",
            "AssetPackLocation_destroy", "AssetPackLocation_getAssetsPath",
            "AssetPackLocation_getStorageMethod", "AssetPackManager_cancelDownload",
            "AssetPackManager_destroy", "AssetPackManager_getAssetPackLocation",
            "AssetPackManager_getDownloadState", "AssetPackManager_getShowCellularDataConfirmationStatus",
            "AssetPackManager_init", "AssetPackManager_onPause",
            "AssetPackManager_onResume", "AssetPackManager_requestDownload",
            "AssetPackManager_requestInfo", "AssetPackManager_requestRemoval",
            "AssetPackManager_showCellularDataConfirmation"
        };
        int miss_proxy = 0, miss_orig = 0;
        for (const char* s : req_pc) {
            if (!pc_proxy.dynsyms.count(s)) ++miss_proxy;
            if (!pc_orig.dynsyms.count(s)) ++miss_orig;
        }
        CHECK(miss_proxy == 0 && miss_orig == 0,
              "All 19 AssetPack* proxy symbols match between libplaycore.so and libplaycore_orig.so");

        ElfInfo ue4;
        CHECK(ue4.Load((w2_dir + "/libUE4.so").c_str()), "Loaded installed Wrath2 libUE4.so (%zu syms)", ue4.dynsyms.size());
        const char* req_ue4[] = {
            "_ZN20AAW_PlayerController11HandleInputER21FSanInputUpdateParams",
            "_ZN30UAW_CharacterMovementComponent17AddTraversalInputERK7FVectorfb",
            "_ZNK18USanInputComponent12GetAxisValueE8eSanAxis",
            "_ZNK18USanInputComponent9IsPressedE10eSanButton",
            "_ZNK21FSanInputUpdateParams14IsInputBlockedEv",
            "_ZNK20AAW_PlayerController22GetActiveUIMenuManagerEv",
            "_ZNK20AAW_PlayerController7CanMoveEv",
            "_ZN17APlayerController17SetHapticsByValueEff15EControllerHand",
            "_ZNK6AActor8GetWorldEv",
            "_ZNK6UWorld12HasBegunPlayEv",
            "_ZNK19AAW_PlayerCharacter19GetMotionControllerE8EAW_Hand",
            "_ZNK15USceneComponent23K2_GetComponentLocationEv",
            "_ZNK15USceneComponent23K2_GetComponentRotationEv",
            "_ZNK15USceneComponent16GetForwardVectorEv",
            "_ZNK30UAW_CharacterMovementComponent10IsClimbingEv",
            "_ZN19AAW_PlayerCharacter8ClimbEndEv",
            "_ZN13AAW_Character27AW_TeleportToGroundLocationERK27FAW_CharacterTeleportParams",
            "_ZN19AAW_PlayerCharacter21GetPrivateStaticClassEv",
            "_ZNK6UWorld24LineTraceSingleByChannelER10FHitResultRK7FVectorS4_17ECollisionChannelRK21FCollisionQueryParamsRK24FCollisionResponseParams",
            "_ZN21FCollisionQueryParamsC2E5FNameRK7TStatIdbPK6AActor",
            "_ZN24FCollisionResponseParams20DefaultResponseParamE",
            "_ZN19ULineBatchComponent11StaticClassEv",
            "_ZN32FStaticConstructObjectParametersC2EPK6UClass",
            "_Z30StaticConstructObject_InternalRK32FStaticConstructObjectParameters",
            "_ZN15UActorComponent26RegisterComponentWithWorldEP6UWorldP25FRegisterComponentContext",
            "_ZN19ULineBatchComponent8DrawLineERK7FVectorS2_RK12FLinearColorhff",
            "_ZN19ULineBatchComponent5FlushEv",
            "_ZNK13AAW_Character15GetFootLocationEv",
            "_ZNK13AAW_Character6IsDeadEv",
            "_ZNK13AAW_Character13IsInteractingEv",
            "_ZNK19AAW_PlayerCharacter22IsMortalScaleCharacterEv",
            "_ZN10UAW_BPUtil15GetDominantHandEPK7UObject",
            "_ZN30UAW_CharacterMovementComponent11SetMoveModeE9EMoveMode",
            "_ZN30UAW_CharacterMovementComponent13StopTraversalEb",
            "_ZN30UAW_CharacterMovementComponent12ClearGrappleEv",
            "_ZN30UAW_CharacterMovementComponent10ExitHazardEv",
            "_ZNK30UAW_CharacterMovementComponent9IsMountedEv",
            "_ZN30UAW_CharacterMovementComponent25GetMountMoveCompIfMountedEv",
            "_ZN21FCollisionQueryParams15AddIgnoredActorEPK6AActor"
        };
        int miss_ue4 = 0;
        for (const char* s : req_ue4) {
            if (!ue4.dynsyms.count(s)) {
                std::printf("  MISSING in libUE4.so: %s\n", s);
                ++miss_ue4;
            }
        }
        CHECK(miss_ue4 == 0, "All 39 required UE4/Wrath2 C++ symbols verified in installed libUE4.so (missing=%d)", miss_ue4);

        CHECK(TestRealPrologueHook(ue4, "_ZN20AAW_PlayerController11HandleInputER21FSanInputUpdateParams"),
              "Live Quest 3 ARM64 hook patch + trampoline on real AAW_PlayerController::HandleInput prologue");
        CHECK(TestRealPrologueHook(ue4, "_ZN30UAW_CharacterMovementComponent17AddTraversalInputERK7FVectorfb"),
              "Live Quest 3 ARM64 hook patch + trampoline on real UAW_CharacterMovementComponent::AddTraversalInput prologue");
    }

    std::printf("\nON-DEVICE VERIFICATION SUMMARY: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
