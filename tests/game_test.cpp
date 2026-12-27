#include "core/game.h"
#include "gui/battleoverlay.h"
#include "gui/gamewindow.h"
#include "gui/unititem.h"
#include <QDir>
#include <QFile>
#include <QGraphicsScene>
#include <QGraphicsTextItem>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QPushButton>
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

    void populationCap()
    {
        GameWindow window;
        auto* game = window.findChild<Game*>();
        auto* upgrade = window.findChild<QPushButton*>("levelUpButton");
        QVERIFY(game && upgrade);
        auto save = snapshot(*game);
        auto player = save["player"].toObject();
        player["gold"] = 100;
        save["player"] = player;
        writeSlot(QJsonDocument(save).toJson());
        game->loadGame(1);
        for (int cost : {6, 8, 10, 12}) {
            QVERIFY(upgrade->isEnabled());
            QCOMPARE(game->levelUpCost(), cost);
            upgrade->click();
        }

        const auto capped = snapshot(*game);
        QCOMPARE(capped["player"].toObject()["populationLimit"].toInt(), 8);
        QCOMPARE(capped["player"].toObject()["level"].toInt(), 5);
        QCOMPARE(game->playerGold(), 64);
        QVERIFY(game->maxLevelReached());
        QVERIFY(!upgrade->isEnabled());
        game->levelUp();
        QCOMPARE(snapshot(*game), capped);

        // 旧存档可能已超过 5 级，读档后也不能为满额的人口继续付费。
        player["level"] = 7;
        player["populationLimit"] = 8;
        save["player"] = player;
        writeSlot(QJsonDocument(save).toJson());
        game->reset();
        QVERIFY(upgrade->isEnabled());
        game->loadGame(1);
        QVERIFY(!upgrade->isEnabled());
        game->levelUp();
        QCOMPARE(snapshot(*game)["player"].toObject(), player);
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

    void recoverOldCombatSaves()
    {
        Game game;
        game.initialize();
        writeSlot("PLAYER 90 18 1 2 1\n"
                  "UNIT|Warrior|1|0|120|14|1|80|30|HIDDEN\n"
                  "UNIT|Mage|1|5|70|22|3|100|90|BOARD:5:0\n"
                  "UNIT|Archer|1|80|80|18|3|60|0|BOARD:0:7\n"
                  "UNIT|Guard|1|140|140|10|1|90|0|BENCH:0\n", "savegame_1.txt");
        game.loadGame(1);
        auto save = snapshot(game);
        auto army = save["units"].toArray();
        QCOMPARE(army.size(), 4);
        const auto location = [&army](int i) { return army[i].toObject()["location"].toObject(); };
        QCOMPARE(location(0)["type"].toString(), QStringLiteral("bench"));
        QCOMPARE(location(0)["slot"].toInt(), 1);
        QCOMPARE(army[0].toObject()["hp"].toInt(), 120);
        QCOMPARE(army[0].toObject()["mana"].toInt(), 0);
        QCOMPARE(location(1)["type"].toString(), QStringLiteral("board"));
        QVERIFY(location(1)["y"].toInt() >= Board::ROWS / 2);
        QCOMPARE(location(2)["x"].toInt(), 0);
        QCOMPARE(location(2)["y"].toInt(), 7);
        QCOMPARE(location(3)["slot"].toInt(), 0);

        // A version 2 save from the old defeat overlay has no surviving deployed unit.
        auto fallen = army[0].toObject();
        fallen["location"] = QJsonObject{{"type", "hidden"}};
        fallen["hp"] = 0;
        save["units"] = QJsonArray{fallen, army[3].toObject()};
        writeSlot(QJsonDocument(save).toJson());
        game.loadGame(1);
        army = snapshot(game)["units"].toArray();
        QCOMPARE(army.size(), 2);
        QCOMPARE(location(0)["type"].toString(), QStringLiteral("board"));
        QCOMPARE(army[0].toObject()["hp"].toInt(), 120);
        game.startCombat();
        QCOMPARE(game.phase(), GamePhase::PreCombat);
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
        const auto formation = snapshot(game);
        UnitItem* warrior = nullptr;
        for (auto* item : game.scene()->items()) {
            auto* piece = dynamic_cast<UnitItem*>(item);
            if (piece && piece->gridPos() == QPoint(0, 7)) {
                warrior = piece;
                break;
            }
        }
        QVERIFY(warrior);
        game.startCombat();
        QCOMPARE(snapshot(game), formation);
        QTRY_COMPARE_WITH_TIMEOUT(game.phase(), GamePhase::Combat, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(warrior->gridPos() != QPoint(0, 7), 2000);
        QCOMPARE(snapshot(game), formation);
        QCOMPARE(game.phase(), GamePhase::Combat);
        writeSlot("not a save");
        game.loadGame(1);
        QCOMPARE(game.phase(), GamePhase::Combat);
        game.loadGame(2);
        QTest::qWait(750);
        QCOMPARE(game.phase(), GamePhase::Prepare);
        QCOMPARE(snapshot(game), original);
    }

    void defeatAndBenchLayout_data()
    {
        QTest::addColumn<int>("startingHp");
        QTest::newRow("retry") << 100;
        QTest::newRow("last-life") << 10;
    }

    void defeatAndBenchLayout()
    {
        QFETCH(int, startingHp);
        GameWindow window;
        auto* model = window.findChild<Game*>();
        auto* start = window.findChild<QPushButton*>("primaryButton");
        auto* reset = window.findChild<QPushButton*>("resetButton");
        QVERIFY(model && start && reset);
        Game& game = *model;
        auto save = snapshot(game);
        auto before = save["player"].toObject();
        before["hp"] = startingHp;
        save["player"] = before;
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
        start->click();
        QVERIFY(!start->isEnabled());
        QTRY_COMPARE_WITH_TIMEOUT(game.phase(), GamePhase::PostCombat, 20000);
        game.saveGame(2);
        const auto expectedPhase = startingHp == 10 ? GamePhase::GameOver : GamePhase::Prepare;
        QTRY_COMPARE_WITH_TIMEOUT(game.phase(), expectedPhase, 5000);
        const auto result = snapshot(game);
        const auto player = result["player"].toObject();
        QCOMPARE(player["hp"].toInt(), startingHp - 10);
        QCOMPARE(player["currentRound"].toInt(), 1);
        QCOMPARE(player["lossStreak"].toInt(), 1);
        QCOMPARE(player["gold"].toInt(), 13);
        QCOMPARE(result["shop"], save["shop"]);
        QCOMPARE(result["units"], save["units"]);
        QVERIFY(result["equipment"].toArray().isEmpty());
        QCOMPARE(start->isEnabled(), expectedPhase == GamePhase::Prepare);
        if (expectedPhase == GamePhase::Prepare) {
            // 结算结束后再招募，应保存新的备战区内容。
            game.buyShopUnit(0);
            QCOMPARE(snapshot(game)["units"].toArray().size(), 3);
        }

        reset->click();
        QVERIFY(start->isEnabled());
        game.loadGame(2);
        QCOMPARE(game.phase(), expectedPhase);
        QCOMPARE(snapshot(game), result);
        if (expectedPhase == GamePhase::GameOver) {
            for (const auto* name : {"primaryButton", "shopButton", "levelUpButton", "equipButton"}) {
                auto* button = window.findChild<QPushButton*>(name);
                QVERIFY(button && !button->isEnabled());
            }
            for (const auto* name : {"resetButton", "saveButton", "loadButton"}) {
                auto* button = window.findChild<QPushButton*>(name);
                QVERIFY(button && button->isEnabled());
            }
            game.startCombat();
            game.buyShopUnit(0);
            game.rerollShop();
            game.levelUp();
            QCOMPARE(game.phase(), GamePhase::GameOver);
            QCOMPARE(snapshot(game), result);
            game.loadGame(1);
            QCOMPARE(game.phase(), GamePhase::Prepare);
        }
        start->click();
        QCOMPARE(game.phase(), GamePhase::PreCombat);
    }

    void saveVictoryBeforeHarvest()
    {
        Game game;
        game.initialize();
        auto save = snapshot(game);
        auto player = save["player"].toObject();
        player["currentRound"] = 2;
        save["player"] = player;
        auto warrior = save["units"].toArray().first().toObject();
        warrior["atk"] = 1000;
        warrior["range"] = 15;
        warrior["attackInterval"] = 2;
        warrior["equipmentNames"] = QJsonArray{"活力甲"};
        save["units"] = QJsonArray{warrior};
        save["shop"] = QJsonArray{"", "", "", "", ""};
        writeSlot(QJsonDocument(save).toJson());
        game.loadGame(1);
        game.startCombat();
        QTRY_COMPARE_WITH_TIMEOUT(game.phase(), GamePhase::PostCombat, 10000);
        game.saveGame(2);
        QTRY_COMPARE_WITH_TIMEOUT(game.phase(), GamePhase::Prepare, 5000);
        const auto next = snapshot(game);
        QCOMPARE(next["player"].toObject()["currentRound"].toInt(), 3);
        QCOMPARE(game.playerGold(), 19); // 10 + 5 victory + 1 interest + 3 harvest
        QCOMPARE(next["equipment"].toArray().size(), 1);
        QCOMPARE(next["units"], save["units"]);
        QVERIFY(next["shop"] != save["shop"]);
        game.reset();
        game.loadGame(2);
        QCOMPARE(snapshot(game), next);
        game.loadGame(2);
        QCOMPARE(snapshot(game), next);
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
