#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "MobaArenaServerRules.h"

namespace
{
	TMap<FString, double> MakeCompleteMobaConfigMap()
	{
		TMap<FString, double> Cfg;
		Cfg.Add(TEXT("hero_attack_range"), 6.5);
		Cfg.Add(TEXT("hero_vision_radius"), 18.0);
		Cfg.Add(TEXT("minion_vision_radius"), 10.0);
		Cfg.Add(TEXT("tower_vision_radius"), 16.0);
		Cfg.Add(TEXT("tower_range"), 12.0);

		const double Ranges[4] = { 14.0, 10.0, 9.0, 16.0 };
		const double Aoes[4]   = { 3.5, 5.0, 0.0, 6.5 };
		const double Manas[4]  = { 45.0, 80.0, 60.0, 120.0 };
		const double Cds[4]    = { 4.0, 10.0, 12.0, 35.0 };
		for (int32 i = 0; i < 4; ++i)
		{
			Cfg.Add(FString::Printf(TEXT("abilities.%d.range"), i), Ranges[i]);
			Cfg.Add(FString::Printf(TEXT("abilities.%d.aoe_radius"), i), Aoes[i]);
			Cfg.Add(FString::Printf(TEXT("abilities.%d.mana_cost"), i), Manas[i]);
			Cfg.Add(FString::Printf(TEXT("abilities.%d.cooldown_secs"), i), Cds[i]);
		}

		const double Ids[4]    = { 1, 2, 3, 4 };
		const double Costs[4]  = { 350, 300, 400, 450 };
		const double Hps[4]    = { 0, 50, 0, 220 };
		const double Dmgs[4]   = { 20, 0, 0, 10 };
		const double Spds[4]   = { 0, 1.2, 0, 0 };
		const double Mp[4]     = { 0, 0, 150, 0 };
		const double Cdr[4]    = { 0, 0, 0.15, 0 };
		for (int32 i = 0; i < 4; ++i)
		{
			Cfg.Add(FString::Printf(TEXT("items.%d.id"), i), Ids[i]);
			Cfg.Add(FString::Printf(TEXT("items.%d.cost"), i), Costs[i]);
			Cfg.Add(FString::Printf(TEXT("items.%d.bonus_hp"), i), Hps[i]);
			Cfg.Add(FString::Printf(TEXT("items.%d.bonus_damage"), i), Dmgs[i]);
			Cfg.Add(FString::Printf(TEXT("items.%d.bonus_speed"), i), Spds[i]);
			Cfg.Add(FString::Printf(TEXT("items.%d.bonus_mana"), i), Mp[i]);
			Cfg.Add(FString::Printf(TEXT("items.%d.cdr_pct"), i), Cdr[i]);
		}

		return Cfg;
	}

