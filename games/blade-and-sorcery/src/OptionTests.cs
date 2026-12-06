using System;
using System.Collections.Generic;
using System.Reflection;
using Newtonsoft.Json;
using ThunderRoad;
using UnityEngine;

namespace ComfortTeleport
{
    internal static class OptionTests
    {
        // Uses the actual game's registration, Apply and persistence data classes.
        // No Options.Save() or file access: the user's options are never written.
        public static int Run()
        {
            int passed = 0, failed = 0;
            Options previousOptions = GameManager.options;
            int previousMode = TeleportSettings.Movement, previousSwimming = TeleportSettings.Swimming;
            int previousDistance = TeleportSettings.FreeDistance;
            Action<bool, string> check = (ok, name) => {
                if (ok) passed++; else failed++;
                Debug.Log("[ComfortTeleport OPTIONS] " + (ok ? "PASS " : "FAIL ") + name);
            };
            try
            {
                GameManager.options = new Options();
                var mod = new ModManager.ModData { Name = "Comfort Teleport", folderName = "ComfortTeleport" };
                MethodInfo discover = typeof(ModManager).GetMethod("GetModAttributes", BindingFlags.Static | BindingFlags.NonPublic);
                discover.Invoke(null, new object[] { typeof(TeleportSettings), mod, typeof(TeleportSettings).Assembly });
                check(mod.modOptions.Count == 3 && mod.errors.Count == 0, "native loader discovers all three settings");
                foreach (ModOption option in mod.modOptions)
                {
                    option.LoadModOptionParameters();
                    option.Apply(option.defaultValueIndex);
                }
                check(TeleportSettings.Movement == 0 && TeleportSettings.Swimming == 0 && TeleportSettings.FreeDistance == 20,
                    "native option defaults are normal teleport, native swimming and 20m free range");
                ModOption mode = mod.modOptions.Find(o => o.member.Name == "Movement");
                ModOption swimming = mod.modOptions.Find(o => o.member.Name == "Swimming");
                ModOption distance = mod.modOptions.Find(o => o.member.Name == "FreeDistance");
                check(mode.parameterValues.Length == 3 && swimming.parameterValues.Length == 2 && distance.parameterValues.Length == 6,
                    "native UI option lists contain the intended choices");
                check(mode.saveValue && swimming.saveValue && distance.saveValue && mode.applyOnLoad &&
                    mode.categoryOrder == 0 && distance.categoryOrder == 1,
                    "native persistence and category metadata enabled");
                int revision = TeleportSettings.Revision;
                mode.Apply(1);
                check(TeleportSettings.Movement == 1 && TeleportSettings.Revision > revision, "native UI applies free mode live");
                mode.Apply(2);
                check(TeleportSettings.Movement == 2, "native UI applies smooth mode live");
                swimming.Apply(1);
                distance.Apply(3);
                check(TeleportSettings.Swimming == 1 && TeleportSettings.FreeDistance == 50, "swimming and distance changes apply live");
                mode.Apply(1);
                string serialized = JsonConvert.SerializeObject(GameManager.options.modOptions);
                var restored = JsonConvert.DeserializeObject<List<ModOption.Save>>(serialized);
                GameManager.options = new Options { modOptions = restored };
                TeleportSettings.Movement = 0; TeleportSettings.Swimming = 0; TeleportSettings.FreeDistance = 20;
                foreach (ModOption option in mod.modOptions) option.Apply(option.GetIndex(false));
                check(TeleportSettings.Movement == 1 && TeleportSettings.Swimming == 1 && TeleportSettings.FreeDistance == 50,
                    "native save data round trip restores all selected values");
                check(mod.errors.Count == 0, "registration and application produce no native mod-option errors");
            }
            catch (Exception error)
            {
                failed++; Debug.LogError("[ComfortTeleport OPTIONS] Exception " + error);
            }
            finally
            {
                GameManager.options = previousOptions;
                TeleportSettings.Movement = previousMode; TeleportSettings.Swimming = previousSwimming;
                TeleportSettings.FreeDistance = previousDistance;
                Debug.Log("[ComfortTeleport OPTIONS] RESULT passed=" + passed + " failed=" + failed);
            }
            return failed;
        }
    }
}
