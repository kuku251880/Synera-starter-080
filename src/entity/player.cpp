#include "player.h"
#include "core/gameconstants.h"

Player::Player()
    : m_hp(GameConstants::kInitialPlayerHp)
    , m_gold(GameConstants::kInitialPlayerGold)
    , m_level(1)
    , m_populationLimit(GameConstants::kInitialPopulation)
    , m_currentRound(1)
    , m_winStreak(0)
    , m_lossStreak(0)
{}

void Player::addUnit(int unitId)
{
    m_ownedUnitIds.insert(unitId);
}

void Player::removeUnit(int unitId)
{
    m_ownedUnitIds.remove(unitId);
}

void Player::clearUnits()
{
    m_ownedUnitIds.clear();
}

bool Player::ownsUnit(int unitId) const
{
    return m_ownedUnitIds.contains(unitId);
}
