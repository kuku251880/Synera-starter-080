#include "core/game.h"
#include "gui/battleoverlay.h"
#include "gui/unititem.h"
#include <QDir>
#include <QFile>
#include <QGraphicsScene>
#include <QGraphicsTextItem>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTemporaryDir>
#include <QtTest/QtTest>

namespace {
void writeSlot(const QByteArray& bytes, const QString& path = "savegame_1.json")
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
}

QJsonObject snapshot(Game& game)
{
    // Only the test's temporary directory is current. Never reuse a previous snapshot.
    QFile file("savegame_3.json");
    if (file.exists() && !file.remove()) {
        qFatal("Unable to clear test snapshot");
    }
    game.saveGame(3);
    if (!file.open(QIODevice::ReadOnly)) {
        qFatal("Save failed");
    }
    auto result = QJsonDocument::fromJson(file.readAll()).object();
    if (!result.contains("savedAt")) {
        qFatal("Invalid save");
    }
    result.remove("savedAt");
    return result;
}

template <class T>
T* firstItem(Game& game)
{
    for (auto* item : game.scene()->items()) {
        if (auto* match = dynamic_cast<T*>(item)) {
            return match;
        }
    }
    return nullptr;
}

bool countdownAtFinalMessage(Game& game)
{
    for (auto* item : game.scene()->items()) {
        auto* label = dynamic_cast<QGraphicsTextItem*>(item);
        if (label && label->toPlainText() == QStringLiteral("战斗开始!")) {
            return true;
        }
    }
    return false;
}
} // namespace

class GameTest : public QObject
{
    Q_OBJECT

    const QString originalDirectory = QDir::currentPath();
    std::unique_ptr<QTemporaryDir> workDir;

private slots:
    void init()
    {
        workDir = std::make_unique<QTemporaryDir>();
        QVERIFY(workDir->isValid());
        QVERIFY(QDir::setCurrent(workDir->path()));
    }

    void cleanup()
    {
        QVERIFY(QDir::setCurrent(originalDirectory));
        workDir.reset();
    }

    void economyAndSaveRoundTrip()
    {
        Game game;
        game.initialize();
        QCOMPARE(game.playerGold(), 10);
        auto initial = snapshot(game);
        QCOMPARE(initial["units"].toArray().size(), 5);
        initial["shop"] = QJsonArray{"战士", "战士", "弓手", "守卫", "法师"};
        initial["equipment"] = QJsonArray{"训练剑", "活力甲", "迅捷符", "法力护符"};
        writeSlot(QJsonDocument(initial).toJson());
        game.loadGame(1);
        game.buyShopUnit(0);
        QCOMPARE(game.playerGold(), 7);
        game.buyShopUnit(1);
        QCOMPARE(game.playerGold(), 4);
        game.equipSelectedUnit();
        const auto saved = snapshot(game);
        const auto army = saved["units"].toArray();
        QCOMPARE(army.size(), 5);
        QCOMPARE(army[0].toObject()["starLevel"].toInt(), 2);
        QCOMPARE(army[0].toObject()["equipmentNames"].toArray().size(), 1);
        QCOMPARE(saved["equipment"].toArray().size(), 3);
        game.saveGame(2);
        game.rerollShop();
        QCOMPARE(game.playerGold(), 2);
        game.loadGame(2);
        QCOMPARE(snapshot(game), saved);
        game.reset();
        const auto fresh = snapshot(game);
        QVERIFY(fresh["equipment"].toArray().isEmpty());
        QVERIFY(fresh["achievements"].toArray().isEmpty());
        QCOMPARE(fresh["units"], initial["units"]);
        QCOMPARE(fresh["player"], initial["player"]);
        game.levelUp();
        QCOMPARE(game.playerGold(), 4);
        QCOMPARE(snapshot(game)["player"].toObject()["level"].toInt(), 2);
    }