	uint8 LookupFromMap(const TMap<FString, double>& Map, const ANSICHAR* Key, double& OutValue)
	{
		if (const double* Found = Map.Find(UTF8_TO_TCHAR(Key)))
		{
			OutValue = *Found;
			return 0;
		}
		return 2;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMobaServerRulesLoadCompleteTest,
	"MobaArena.ServerRules.LoadsCompleteGameConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMobaServerRulesLoadCompleteTest::RunTest(const FString& Parameters)
{
	const TMap<FString, double> Cfg = MakeCompleteMobaConfigMap();
	FMobaServerRules Rules;

	const EMobaRulesState State = Rules.PollFromResolver(
		[&Cfg](const ANSICHAR* Key, double& OutVal) { return LookupFromMap(Cfg, Key, OutVal); },
		0.1);

	TestEqual(TEXT("State is Ready"), State, EMobaRulesState::Ready);
	TestTrue(TEXT("IsReady"), Rules.IsReady());
	TestNearlyEqual(TEXT("HeroAttackRangeCm"), Rules.HeroAttackRangeCm, 650.0f);
	TestNearlyEqual(TEXT("TowerRangeCm"), Rules.TowerRangeCm, 1200.0f);
	TestNearlyEqual(TEXT("HeroVisionRadiusM"), Rules.GetVisionRadiusMeters(EPopgunMobaUnitKind::Hero), 18.0f);
	TestNearlyEqual(TEXT("TowerVisionRadiusM"), Rules.GetVisionRadiusMeters(EPopgunMobaUnitKind::Tower), 16.0f);
	TestNearlyEqual(TEXT("MinionVisionRadiusM"), Rules.GetVisionRadiusMeters(EPopgunMobaUnitKind::Minion), 10.0f);
	TestNearlyEqual(TEXT("CoreVisionRadiusM"), Rules.GetVisionRadiusMeters(EPopgunMobaUnitKind::Core), 18.0f);

	TestNearlyEqual(TEXT("Q RangeCm"), Rules.Abilities[0].RangeCm, 1400.0f);
	TestNearlyEqual(TEXT("W CooldownSecs"), Rules.Abilities[1].CooldownSecs, 10.0f);
	TestNearlyEqual(TEXT("E AoeRadiusCm"), Rules.Abilities[2].AoeRadiusCm, 0.0f);
	TestNearlyEqual(TEXT("R ManaCost"), Rules.Abilities[3].ManaCost, 120.0f);

	TestEqual(TEXT("Item 0 Id"), Rules.Items[0].Id, 1);
	TestEqual(TEXT("Item 0 Cost"), Rules.Items[0].Cost, 350);
	TestEqual(TEXT("Item 2 stats"), FMobaServerRules::FormatItemStats(Rules.Items[2]), FString(TEXT("+150 Mana  ·  +15% CDR")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMobaServerRulesMissingKeyTest,
	"MobaArena.ServerRules.FailsClosedOnMissingKey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMobaServerRulesMissingKeyTest::RunTest(const FString& Parameters)
{
	const TCHAR* RequiredKeys[] = {
		TEXT("hero_attack_range"),
		TEXT("tower_range"),
		TEXT("hero_vision_radius"),
		TEXT("abilities.2.cooldown_secs"),
		TEXT("items.3.cost"),
	};

	AddExpectedError(TEXT("Server GameConfig error for"), EAutomationExpectedErrorFlags::Contains, UE_ARRAY_COUNT(RequiredKeys));
	for (const TCHAR* KeyToDrop : RequiredKeys)
	{
		TMap<FString, double> Cfg = MakeCompleteMobaConfigMap();
		Cfg.Remove(KeyToDrop);

		FMobaServerRules Rules;
		const EMobaRulesState State = Rules.PollFromResolver(
			[&Cfg](const ANSICHAR* Key, double& OutVal) { return LookupFromMap(Cfg, Key, OutVal); },
			0.1);

		TestEqual(FString::Printf(TEXT("Dropping '%s' fails closed"), KeyToDrop), State, EMobaRulesState::Failed);
		TestFalse(TEXT("Not ready"), Rules.IsReady());
		TestTrue(TEXT("Error mentions missing key"), Rules.GetFailureReason().Contains(KeyToDrop));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMobaServerRulesInvalidValueTest,
	"MobaArena.ServerRules.FailsClosedOnInvalidValue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMobaServerRulesInvalidValueTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("Server GameConfig value for"), EAutomationExpectedErrorFlags::Contains, 2);
	{
		TMap<FString, double> Cfg = MakeCompleteMobaConfigMap();
		Cfg[TEXT("tower_range")] = 0.0;
		FMobaServerRules Rules;
		TestEqual(TEXT("Zero tower_range rejected"),
			Rules.PollFromResolver([&Cfg](const ANSICHAR* Key, double& OutVal) { return LookupFromMap(Cfg, Key, OutVal); }, 0.1),
			EMobaRulesState::Failed);
	}
	{
		TMap<FString, double> Cfg = MakeCompleteMobaConfigMap();
		Cfg[TEXT("items.2.cdr_pct")] = 1.5;
		FMobaServerRules Rules;
		TestEqual(TEXT("cdr_pct > 1 rejected"),
			Rules.PollFromResolver([&Cfg](const ANSICHAR* Key, double& OutVal) { return LookupFromMap(Cfg, Key, OutVal); }, 0.1),
			EMobaRulesState::Failed);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMobaServerRulesTimeoutTest,
	"MobaArena.ServerRules.WaitsThenTimesOutWhenNotReady",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMobaServerRulesTimeoutTest::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("Timed out after"), EAutomationExpectedErrorFlags::Contains, 1);
	auto NotReadyLookup = [](const ANSICHAR*, double&) -> uint8 { return 1; };
	FMobaServerRules Rules;

	TestEqual(TEXT("Unloaded before timeout"), Rules.PollFromResolver(NotReadyLookup, 1.5, 5.0), EMobaRulesState::Unloaded);
	TestFalse(TEXT("Not ready before timeout"), Rules.IsReady());
	TestEqual(TEXT("Failed at timeout"), Rules.PollFromResolver(NotReadyLookup, 5.0, 5.0), EMobaRulesState::Failed);
	TestTrue(TEXT("IsFailed at timeout"), Rules.IsFailed());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMobaServerRulesScopedOverrideTest,
	"MobaArena.ServerRules.ScopedTestOverrideAppliesAndRestores",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMobaServerRulesScopedOverrideTest::RunTest(const FString& Parameters)
{
	TestNull(TEXT("Initially no override"), FMobaServerRules::GetTestOverride());
	{
		const TMap<FString, double> Cfg = MakeCompleteMobaConfigMap();
		FMobaServerRules Custom;
		Custom.PollFromResolver([&Cfg](const ANSICHAR* Key, double& OutVal) { return LookupFromMap(Cfg, Key, OutVal); }, 0.1);
		FMobaServerRules::FScopedTestOverride Scope(Custom);
		TestTrue(TEXT("Override active"), FMobaServerRules::GetTestOverride() == &Custom);
	}
	TestNull(TEXT("Override restored"), FMobaServerRules::GetTestOverride());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
