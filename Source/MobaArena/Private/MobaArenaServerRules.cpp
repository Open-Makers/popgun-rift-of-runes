#include "MobaArenaServerRules.h"
#include "MobaArenaModule.h"
#include "PopgunClientComponent.h"

namespace
{
	const FMobaServerRules* GActiveTestOverride = nullptr;

	enum class EKeyReadResult : uint8
	{
		Ok,
		NotReady,
		Failed,
	};

	EKeyReadResult ReadCheckedKey(
		TFunctionRef<uint8(const ANSICHAR*, double&)> Lookup,
		const ANSICHAR* Key,
		bool bRequirePositive,
		double MaxValue,
		double& OutValue,
		FString& OutError)
	{
		double Raw = 0.0;
		const uint8 Code = Lookup(Key, Raw);
		if (Code == 1)
		{
			return EKeyReadResult::NotReady;
		}
		if (Code != 0)
		{
			const TCHAR* Reason = (Code == 2) ? TEXT("missing key")
				: (Code == 3) ? TEXT("wrong value type")
				: TEXT("invalid lookup argument");
			OutError = FString::Printf(TEXT("Server GameConfig error for '%s' (%s, code=%u)."), UTF8_TO_TCHAR(Key), Reason, Code);
			return EKeyReadResult::Failed;
		}
		if (!FMath::IsFinite(Raw))
		{
			OutError = FString::Printf(TEXT("Server GameConfig value for '%s' is not finite."), UTF8_TO_TCHAR(Key));
			return EKeyReadResult::Failed;
		}
		if (bRequirePositive ? (Raw <= 0.0) : (Raw < 0.0))
		{
			OutError = FString::Printf(
				TEXT("Server GameConfig value for '%s' out of range (%.4f)."),
				UTF8_TO_TCHAR(Key),
				Raw);
			return EKeyReadResult::Failed;
		}
		if (MaxValue > 0.0 && Raw > MaxValue)
		{
			OutError = FString::Printf(
				TEXT("Server GameConfig value for '%s' exceeds maximum (%.4f > %.4f)."),
				UTF8_TO_TCHAR(Key),
				Raw,
				MaxValue);
			return EKeyReadResult::Failed;
		}
		OutValue = Raw;
		return EKeyReadResult::Ok;
	}
}

void FMobaServerRules::Reset()
{
	HeroAttackRangeCm = 0.0f;
	HeroVisionRadiusM = 0.0f;
	MinionVisionRadiusM = 0.0f;
	TowerVisionRadiusM = 0.0f;
	TowerRangeCm = 0.0f;
	for (int32 i = 0; i < NumAbilities; ++i)
	{
		Abilities[i] = FMobaAbilityRule{};
	}
	for (int32 i = 0; i < NumItems; ++i)
	{
		Items[i] = FMobaItemRule{};
	}
	State = EMobaRulesState::Unloaded;
	FailureReason.Empty();
}

EMobaRulesState FMobaServerRules::PollFromClient(
	const UPopgunClientComponent& Client,
	double ElapsedConnectedSec,
	double TimeoutSec)
{
	return PollFromResolver(
		[&Client](const ANSICHAR* Key, double& OutVal) -> uint8
		{
			return Client.GetConfigF64(Key, OutVal);
		},
		ElapsedConnectedSec,
		TimeoutSec);
}

