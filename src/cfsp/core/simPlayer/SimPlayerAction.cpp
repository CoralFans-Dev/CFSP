#include "SimPlayer.h"
#include "cfsp/base/Schedule.h"
#include "cfsp/core/helper/CFSPHelperManager.h"
#include "cfsp/core/simPlayer/SpDriver.h"
#include "ll/api/i18n/I18n.h"
#include "mc/world/actor/player/Inventory.h"
#include "mc/world/actor/player/PlayerInventory.h"
#include "mc/world/gamemode/GameMode.h"
#include "mc/world/gamemode/InteractionResult.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/phys/HitResult.h"
#include <memory>

#include "mc/world/level/block/Block.h"
#include "mc/world/level/material/Material.h"

namespace coral_fans::cfsp::simulated_player {
base::OperateResult SimPlayer::attack(int times, int interval) {
    using ll::i18n_literals::operator""_tr;
    if (!this->mSimPlayer) [[unlikely]]
        return base::OperateResult::error("manager.error.loseSimplayer"_tr());
    if (this->mSimPlayer->isDead()) [[unlikely]]
        return base::OperateResult::error("manager.fail.spIsDead"_tr());
    if (!this->isFree()) return base::OperateResult::error("manager.fail.spIsBusy"_tr());
    if (times < 0) times = 0;
    if (interval < 1) interval = 1;
    this->mTaskid = base::Schedule::getInstance().getSchedule()->add(interval, [times, this](unsigned long long t) {
        if (!this->mSimPlayer) [[unlikely]]
            return false;
        this->reapplyLook();
        driver::current().attack(*this->mSimPlayer);
        return !times || t < static_cast<unsigned long long>(times);
    });
    return base::OperateResult::success("manager.success.operate"_tr());
}

base::OperateResult SimPlayer::build(int times, int interval) {
    using ll::i18n_literals::operator""_tr;
    if (!this->mSimPlayer) [[unlikely]]
        return base::OperateResult::error("manager.error.loseSimplayer"_tr());
    if (this->mSimPlayer->isDead()) [[unlikely]]
        return base::OperateResult::error("manager.fail.spIsDead"_tr());
    if (!this->isFree()) return base::OperateResult::error("manager.fail.spIsBusy"_tr());
    if (times < 0) times = 0;
    if (interval < 1) interval = 1;
    this->mTaskid = base::Schedule::getInstance().getSchedule()->add(interval, [times, this](unsigned long long t) {
        if (!this->mSimPlayer) [[unlikely]]
            return false;
        this->reapplyLook();
        const auto& hit =
            this->mSimPlayer
                ->traceRay(5.25f, false, true, [](const class BlockSource&, const class Block& block, bool) {
                    return !block.mBlockType->mMaterial->mLiquid;
                });
        if (hit.mType == HitResultType::Tile) {
            helper::CFSPHelperManager::getInstance().buildMutex = true;
            [[maybe_unused]] InteractionResult tem              = this->mSimPlayer->mGameMode->useItemOn(
                this->mSimPlayer->mInventory->mInventory->mItems.get()[0],
                hit.mBlock,
                hit.mFacing,
                hit.mPos,
                HandSlot::Mainhand,
                &this->mSimPlayer->getDimensionBlockSource().getBlock(hit.mBlock),
                true
            );
            helper::CFSPHelperManager::getInstance().buildMutex = false;
        }
        return !times || t < static_cast<unsigned long long>(times);
    });
    return base::OperateResult::success("manager.success.operate"_tr());
}

base::OperateResult SimPlayer::interact(int times, int interval) {
    using ll::i18n_literals::operator""_tr;
    if (!this->mSimPlayer) [[unlikely]]
        return base::OperateResult::error("manager.error.loseSimplayer"_tr());
    if (this->mSimPlayer->isDead()) [[unlikely]]
        return base::OperateResult::error("manager.fail.spIsDead"_tr());
    if (!this->isFree()) return base::OperateResult::error("manager.fail.spIsBusy"_tr());
    if (times < 0) times = 0;
    if (interval < 1) interval = 1;
    this->mTaskid = base::Schedule::getInstance().getSchedule()->add(interval, [times, this](unsigned long long t) {
        if (!this->mSimPlayer) [[unlikely]]
            return false;
        this->reapplyLook();
        driver::current().interact(*this->mSimPlayer);
        return !times || t < static_cast<unsigned long long>(times);
    });
    return base::OperateResult::success("manager.success.operate"_tr());
}

base::OperateResult SimPlayer::jump(int times, int interval) {
    using ll::i18n_literals::operator""_tr;
    if (!this->mSimPlayer) [[unlikely]]
        return base::OperateResult::error("manager.error.loseSimplayer"_tr());
    if (this->mSimPlayer->isDead()) [[unlikely]]
        return base::OperateResult::error("manager.fail.spIsDead"_tr());
    if (!this->isFree()) return base::OperateResult::error("manager.fail.spIsBusy"_tr());
    if (times < 0) times = 0;
    if (interval < 1) interval = 1;
    this->mTaskid = base::Schedule::getInstance().getSchedule()->add(interval, [times, this](unsigned long long t) {
        if (!this->mSimPlayer) [[unlikely]]
            return false;
        driver::current().jump(*this->mSimPlayer);
        return !times || t < static_cast<unsigned long long>(times);
    });
    return base::OperateResult::success("manager.success.operate"_tr());
}

base::OperateResult SimPlayer::use(int _long, int times, int interval) {
    using ll::i18n_literals::operator""_tr;
    if (!this->mSimPlayer) [[unlikely]]
        return base::OperateResult::error("manager.error.loseSimplayer"_tr());
    if (this->mSimPlayer->isDead()) [[unlikely]]
        return base::OperateResult::error("manager.fail.spIsDead"_tr());
    if (!this->isFree()) return base::OperateResult::error("manager.fail.spIsBusy"_tr());
    if (_long < 1) _long = 0;
    if (times < 0) times = 0;
    if (interval < 1) interval = 1;
    this->mTaskid =
        base::Schedule::getInstance().getSchedule()->add(1, [_long, times, interval, this](unsigned long long t) {
            if (!this->mSimPlayer) [[unlikely]]
                return false;
            auto period = static_cast<unsigned long long>(interval) + _long;
            // Without a hold duration, wait once and then keep holding until stopped.
            auto index = _long ? t % period : t;
            if (t && !index) {
                // simPlayer->simulateStopUsingItem();
                this->mSimPlayer->releaseUsingItem();
                return !times || t / period < static_cast<unsigned long long>(times);
            }
            if (index >= (unsigned long long)interval) {
                this->reapplyLook();
                driver::current().useItem(*this->mSimPlayer);
            }
            return true;
        });
    return base::OperateResult::success("manager.success.operate"_tr());
}

base::OperateResult SimPlayer::destroy(int _long, int times, int interval) {
    using ll::i18n_literals::operator""_tr;
    if (!this->mSimPlayer) [[unlikely]]
        return base::OperateResult::error("manager.error.loseSimplayer"_tr());
    if (this->mSimPlayer->isDead()) [[unlikely]]
        return base::OperateResult::error("manager.fail.spIsDead"_tr());
    if (!this->isFree()) return base::OperateResult::error("manager.fail.spIsBusy"_tr());
    if (_long < 1) _long = 0;
    if (times < 0) times = 0;
    if (interval < 1) interval = 1;
    this->mTaskid =
        base::Schedule::getInstance().getSchedule()->add(1, [_long, times, interval, this](unsigned long long t) {
            if (!this->mSimPlayer) [[unlikely]]
                return false;
            auto period = static_cast<unsigned long long>(interval) + _long;
            // Without a hold duration, wait once and then keep holding until stopped.
            auto index = _long ? t % period : t;
            if (t && !index) {
                driver::current().stopDestroyingBlock(*this->mSimPlayer);
                return !times || t / period < static_cast<unsigned long long>(times);
            }
            if (index >= (unsigned long long)interval) {
                this->reapplyLook();
                auto hit =
                    this->mSimPlayer
                        ->traceRay(5.25f, false, true, [](const class BlockSource&, const class Block& block, bool) {
                            return !block.mBlockType->mMaterial->mLiquid;
                        });
                if (hit.mType == HitResultType::Tile)
                    driver::current().destroyBlock(*this->mSimPlayer, hit.mBlock, static_cast<uchar>(hit.mFacing));
                else if (this->mSimPlayer->mDestroyingBlock) driver::current().stopDestroyingBlock(*this->mSimPlayer);
            }
            return true;
        });
    return base::OperateResult::success("manager.success.operate"_tr());
}
} // namespace coral_fans::cfsp::simulated_player