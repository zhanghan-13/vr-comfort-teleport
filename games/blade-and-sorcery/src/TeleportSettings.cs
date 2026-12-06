using ThunderRoad;

namespace ComfortTeleport
{
    // Native game Mod Options supply UI, persistence, and immediate application.
    public static class TeleportSettings
    {
        private static int movement, swimming, freeDistance = 20;
        public static int Revision { get; private set; }

        [ModOptionCategory("移动与游泳 / Movement", 0)]
        [ModOption("移动模式 / Movement Mode", "普通瞬移保留落点检查；自由瞬移取消地面、碰撞和高差检查；平滑移动恢复游戏原生控制。切换后先让左摇杆回中。",
            valueSourceName = nameof(MovementValues), defaultValueIndex = 0, order = 0)]
        public static int Movement
        {
            get => movement;
            set { int next = value >= 0 && value <= 2 ? value : 0; if (next != movement) { movement = next; Revision++; } }
        }

        [ModOptionCategory("移动与游泳 / Movement", 0)]
        [ModOption("水中移动 / Swimming", "自动游泳：入水后恢复原生游泳，上岸恢复所选移动模式。水中瞬移：保留摇杆瞬移，可在水中移动并瞄准岸边。平滑移动模式始终使用原生游泳。",
            valueSourceName = nameof(SwimmingValues), defaultValueIndex = 0, order = 1)]
        public static int Swimming
        {
            get => swimming;
            set { int next = value == 1 ? 1 : 0; if (next != swimming) { swimming = next; Revision++; } }
        }

        [ModOptionCategory("自由瞬移 / Free Teleport", 1)]
        [ModOption("自由瞬移距离 / Free Distance", "自由模式使用直线瞄准：命中表面就到该处；没有命中则到设定距离的空中位置。无落点保护，可能穿模或掉落。普通瞬移仍是水平 12 米、向上 5 米、向下 8 米。",
            valueSourceName = nameof(DistanceValues), defaultValueIndex = 2, order = 2)]
        public static int FreeDistance
        {
            get => freeDistance;
            set { int next = System.Math.Max(2, System.Math.Min(200, value)); if (next != freeDistance) { freeDistance = next; Revision++; } }
        }

        public static ModOptionInt[] MovementValues() => new[] {
            new ModOptionInt("普通瞬移 / Normal", 0),
            new ModOptionInt("自由瞬移 / Unrestricted", 1),
            new ModOptionInt("平滑移动 / Smooth", 2)
        };

        public static ModOptionInt[] SwimmingValues() => new[] {
            new ModOptionInt("自动原生游泳 / Native", 0),
            new ModOptionInt("水中瞬移 / Teleport", 1)
        };

        public static ModOptionInt[] DistanceValues() => new[] {
            new ModOptionInt("5 m", 5), new ModOptionInt("10 m", 10), new ModOptionInt("20 m", 20),
            new ModOptionInt("50 m", 50), new ModOptionInt("100 m", 100), new ModOptionInt("200 m", 200)
        };
    }
}