    void equipmentValues()
    {
        WarriorUnit warrior;
        const int attack = warrior.atk();
        const int health = warrior.maxHp();
        const int interval = warrior.attackInterval();
        Equipment(EquipmentType::TrainingSword).applyTo(&warrior);
        Equipment(EquipmentType::VitalityArmor).applyTo(&warrior);
        Equipment(EquipmentType::SwiftCharm).applyTo(&warrior);
        QCOMPARE(warrior.atk(), attack + 15);
        QCOMPARE(warrior.maxHp(), health + 150);
        QCOMPARE(warrior.hp(), health + 150);
        QCOMPARE(warrior.attackInterval(), interval - 1);

        ArcherUnit archer;
        const int mana = archer.maxMana();
        const Equipment amulet(EquipmentType::ManaAmulet);
        amulet.applyTo(&archer);
        QCOMPARE(archer.maxMana(), mana - 30);
        amulet.applyTo(&archer);
        QCOMPARE(archer.maxMana(), 20);
    }

    void damagedSavesPreserveSession()
    {
        Game game;
        game.initialize();
        game.buyShopUnit(0);
        const auto before = snapshot(game);
        QPointer<UnitItem> oldItem = firstItem<UnitItem>(game);
        QVERIFY(oldItem);
        // Alter an early field to catch partially applied loads, then corrupt the last unit.
        auto other = before;
        auto player = other["player"].toObject();
        player["gold"] = 99;
        other["player"] = player;
        QList<QByteArray> cases{"", "{", "not json", "[]", "{}", R"({"version":2,"player":{}})"};
        auto invalid = other;
        invalid["version"] = 999;
        cases.append(QJsonDocument(invalid).toJson());
        invalid = other;
        invalid["equipment"] = QJsonArray{"missing item"};
        cases.append(QJsonDocument(invalid).toJson());
        invalid = other;
        invalid.remove("units");
        cases.append(QJsonDocument(invalid).toJson());
        const auto army = other["units"].toArray();
        for (const auto& loc : {QJsonObject{{"type", "bench"}, {"slot", 8}},
                                QJsonObject{{"type", "board"}, {"x", 0}, {"y", 7}},
                                QJsonObject{{"type", "bench"}, {"slot", 0}}, QJsonObject{}}) {
            auto broken = army;
            auto last = broken.last().toObject();
            last["location"] = loc;
            broken[broken.size() - 1] = last;
            other["units"] = broken;
            cases.append(QJsonDocument(other).toJson());
        }
        for (const auto& bytes : cases) {
            writeSlot(bytes);
            game.loadGame(1);
            QVERIFY(oldItem);
            QCOMPARE(snapshot(game), before);
        }
        game.rerollShop();
        QCOMPARE(game.playerGold(), 5);
    }

    void legacyAndVersionOne()
    {
        Game game;
        game.initialize();
        writeSlot("PLAYER 90 18 2 5 3 1 0\nSHOP|Warrior||||\nEQUIPMENT|Training Sword\n"
                  "UNIT|Warrior|1|120|120|14|1|80|0|BOARD:1:6\n"
                  "UNIT|Mage|1|70|70|22|3|100|0|BENCH:7\n", "savegame_1.txt");
        QVERIFY(game.hasSaveSlot(1));
        game.loadGame(1);
        auto save = snapshot(game);
        QCOMPARE(game.playerGold(), 18);
        QCOMPARE(save["equipment"].toArray().size(), 1);
        QCOMPARE(save["units"].toArray().size(), 2);
        QCOMPARE(save["units"].toArray()[1].toObject()["location"].toObject()["slot"].toInt(), 7);
        writeSlot("PLAYER 30 1 2 5 3\nUNIT|Mage|1", "savegame_1.txt");
        game.loadGame(1);
        QCOMPARE(snapshot(game), save);

        save["version"] = 1;
        save.remove("equipment");
        save.remove("achievements");
        save.remove("shop");
        writeSlot(QJsonDocument(save).toJson());
        game.reset();
        game.loadGame(1);
        const auto migrated = snapshot(game);
        QCOMPARE(migrated["version"].toInt(), 2);
        QCOMPARE(migrated["units"], save["units"]);
        QCOMPARE(migrated["player"], save["player"]);
        QVERIFY(migrated["equipment"].toArray().isEmpty());
    }

    void resetDuringCountdown()
    {
        Game game;
        game.initialize();
        game.startCombat();
        QTRY_VERIFY_WITH_TIMEOUT(countdownAtFinalMessage(game), 4000);
        QPointer<BattleOverlay> first = firstItem<BattleOverlay>(game);
        QVERIFY(first);
        game.reset();
        QVERIFY(first.isNull());
        game.startCombat();
        QTest::qWait(700);
        QCOMPARE(game.phase(), GamePhase::PreCombat);
        game.reset();
        QTest::qWait(3000);
        QCOMPARE(game.phase(), GamePhase::Prepare);
        QCOMPARE(game.playerGold(), 10);
    }

