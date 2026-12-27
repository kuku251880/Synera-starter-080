#include "savegame.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <stdexcept>

namespace SaveGame {
QString skillKey(SkillType type)
{
    switch (type) {
    case SkillType::PowerStrike:
        return QStringLiteral("PowerStrike");
    case SkillType::SelfHeal:
        return QStringLiteral("SelfHeal");
    case SkillType::ArcaneBurst:
        return QStringLiteral("ArcaneBurst");
    }
    return QStringLiteral("PowerStrike");
}

namespace {
void require(bool valid, const QString& field)
{
    if (!valid) {
        throw std::runtime_error(QStringLiteral("存档字段无效：%1").arg(field).toStdString());
    }
}

int number(const QJsonObject& obj, const QString& key, int minimum = 0, int maximum = 1000000)
{
    const int value = obj.value(key).toInt(-1);
    require(value >= minimum && value <= maximum, key);
    return value;
}

QStringList strings(const QJsonObject& obj, const QString& key, bool allowEmpty = false)
{
    require(obj.value(key).isArray(), key);
    QStringList result;
    for (const auto& value : obj.value(key).toArray()) {
        require(value.isString() && (allowEmpty || !value.toString().isEmpty()), key);
        result.append(value.toString());
    }
    return result;
}

Equipment equipmentByName(const QString& name)
{
    auto item = Equipment::tryFromName(name);
    require(item.has_value(), QStringLiteral("equipment"));
    return *item;
}

int legacyNumber(const QString& text)
{
    bool ok = false;
    const int value = text.toInt(&ok);
    require(ok, QStringLiteral("旧存档数值"));
    return value;
}

// 将旧文本转成版本 1 的字段，再由同一套规则校验数值和位置。
QJsonObject legacyObject(const QByteArray& data)
{
    QJsonObject root;
    QJsonArray units;
    for (const QString& line : QString::fromUtf8(data).split('\n', Qt::SkipEmptyParts)) {
        const QString record = line.trimmed();
        if (record.isEmpty()) {
            continue;
        }
        if (record.startsWith("PLAYER ")) {
            const QStringList parts = record.split(' ', Qt::SkipEmptyParts);
            require(!root.contains("player") && (parts.size() == 6 || parts.size() == 8), "PLAYER");
            QJsonObject player{{"hp", legacyNumber(parts[1])}, {"gold", legacyNumber(parts[2])},
                               {"level", legacyNumber(parts[3])}, {"populationLimit", legacyNumber(parts[4])},
                               {"currentRound", legacyNumber(parts[5])}};
            if (parts.size() == 8) {
                player["winStreak"] = legacyNumber(parts[6]);
                player["lossStreak"] = legacyNumber(parts[7]);
            }
            root["player"] = player;
            continue;
        }
        const QStringList parts = record.split('|');
        const QString tag = parts.first();
        if (tag == "SHOP" || tag == "EQUIPMENT" || tag == "ACHIEVEMENTS") {
            const QString key = tag.toLower();
            require(!root.contains(key), tag);
            root[key] = QJsonArray::fromStringList(parts.mid(1));
            continue;
        }
        require(tag == "UNIT" && parts.size() == 10, "UNIT");
        const QStringList coords = parts[9].split(':');
        QJsonObject location;
        if (coords.first() == "BOARD" && coords.size() == 3) {
            location = {{"type", "board"}, {"x", legacyNumber(coords[1])}, {"y", legacyNumber(coords[2])}};
        } else if (coords.first() == "BENCH" && coords.size() == 2) {
            location = {{"type", "bench"}, {"slot", legacyNumber(coords[1])}};
        } else {
            require(parts[9] == "HIDDEN", "location");
            location = {{"type", "hidden"}};
        }
        units.append(QJsonObject{{"name", parts[1]}, {"starLevel", legacyNumber(parts[2])},
                                 {"hp", legacyNumber(parts[3])}, {"maxHp", legacyNumber(parts[4])},
                                 {"atk", legacyNumber(parts[5])}, {"range", legacyNumber(parts[6])},
                                 {"maxMana", legacyNumber(parts[7])}, {"mana", legacyNumber(parts[8])},
                                 {"location", location}});
    }
    require(root.contains("player") && (root.contains("shop") || !units.isEmpty()), "PLAYER / UNIT");
    root["units"] = units;
    return root;
}

QJsonObject readObject(const QByteArray& bytes, bool legacy)
{
    if (legacy) {
        return legacyObject(bytes);
    }
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(bytes, &error);
    require(error.error == QJsonParseError::NoError && doc.isObject(), "JSON");
    return doc.object();
}

void migrate(QJsonObject& root)
{
    const int version = root.contains("version") ? number(root, "version", 1, CurrentVersion) : 1;
    if (version == 1) {
        // 旧存档没有连胜记录或物品列表。阵容和玩家数据不能凭空补全。
        for (const auto& key : {"shop", "equipment", "achievements"}) {
            if (!root.contains(key)) {
                root.insert(key, QJsonArray());
            }
        }
    }
    if (version == CurrentVersion || root.contains("format")) {
        require(root.value("format").toString() == "SyneraSave", "format");
    }
}

Player readPlayer(const QJsonObject& obj)
{
    Player player;
    player.setHp(number(obj, "hp", 0, GameConstants::kInitialPlayerHp));
    player.setGold(number(obj, "gold"));
    player.setLevel(number(obj, "level", 1, GameConstants::kMaxLevel));
    player.setPopulationLimit(number(obj, "populationLimit", 1, GameConstants::kMaxPopulation));
    player.setCurrentRound(number(obj, "currentRound", 1));
    player.setWinStreak(obj.contains("winStreak") ? number(obj, "winStreak") : 0);
    player.setLossStreak(obj.contains("lossStreak") ? number(obj, "lossStreak") : 0);
    return player;
}

std::unique_ptr<Unit> createPlayerUnit(const QString& name, const QStringList& playerTypes)
{
    std::unique_ptr<Unit> unit(Unit::create(name, UnitOwner::PlayerCtrl));
    require(unit->owner() == UnitOwner::PlayerCtrl && playerTypes.contains(unit->name()), "name");
    return unit;
}

void readAttributes(Unit& unit, const QJsonObject& obj)
{
    unit.setStarLevel(number(obj, "starLevel", 1, GameConstants::kMaxStarLevel));
    unit.setMaxHp(number(obj, "maxHp", 1));
    unit.setHp(number(obj, "hp", 0, unit.baseMaxHp()));
    unit.setAtk(number(obj, "atk", 1));
    unit.setRange(number(obj, "range", 1));
    unit.setMaxMana(number(obj, "maxMana", 1));
    unit.setMana(number(obj, "mana", 0, unit.maxMana()));
    if (obj.contains("attackInterval")) {
        unit.setAttackInterval(number(obj, "attackInterval", 2));
    }
    if (obj.contains("skillType")) {
        const auto key = obj.value("skillType").toString();
        bool found = false;
        for (auto type : {SkillType::PowerStrike, SkillType::SelfHeal, SkillType::ArcaneBurst}) {
            if (key == skillKey(type)) {
                unit.setSkillType(type);
                found = true;
                break;
            }
        }
        require(found, "skillType");
    }
    if (obj.contains("traits")) {
        unit.setTraits(strings(obj, "traits"));
    }
    if (obj.contains("equipmentNames")) {
        const auto names = strings(obj, "equipmentNames");
        require(names.size() <= GameConstants::kMaxEquipmentPerUnit, "equipmentNames");
        for (const auto& name : names) {
            equipmentByName(name).applyTo(&unit);
        }
    }
}

void placeUnit(State& state, Unit* unit, const QJsonObject& location, int& deployed)
{
    const QString type = location.value("type").toString();
    if (type == "board") {
        const QPoint pos(number(location, "x", 0, Board::COLS - 1), number(location, "y", 0, Board::ROWS - 1));
        require(!state.board.hasUnitAt(pos) && deployed < state.player.populationLimit(), "board");
        state.board.addUnit(unit, pos);
        ++deployed;
    } else if (type == "bench") {
        const int slot = number(location, "slot", 0, GameConstants::kBenchSlotCount - 1);
        require(!state.bench[slot], "bench");
        state.bench[slot] = unit;
        unit->setPosition(QPoint(slot, Board::ROWS));
    } else {
        require(type == "hidden", "location");
    }
}

QPoint firstFreePlayerCell(const Board& board)
{
    for (int y = Board::ROWS - 1; y >= Board::ROWS / 2; --y) {
        for (int x = 0; x < Board::COLS; ++x) {
            const QPoint pos(x, y);
            if (!board.hasUnitAt(pos)) {
                return pos;
            }
        }
    }
    return QPoint(-1, -1);
}

// 老版本可能把阵亡单位记为 hidden，或把追击中的单位存到敌方半场。
// 所有显式坐标校验完毕后再找空位，避免抢占后续棋子的原位。
void recoverFormation(State& state, int deployed)
{
    for (const auto& unit : state.units) {
        const QPoint pos = unit->position();
        const bool onBoard = state.board.isValidPosition(pos);
        if (pos.y() == Board::ROWS || (onBoard && state.board.isPlayerHalf(pos))) {
            continue;
        }

        unit->resetCombatState();
        if (onBoard) {
            state.board.removeUnit(unit.get());
            --deployed;
        }
        if (deployed < state.player.populationLimit()) {
            const QPoint freeCell = firstFreePlayerCell(state.board);
            require(state.board.isValidPosition(freeCell), "board");
            state.board.addUnit(unit.get(), freeCell);
            ++deployed;
        } else {
            const int slot = state.bench.indexOf(nullptr);
            require(slot >= 0, "bench");
            state.bench[slot] = unit.get();
            unit->setPosition(QPoint(slot, Board::ROWS));
        }
    }
}
} // namespace

State decode(const QByteArray& bytes, bool legacy, const QStringList& playerTypes)
{
    auto root = readObject(bytes, legacy);
    migrate(root);
    State state;
    state.player = readPlayer(root.value("player").toObject());
    const auto shop = strings(root, "shop", true);
    require(shop.size() <= state.shop.size(), "shop");
    for (int i = 0; i < shop.size(); ++i) {
        if (!shop[i].isEmpty()) {
            state.shop[i] = createPlayerUnit(shop[i], playerTypes)->name();
        }
    }
    state.achievements = strings(root, "achievements");
    for (const auto& name : strings(root, "equipment")) {
        state.equipment.append(equipmentByName(name));
    }

    require(root.value("units").isArray(), "units");
    const auto units = root.value("units").toArray();
    require(units.size() <= state.player.populationLimit() + state.bench.size(), "units");
    int deployed = 0;
    for (const auto& value : units) {
        const auto obj = value.toObject();
        auto unit = createPlayerUnit(obj.value("name").toString(), playerTypes);
        readAttributes(*unit, obj);
        placeUnit(state, unit.get(), obj.value("location").toObject(), deployed);
        state.player.addUnit(unit->id());
        state.units.push_back(std::move(unit));
    }
    recoverFormation(state, deployed);
    return state;
}
} // namespace SaveGame
