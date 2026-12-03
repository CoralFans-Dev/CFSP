#include "SimPlayer.h"
#include "cfsp/base/Schedule.h"
#include "cfsp/core/helper/CFSPHelperManager.h"
#include "ll/api/i18n/I18n.h"
#include "mc/deps/shared_types/legacy/actor/ActorDamageCause.h"
#include "mc/world/actor/ActorHurtResult.h"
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
        // The gametest helper ignores the player's vertical look and reports success even
        // when it did nothing; trace and attack directly, the way a real client would.
        this->reapplyLook();
        if (this->mSimPlayer->isAlive()) {
            auto hit = this->mSimPlayer->traceRay(this->mSimPlayer->isCreative() ? 5.0f : 3.0f, true, true);
            if (hit.mType == HitResultType::Entity) {
                if (auto* target = hit.getEntity(); target && target != this->mSimPlayer)
                    this->mSimPlayer->attack(*target, SharedTypes::Legacy::ActorDamageCause::EntityAttack);
            }
        }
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
            this->mSimPlayer->traceRay(5.25f, false, true, [](const class BlockSource&, const class Block& block, bool) {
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
        // Same reason as attack: the gametest helper reads the engine's view, which has
        // lost the pitch, so trace and interact here instead.
        this->reapplyLook();
        // A downward look starts the ray inside the player's own AABB, so ask for actors
        // first (a mob or another player may be what is being used) and fall back to a
        // block-only ray when that is all the player hits. Without the fallback nothing
        // happened at all while looking at anything below the eyes.
        auto hit = this->mSimPlayer->traceRay(5.0f, true, true);
        if (hit.mType == HitResultType::Entity) {
            if (auto* target = hit.getEntity(); target && target != this->mSimPlayer) {
                this->mSimPlayer->interact(*target, Vec3::ZERO(), HandSlot::Mainhand);
                return !times || t < static_cast<unsigned long long>(times);
            }
        }
        if (hit.mType != HitResultType::Tile) hit = this->mSimPlayer->traceRay(5.0f, false, true);
        if (hit.mType == HitResultType::Tile) {
            BlockPos pos = hit.mBlock;
            this->mSimPlayer->getDimensionBlockSource()
                .getBlock(pos)
                .use(*this->mSimPlayer, pos, static_cast<uchar>(hit.mFacing), HandSlot::Mainhand, std::nullopt);
        }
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
        this->mSimPlayer->simulateJump();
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
                this->mSimPlayer->simulateUseItem();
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
                this->mSimPlayer->simulateStopDestroyingBlock();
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
                    this->mSimPlayer->simulateDestroyBlock(
                        hit.mBlock,
                        static_cast<ScriptModuleMinecraft::ScriptFacing>(hit.mFacing)
                    );
                else if (this->mSimPlayer->mDestroyingBlock) this->mSimPlayer->simulateStopDestroyingBlock();
            }
            return true;
        });
    return base::OperateResult::success("manager.success.operate"_tr());
}
} // namespace coral_fans::cfsp::simulated_player