    void loadDuringCombat()
    {
        Game game;
        game.initialize();
        game.rerollShop();
        game.saveGame(2);
        const auto original = snapshot(game);
        game.reset();
        game.startCombat();
        QTRY_COMPARE_WITH_TIMEOUT(game.phase(), GamePhase::Combat, 5000);
        writeSlot("not a save");
        game.loadGame(1);
        QCOMPARE(game.phase(), GamePhase::Combat);
        game.loadGame(2);
        QTest::qWait(750);
        QCOMPARE(game.phase(), GamePhase::Prepare);
        QCOMPARE(snapshot(game), original);
    }

    void defeatAndBenchLayout()
    {
        Game game;
        game.initialize();
        auto save = snapshot(game);
        auto army = save["units"].toArray();
        auto weak = army.first().toObject();
        weak["hp"] = 1;
        weak["maxHp"] = 1;
        weak["atk"] = 1;
        weak["location"] = QJsonObject{{"type", "board"}, {"x", 5}, {"y", 4}};
        auto reserve = army.last().toObject();
        reserve["location"] = QJsonObject{{"type", "bench"}, {"slot", 7}};
        save["units"] = QJsonArray{weak, reserve};
        writeSlot(QJsonDocument(save).toJson());
        game.loadGame(1);
        game.startCombat();
        QTRY_COMPARE_WITH_TIMEOUT(game.phase(), GamePhase::PostCombat, 20000);
        QTRY_COMPARE_WITH_TIMEOUT(game.phase(), GamePhase::Prepare, 5000);
        const auto result = snapshot(game);
        const auto player = result["player"].toObject();
        QCOMPARE(player["hp"].toInt(), 90);
        QCOMPARE(player["currentRound"].toInt(), 1);
        QCOMPARE(player["lossStreak"].toInt(), 1);
        QCOMPARE(player["gold"].toInt(), 13);
        QCOMPARE(result["shop"], save["shop"]);
        QCOMPARE(result["units"], save["units"]);
        QVERIFY(result["equipment"].toArray().isEmpty());
    }

    void resultInterruption_data()
    {
        QTest::addColumn<QString>("action");
        QTest::newRow("reset-during-animation") << QString("reset");
        QTest::newRow("load-during-animation") << QString("load");
        QTest::newRow("failed-load-continues-round") << QString("invalid");
    }

    void resultInterruption()
    {
        QFETCH(QString, action);
        Game game;
        game.initialize();
        game.rerollShop();
        game.saveGame(1);
        const auto original = snapshot(game);
        game.reset();
        game.startCombat();
        QTRY_COMPARE_WITH_TIMEOUT(game.phase(), GamePhase::PostCombat, 35000);
        QPointer<BattleOverlay> result = firstItem<BattleOverlay>(game);
        QVERIFY(result);
        QCOMPARE(game.playerGold(), 16);
        if (action == "reset") {
            game.reset();
        } else {
            if (action == "invalid") {
                writeSlot("{");
            }
            game.loadGame(1);
        }

        if (action == "invalid") {
            QVERIFY(result);
            QCOMPARE(game.phase(), GamePhase::PostCombat);
            QTRY_COMPARE_WITH_TIMEOUT(game.phase(), GamePhase::Prepare, 5000);
            const auto next = snapshot(game);
            QCOMPARE(next["player"].toObject()["currentRound"].toInt(), 2);
            QCOMPARE(next["equipment"].toArray().size(), 1);
            QCOMPARE(next["units"], original["units"]);
        } else {
            QVERIFY(result.isNull());
            QCOMPARE(game.phase(), GamePhase::Prepare);
            const auto after = snapshot(game);
            QVERIFY(after["equipment"].toArray().isEmpty());
            if (action == "load") {
                QCOMPARE(after, original);
            } else {
                QCOMPARE(game.playerGold(), 10);
            }
            // Run past the old 2.8 s timeout, including all pending animation events.
            QTest::qWait(3300);
            QCOMPARE(game.phase(), GamePhase::Prepare);
            QCOMPARE(snapshot(game), after);
        }
    }
};

QTEST_MAIN(GameTest)
#include "game_test.moc"