EMobaRulesState FMobaServerRules::PollFromResolver(
	TFunctionRef<uint8(const ANSICHAR*, double&)> Lookup,
	double ElapsedConnectedSec,
	double TimeoutSec)
{
	if (State == EMobaRulesState::Ready || State == EMobaRulesState::Failed)
	{
		return State;
	}

	auto HandleResult = [&](EKeyReadResult Res, const FString& Err) -> bool
	{
		if (Res == EKeyReadResult::Ok)
		{
			return true;
		}
		if (Res == EKeyReadResult::NotReady)
		{
			if (ElapsedConnectedSec >= TimeoutSec)
			{
				State = EMobaRulesState::Failed;
				FailureReason = FString::Printf(
					TEXT("Timed out after %.1fs waiting for authoritative server GameConfig."),
					TimeoutSec);
				UE_LOG(LogMobaArena, Error, TEXT("%s"), *FailureReason);
			}
			return false;
		}
		State = EMobaRulesState::Failed;
		FailureReason = Err;
		UE_LOG(LogMobaArena, Error, TEXT("%s"), *FailureReason);
		return false;
	};

	double HeroAttackRangeM = 0.0;
	double HeroVisionM = 0.0;
	double MinionVisionM = 0.0;
	double TowerVisionM = 0.0;
	double TowerRangeM = 0.0;
	FString Err;

	if (!HandleResult(ReadCheckedKey(Lookup, "hero_attack_range", true, 0.0, HeroAttackRangeM, Err), Err)) { return State; }
	if (!HandleResult(ReadCheckedKey(Lookup, "hero_vision_radius", true, 0.0, HeroVisionM, Err), Err)) { return State; }
	if (!HandleResult(ReadCheckedKey(Lookup, "minion_vision_radius", true, 0.0, MinionVisionM, Err), Err)) { return State; }
	if (!HandleResult(ReadCheckedKey(Lookup, "tower_vision_radius", true, 0.0, TowerVisionM, Err), Err)) { return State; }
	if (!HandleResult(ReadCheckedKey(Lookup, "tower_range", true, 0.0, TowerRangeM, Err), Err)) { return State; }

	FMobaAbilityRule ParsedAbilities[NumAbilities];
	for (int32 i = 0; i < NumAbilities; ++i)
	{
		double RangeM = 0.0;
		double AoeM = 0.0;
		double Mana = 0.0;
		double Cooldown = 0.0;

		const FTCHARToUTF8 RangeKey(*FString::Printf(TEXT("abilities.%d.range"), i));
		const FTCHARToUTF8 AoeKey(*FString::Printf(TEXT("abilities.%d.aoe_radius"), i));
		const FTCHARToUTF8 ManaKey(*FString::Printf(TEXT("abilities.%d.mana_cost"), i));
		const FTCHARToUTF8 CdKey(*FString::Printf(TEXT("abilities.%d.cooldown_secs"), i));

		if (!HandleResult(ReadCheckedKey(Lookup, RangeKey.Get(), true, 0.0, RangeM, Err), Err)) { return State; }
		if (!HandleResult(ReadCheckedKey(Lookup, AoeKey.Get(), false, 0.0, AoeM, Err), Err)) { return State; }
		if (!HandleResult(ReadCheckedKey(Lookup, ManaKey.Get(), false, 0.0, Mana, Err), Err)) { return State; }
		if (!HandleResult(ReadCheckedKey(Lookup, CdKey.Get(), true, 0.0, Cooldown, Err), Err)) { return State; }

		ParsedAbilities[i].RangeCm = static_cast<float>(RangeM) * MetersToCm;
		ParsedAbilities[i].AoeRadiusCm = static_cast<float>(AoeM) * MetersToCm;
		ParsedAbilities[i].ManaCost = static_cast<float>(Mana);
		ParsedAbilities[i].CooldownSecs = static_cast<float>(Cooldown);
	}

	FMobaItemRule ParsedItems[NumItems];
	for (int32 i = 0; i < NumItems; ++i)
	{
		double IdVal = 0.0;
		double CostVal = 0.0;
		double BonusHpVal = 0.0;
		double BonusDmgVal = 0.0;
		double BonusSpdVal = 0.0;
		double BonusManaVal = 0.0;
		double CdrPctVal = 0.0;

		const FTCHARToUTF8 IdKey(*FString::Printf(TEXT("items.%d.id"), i));
		const FTCHARToUTF8 CostKey(*FString::Printf(TEXT("items.%d.cost"), i));
		const FTCHARToUTF8 HpKey(*FString::Printf(TEXT("items.%d.bonus_hp"), i));
		const FTCHARToUTF8 DmgKey(*FString::Printf(TEXT("items.%d.bonus_damage"), i));
		const FTCHARToUTF8 SpdKey(*FString::Printf(TEXT("items.%d.bonus_speed"), i));
		const FTCHARToUTF8 ManaKey(*FString::Printf(TEXT("items.%d.bonus_mana"), i));
		const FTCHARToUTF8 CdrKey(*FString::Printf(TEXT("items.%d.cdr_pct"), i));

		if (!HandleResult(ReadCheckedKey(Lookup, IdKey.Get(), true, 65535.0, IdVal, Err), Err)) { return State; }
		if (!HandleResult(ReadCheckedKey(Lookup, CostKey.Get(), false, 0.0, CostVal, Err), Err)) { return State; }
		if (!HandleResult(ReadCheckedKey(Lookup, HpKey.Get(), false, 0.0, BonusHpVal, Err), Err)) { return State; }
		if (!HandleResult(ReadCheckedKey(Lookup, DmgKey.Get(), false, 0.0, BonusDmgVal, Err), Err)) { return State; }
		if (!HandleResult(ReadCheckedKey(Lookup, SpdKey.Get(), false, 0.0, BonusSpdVal, Err), Err)) { return State; }
		if (!HandleResult(ReadCheckedKey(Lookup, ManaKey.Get(), false, 0.0, BonusManaVal, Err), Err)) { return State; }
		if (!HandleResult(ReadCheckedKey(Lookup, CdrKey.Get(), false, 1.0, CdrPctVal, Err), Err)) { return State; }

		ParsedItems[i].Id = FMath::RoundToInt(static_cast<float>(IdVal));
		ParsedItems[i].Cost = FMath::RoundToInt(static_cast<float>(CostVal));
		ParsedItems[i].BonusHp = static_cast<float>(BonusHpVal);
		ParsedItems[i].BonusDamage = static_cast<float>(BonusDmgVal);
		ParsedItems[i].BonusSpeed = static_cast<float>(BonusSpdVal);
		ParsedItems[i].BonusMana = static_cast<float>(BonusManaVal);
		ParsedItems[i].CdrPct = static_cast<float>(CdrPctVal);
	}

	HeroAttackRangeCm = static_cast<float>(HeroAttackRangeM) * MetersToCm;
	HeroVisionRadiusM = static_cast<float>(HeroVisionM);
	MinionVisionRadiusM = static_cast<float>(MinionVisionM);
	TowerVisionRadiusM = static_cast<float>(TowerVisionM);
	TowerRangeCm = static_cast<float>(TowerRangeM) * MetersToCm;
	for (int32 i = 0; i < NumAbilities; ++i)
	{
		Abilities[i] = ParsedAbilities[i];
	}
	for (int32 i = 0; i < NumItems; ++i)
	{
		Items[i] = ParsedItems[i];
	}

	State = EMobaRulesState::Ready;
	FailureReason.Empty();
	UE_LOG(
		LogMobaArena,
		Log,
		TEXT("Loaded authoritative MOBA GameConfig: attack_range=%.0fcm tower_range=%.0fcm vision=(H:%.1fm T:%.1fm M:%.1fm)"),
		HeroAttackRangeCm,
		TowerRangeCm,
		HeroVisionRadiusM,
		TowerVisionRadiusM,
		MinionVisionRadiusM);
	return State;
}

