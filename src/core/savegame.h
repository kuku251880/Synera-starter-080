#pragma once

#include "board.h"
#include "gameconstants.h"
#include "entity/equipment.h"
#include "entity/player.h"
#include <memory>
#include <vector>

namespace SaveGame {
inline constexpr int CurrentVersion = 2;

// 解析时独占新建的棋子。所有字段、站位都通过校验后才交给 Game。
struct State
{
    Player player;
    Board board;
    QVector<Unit*> bench = QVector<Unit*>(GameConstants::kBenchSlotCount, nullptr);
    QVector<QString> shop = QVector<QString>(GameConstants::kShopSlotCount);
    QVector<Equipment> equipment;
    QStringList achievements;
    std::vector<std::unique_ptr<Unit>> units;
};

QString skillKey(SkillType type);
State decode(const QByteArray& bytes, bool legacy, const QStringList& playerTypes);
} // namespace SaveGame
