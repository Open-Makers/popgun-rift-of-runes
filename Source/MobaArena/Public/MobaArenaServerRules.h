#pragma once

#include "CoreMinimal.h"
#include "PopgunTypes.h"

class UPopgunClientComponent;

enum class EMobaRulesState : uint8
{
	Unloaded,
	Ready,
	Failed,
};

struct MOBAARENA_API FMobaAbilityRule
{
	float RangeCm = 0.0f;
	float AoeRadiusCm = 0.0f;
	float ManaCost = 0.0f;
	float CooldownSecs = 0.0f;
};

struct MOBAARENA_API FMobaItemRule
{
	int32 Id = 0;
	int32 Cost = 0;
	float BonusHp = 0.0f;
	float BonusDamage = 0.0f;
	float BonusSpeed = 0.0f;
	float BonusMana = 0.0f;
	float CdrPct = 0.0f;
};

/**
 * Authoritative MOBA gameplay rules populated strictly from server Control::GameConfig.
 * Fails closed when any required key is missing, invalid, or times out — no hardcoded defaults.
 */
struct MOBAARENA_API FMobaServerRules
{
	static constexpr int32 NumAbilities = 4;
	static constexpr int32 NumItems = 4;
	static constexpr float MetersToCm = 100.0f;
	static constexpr double DefaultLoadTimeoutSec = 5.0;

	float HeroAttackRangeCm = 0.0f;
	float HeroVisionRadiusM = 0.0f;
	float MinionVisionRadiusM = 0.0f;
	float TowerVisionRadiusM = 0.0f;
	float TowerRangeCm = 0.0f;

	FMobaAbilityRule Abilities[NumAbilities];
	FMobaItemRule Items[NumItems];

	void Reset();
	EMobaRulesState GetState() const { return State; }
	bool IsReady() const { return State == EMobaRulesState::Ready; }
	bool IsFailed() const { return State == EMobaRulesState::Failed; }
	const FString& GetFailureReason() const { return FailureReason; }

	EMobaRulesState PollFromClient(
		const UPopgunClientComponent& Client,
		double ElapsedConnectedSec,
		double TimeoutSec = DefaultLoadTimeoutSec);

	EMobaRulesState PollFromResolver(
		TFunctionRef<uint8(const ANSICHAR*, double&)> Lookup,
		double ElapsedConnectedSec,
		double TimeoutSec = DefaultLoadTimeoutSec);

	float GetVisionRadiusMeters(EPopgunMobaUnitKind Kind) const;
	static FString FormatItemStats(const FMobaItemRule& Item);

	// Test-only scoped override so automation tests can inject authoritative rules without a live server.
	struct MOBAARENA_API FScopedTestOverride
	{
		explicit FScopedTestOverride(const FMobaServerRules& InRules);
		~FScopedTestOverride();

		FScopedTestOverride(const FScopedTestOverride&) = delete;
		FScopedTestOverride& operator=(const FScopedTestOverride&) = delete;

	private:
		const FMobaServerRules* Previous = nullptr;
	};

	static const FMobaServerRules* GetTestOverride();

private:
	EMobaRulesState State = EMobaRulesState::Unloaded;
	FString FailureReason;
};