float FMobaServerRules::GetVisionRadiusMeters(EPopgunMobaUnitKind Kind) const
{
	if (!IsReady())
	{
		return 0.0f;
	}
	switch (Kind)
	{
	case EPopgunMobaUnitKind::Hero:   return HeroVisionRadiusM;
	case EPopgunMobaUnitKind::Tower:  return TowerVisionRadiusM;
	case EPopgunMobaUnitKind::Minion: return MinionVisionRadiusM;
	case EPopgunMobaUnitKind::Core:   return HeroVisionRadiusM;
	default:                          return MinionVisionRadiusM;
	}
}

FString FMobaServerRules::FormatItemStats(const FMobaItemRule& Item)
{
	TArray<FString> Parts;
	if (Item.BonusDamage > 0.0f)
	{
		Parts.Add(FString::Printf(TEXT("+%d DMG"), FMath::RoundToInt(Item.BonusDamage)));
	}
	if (Item.BonusHp > 0.0f)
	{
		Parts.Add(FString::Printf(TEXT("+%d HP"), FMath::RoundToInt(Item.BonusHp)));
	}
	if (Item.BonusSpeed > 0.0f)
	{
		Parts.Add(FString::Printf(TEXT("+%.1f SPD"), Item.BonusSpeed));
	}
	if (Item.BonusMana > 0.0f)
	{
		Parts.Add(FString::Printf(TEXT("+%d Mana"), FMath::RoundToInt(Item.BonusMana)));
	}
	if (Item.CdrPct > 0.0f)
	{
		Parts.Add(FString::Printf(TEXT("+%d%% CDR"), FMath::RoundToInt(Item.CdrPct * 100.0f)));
	}
	return Parts.Num() > 0 ? FString::Join(Parts, TEXT("  ·  ")) : TEXT("No stat bonus");
}

FMobaServerRules::FScopedTestOverride::FScopedTestOverride(const FMobaServerRules& InRules)
	: Previous(GActiveTestOverride)
{
	GActiveTestOverride = &InRules;
}

FMobaServerRules::FScopedTestOverride::~FScopedTestOverride()
{
	GActiveTestOverride = Previous;
}

const FMobaServerRules* FMobaServerRules::GetTestOverride()
{
	return GActiveTestOverride;
}
