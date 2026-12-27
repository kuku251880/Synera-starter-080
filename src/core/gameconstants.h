#pragma once

#include <QtGlobal>

// ─── 核心游戏数值常量（方便统一调整平衡性） ─────────────────────────
namespace GameConstants {

// 经济系统配置
inline constexpr int kUnitCost = 3;             // 棋子买入价：3金币
inline constexpr int kRerollCost = 2;           // 刷新商店价：2金币
inline constexpr int kMaxLevel = 8;             // 满级：8级
inline constexpr int kInitialPopulation = 4;    // 开局基础人口上限：4人
inline constexpr int kMaxPopulation = 8;        // 最高上阵人数：8人
inline constexpr int kInitialPlayerHp = 100;    // 玩家初始血量：100
inline constexpr int kInitialPlayerGold = 10;   // 玩家初始金币：10
inline constexpr int kVictoryGold = 5;          // 赢了给 5 金币
inline constexpr int kLossGold = 2;             // 输了给 2 金币
inline constexpr int kHpLossOnDefeat = 10;      // 输了扣 10 血
inline constexpr int kInterestDivisor = 10;     // 利息发利息的存款基数（每10金币给1金币利息）
inline constexpr int kInterestMax = 3;          // 利息封顶：最多拿3金币
inline constexpr int kWinStreakBonusCap = 3;    // 连胜奖金封顶：3金币
inline constexpr int kLossStreakBonusCap = 2;   // 连败奖金封顶：2金币
inline constexpr int kStreakThreshold = 2;      // 触发连胜连败的最小门槛：2场

// 自动战斗时钟配置
inline constexpr int kCombatTickIntervalMs = 300; // 战斗时钟频率：每 300毫秒 判定一次行为（1个Tick）
inline constexpr int kMoveCooldown = 4;           // 移动冷却：走一步要等4个Tick
inline constexpr int kDefaultAttackInterval = 8;  // 基础攻速：打一下要等8个Tick
inline constexpr int kManaGainPerAttack = 30;     // 普攻回蓝：每次打人回30蓝
inline constexpr int kMaxEquipmentPerUnit = 3;    // 装备上限：每个棋子最多带3件装备

// 界面网格与视口布局
inline constexpr int kBenchSlotCount = 8;        // 备战区格子数：8个
inline constexpr int kEnemyDeployCount = 2;       // 敌方每轮上场人数：2人
inline constexpr qreal kCellSize = 64.0;         // 每个正方形格子的大小：64像素
inline constexpr qreal kCellGap = 4.0;           // 棋盘格子的间隙：4像素
inline constexpr qreal kBenchGap = 52.0;         // 备战区和棋盘之间的空隙：52像素

// 商店配置
inline constexpr int kShopSlotCount = 5;          // 商店货架位置：5个

// 升星倍率（1星变2星：数值乘以 1.7）
inline constexpr int kStarUpFactorNumerator = 17;
inline constexpr int kStarUpFactorDenominator = 10;

// 成就解锁条件阈值
inline constexpr int kGoldSaveThreshold = 20;     // 攒够20金币解锁成就
inline constexpr int kLevelUpThreshold = 3;       // 升到3级解锁成就
inline constexpr int kStreakAchievementThreshold = 3; // 连胜连败3场解锁成就

// 局内养成星级限制
inline constexpr int kMaxStarLevel = 2;           // 最高支持合到 2 星（3个1星合成1个2星）

// 计算升级人口所需的金币（逐级递增公式：4 + 当前等级 * 2）
inline constexpr int levelUpCost(int currentLevel) {
    if (currentLevel >= kMaxLevel) return 999;
    return 4 + currentLevel * 2;
}

// 战斗日志行数上限
inline constexpr int kMaxLogCount = 8;

} // namespace GameConstants
