#include "AcStatusOnlyComponents.h"

#include "Containers/ArrayView.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/Text.h"

static TAutoConsoleVariable<int32> CVarStatusOnlyComponentWarnBelow(
	TEXT("ac.StatusOnly.ComponentWarnBelow"),
	10,
	TEXT("The Status Only window shows a spell component count under this in the warning color (0 turns the warning off; none left still shows)."));

namespace AcStatusOnlyComponents
{
	// The colored tapers (Blue .. Turquoise) are one line, summed; the Prismatic Taper its own.
	static constexpr int64 GColoredTaperWcids[] = {1643, 1644, 1645, 1646, 1647, 1648, 1649, 1650, 1651, 1652, 1653, 1654};
	static constexpr int64 GPrismaticTaperWcid = 20631;

	struct FScarabTier
	{
		int64 Wcid = 0;
		FText Label;
	};

	// The spell-level tiers in order, then the special formulas' Diamond and Dark scarabs. Literal
	// NSLOCTEXT entries, so the localization gatherer finds every label.
	static TConstArrayView<FScarabTier> GetScarabTiers()
	{
		static const FScarabTier Tiers[] = {
			{691, NSLOCTEXT("AcStatusOnly", "ScarabLead", "Lead")},
			{689, NSLOCTEXT("AcStatusOnly", "ScarabIron", "Iron")},
			{686, NSLOCTEXT("AcStatusOnly", "ScarabCopper", "Copper")},
			{688, NSLOCTEXT("AcStatusOnly", "ScarabSilver", "Silver")},
			{687, NSLOCTEXT("AcStatusOnly", "ScarabGold", "Gold")},
			{690, NSLOCTEXT("AcStatusOnly", "ScarabPyreal", "Pyreal")},
			{8897, NSLOCTEXT("AcStatusOnly", "ScarabPlatinum", "Platinum")},
			{37155, NSLOCTEXT("AcStatusOnly", "ScarabMana", "Mana")},
			{7299, NSLOCTEXT("AcStatusOnly", "ScarabDiamond", "Diamond")},
			{37117, NSLOCTEXT("AcStatusOnly", "ScarabDark", "Dark")},
		};
		return Tiers;
	}

	int32 GetWarnBelow()
	{
		return FMath::Max(0, CVarStatusOnlyComponentWarnBelow.GetValueOnGameThread());
	}

	ELevel LevelFor(int64 Count, int32 WarnBelow)
	{
		if (Count <= 0)
		{
			return ELevel::Empty;
		}
		return Count < WarnBelow ? ELevel::Low : ELevel::Plenty;
	}

	static void AddIfShown(TArray<FAcStatusOnlyComponentCount>& Out, int64 GroupKey, const FText& Label, int64 Count, int32 WarnBelow,
		TSet<int64>& InOutSeen)
	{
		if (Count > 0)
		{
			InOutSeen.Add(GroupKey);
		}
		else if (!InOutSeen.Contains(GroupKey))
		{
			return;
		}
		FAcStatusOnlyComponentCount& Entry = Out.AddDefaulted_GetRef();
		Entry.Label = Label;
		Entry.Count = FMath::Max<int64>(0, Count);
		Entry.Level = LevelFor(Count, WarnBelow);
	}

	FCounts Collect(TFunctionRef<int64(int64 Wcid)> CountHeld, int32 WarnBelow, TSet<int64>& InOutSeen)
	{
		FCounts Result;
		int64 Colored = 0;
		for (const int64 Wcid : GColoredTaperWcids)
		{
			Colored += FMath::Max<int64>(0, CountHeld(Wcid));
		}
		AddIfShown(Result.Tapers, GColoredTaperWcids[0], NSLOCTEXT("AcStatusOnly", "TapersColored", "Colored"),
			Colored, WarnBelow, InOutSeen);
		AddIfShown(Result.Tapers, GPrismaticTaperWcid, NSLOCTEXT("AcStatusOnly", "TapersPrismatic", "Prismatic"),
			CountHeld(GPrismaticTaperWcid), WarnBelow, InOutSeen);
		for (const FScarabTier& Tier : GetScarabTiers())
		{
			AddIfShown(Result.Scarabs, Tier.Wcid, Tier.Label, CountHeld(Tier.Wcid), WarnBelow, InOutSeen);
		}
		return Result;
	}
}
