#include "SpDriverSim.h"

#include "cfsp/core/fix/CFSPFixManager.h"
#include "cfsp/core/manager/CFSPManager.h"
#include "cfsp/core/simPlayer/SimPlayer.h"

#include "ll/api/memory/Hook.h"
#include "ll/api/service/Bedrock.h"
#include "mc/deps/core/math/Vec2.h"
#include "mc/deps/shared_types/legacy/actor/ActorDamageCause.h"
#include "mc/entity/components/ActorRotationComponent.h"
#include "mc/legacy/ActorUniqueID.h"
#include "mc/scripting/modules/gametest/ScriptNavigationResult.h"
#include "mc/server/SimulatedPlayer.h"
#include "mc/server/sim/LookDuration.h"
#include "mc/server/sim/VoidMoveIntent.h"
#include "mc/world/Minecraft.h"
#include "mc/world/actor/ActorHurtResult.h"
#include "mc/world/gamemode/InteractionResult.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/phys/HitResult.h"

#include <cmath>
#include <utility>
#include <variant>

namespace coral_fans::cfsp::simulated_player::driver {

namespace {

// Every ServerPlayer handed to this driver was created by login() below.
SimulatedPlayer& sim(ServerPlayer& player) { return static_cast<SimulatedPlayer&>(player); }

constexpr float kRadToDeg = 57.29577951308232f;

// Points the player's head at pos. A SimulatedPlayer only ever reports its yaw: BDS
// rewrites the rotation of one of these players outside of our control and drops the
// pitch every time, which leaves every action that uses the view (traceRay, attack,
// interact) firing horizontally. Writing the rotation component ourselves is the only
// way to get a pitch in, and it has to be redone (see the tick hook below).
void applyLook(SimulatedPlayer& player, Vec3 const& pos) {
    Vec3  d     = pos - player.getHeadPos();
    float horiz = std::sqrt(d.x * d.x + d.z * d.z);
    if (horiz < 1e-4f && std::abs(d.y) < 1e-4f) return; // looking at our own head
    // Vanilla convention: +pitch looks down, yaw 0 faces south.
    float pitch = -std::atan2(d.y, horiz) * kRadToDeg;
    float yaw   = horiz >= 1e-4f ? std::atan2(-d.x, d.z) * kRadToDeg : static_cast<float>(player.getRotation().y);
    player.mBuiltInComponents->mActorRotationComponent->mRot = Vec2{pitch, yaw};
}

} // namespace

// Re-points every fake player that was told to keep looking somewhere, after BDS has
// had its say about the rotation. Hooking the tick is the only place that runs after
// the engine's own update of a simulated player.
LL_TYPE_INSTANCE_HOOK(
    CFSPKeepLookHook,
    ll::memory::HookPriority::Normal,
    SimulatedPlayer,
    &SimulatedPlayer::tick,
    bool,
    ::BlockSource& region
) {
    bool result = origin(region);
    if (auto cfsp = manager::CFSPManager::getInstance().tryGetCFSP(this); cfsp.has_value()) {
        cfsp.value()->reapplyLook();
    }
    return result;
}

void SimulatedDriver::init() { CFSPKeepLookHook::hook(); }

void SimulatedDriver::shutdown() { CFSPKeepLookHook::unhook(); }

bool SimulatedDriver::login(
    std::string const&        name,
    std::string const&        xuid,
    std::optional<int64>      uniqueId,
    std::optional<LoginSpawn> spawn,
    LoginCallbacks            callbacks
) {
    auto mc = ll::service::getMinecraft();
    if (!mc) return false;
    auto handler = mc->getServerNetworkHandler();
    if (!handler) return false;

    // Create the player where it should end up. Letting it appear at the default spawn
    // and teleporting afterwards would be a cross-dimension teleport, which BDS moves
    // by 1.62 blocks (see SimPlayer::tp) and which would expose the player at the wrong
    // place for a moment.
    Vec3          pos = spawn ? spawn->pos : Vec3{0, 0, 0};
    DimensionType dim = spawn ? spawn->dim : DimensionType(0);

    fix::CFSPFixManager::getInstance().createSpMutex = true;
    auto* simPlayer                                  = SimulatedPlayer::create(
        name,
        pos,
        {0, 0, 0},
        {0, 0},
        false,
        dim,
        handler,
        xuid,
        uniqueId.has_value() ? std::optional<ActorUniqueID>(ActorUniqueID(uniqueId.value())) : std::nullopt
    );
    fix::CFSPFixManager::getInstance().createSpMutex = false;

    if (!simPlayer) return false;
    if (callbacks.onReady) callbacks.onReady(*simPlayer);
    return true;
}

void SimulatedDriver::logout(std::string const&, ServerPlayer* player) {
    if (!player) return;
    auto& simPlayer = sim(*player);
    simPlayer.disconnect();
    simPlayer.remove();
    simPlayer.setGameTestHelper(nullptr);
}

bool SimulatedDriver::isSimPlayer(Player const& player) const { return player.isSimulatedPlayer(); }

// Nothing but our own save is used for a SimulatedPlayer.
std::string SimulatedDriver::storageKey(ServerPlayer&) const { return {}; }

void SimulatedDriver::purgeStorage(std::string const&) {}

// The gametest helpers look along the player's view too, but BDS drops the pitch of a
// SimulatedPlayer (so they only ever fired horizontally, see applyLook) and they report
// what they did even when that was nothing. Trace and act here instead, the way the
// protocol driver does, so the result reflects the view the player really has.
bool SimulatedDriver::attack(ServerPlayer& player) {
    if (!player.isAlive()) return false;
    auto hit = player.traceRay(player.isCreative() ? 5.0f : 3.0f, true, true);
    if (hit.mType != HitResultType::Entity) return false;
    auto* target = hit.getEntity();
    if (!target || target == &player) return false;
    player.attack(*target, SharedTypes::Legacy::ActorDamageCause::EntityAttack);
    return true;
}

bool SimulatedDriver::interact(ServerPlayer& player) {
    if (!player.isAlive()) return false;
    auto hit = player.traceRay(5.0f, true, true);
    if (hit.mType == HitResultType::Entity) {
        auto* target = hit.getEntity();
        if (!target || target == &player) return false;
        player.interact(*target, Vec3::ZERO(), HandSlot::Mainhand);
        return true;
    }
    if (hit.mType == HitResultType::Tile) {
        BlockPos pos = hit.mBlock;
        return player.getDimensionBlockSource()
            .getBlock(pos)
            .use(player, pos, static_cast<uchar>(hit.mFacing), HandSlot::Mainhand, std::nullopt);
    }
    return false;
}

bool SimulatedDriver::jump(ServerPlayer& player) { return sim(player).simulateJump(); }

bool SimulatedDriver::useItem(ServerPlayer& player) { return sim(player).simulateUseItem(); }

void SimulatedDriver::stopUsingItem(ServerPlayer& player) { sim(player).simulateStopUsingItem(); }

bool SimulatedDriver::destroyBlock(ServerPlayer& player, BlockPos const& pos, uchar face) {
    return sim(player).simulateDestroyBlock(pos, static_cast<ScriptModuleMinecraft::ScriptFacing>(face));
}

void SimulatedDriver::stopDestroyingBlock(ServerPlayer& player) { sim(player).simulateStopDestroyingBlock(); }

void SimulatedDriver::stopInteracting(ServerPlayer& player) { sim(player).simulateStopInteracting(); }

void SimulatedDriver::stopMoving(ServerPlayer& player) { sim(player).simulateStopMoving(); }

void SimulatedDriver::lookAt(ServerPlayer& player, Vec3 const& pos) {
    auto& simPlayer = sim(player);
    // Keep the intent too: the engine then also turns the head on its own, which is what
    // a client watching the player sees.
    simPlayer.simulateLookAt(pos, sim::LookDuration::Instant);
    applyLook(simPlayer, pos);
}

void SimulatedDriver::keepLook(ServerPlayer& player, Vec3 const& pos) {
    auto& simPlayer = sim(player);
    // A player that is walking faces where it walks.
    if (!std::holds_alternative<sim::VoidMoveIntent>(simPlayer.mSimulatedMovement->mType.get())) return;
    applyLook(simPlayer, pos);
}

void SimulatedDriver::moveTo(ServerPlayer& player, Vec3 const& pos, float speed) {
    sim(player).simulateMoveToLocation(pos, speed, false);
}

void SimulatedDriver::navTo(ServerPlayer& player, Vec3 const& pos, float speed) {
    sim(player).simulateNavigateToLocation(pos, speed);
}

void SimulatedDriver::chat(ServerPlayer& player, std::string const& message) { sim(player).simulateChat(message); }

bool SimulatedDriver::respawn(ServerPlayer& player) { return sim(player).simulateRespawn(); }

void SimulatedDriver::setSneaking(ServerPlayer& player, bool value) { player.setSneaking(value); }

void SimulatedDriver::setSprinting(ServerPlayer& player, bool value) { player.setSprinting(value); }

void SimulatedDriver::setSwimming(ServerPlayer& player, bool value) {
    if (value) player.startSwimming();
    else player.stopSwimming();
}

// The ability change alone is enough for a SimulatedPlayer.
void SimulatedDriver::setFlying(ServerPlayer&, bool) {}

} // namespace coral_fans::cfsp::simulated_player::driver
