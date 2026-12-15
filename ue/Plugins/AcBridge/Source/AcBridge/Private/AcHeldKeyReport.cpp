#include "AcHeldKeyReport.h"

#include "Containers/Array.h"

static const TCHAR* DescribeDown(bool bDown)
{
	return bDown ? TEXT("down") : TEXT("up");
}

static const TCHAR* DescribeDown(const TOptional<bool>& Down)
{
	return Down.IsSet() ? DescribeDown(Down.GetValue()) : TEXT("unknown");
}

bool AcHeldKeyReport::IsMismatch(const FAcHeldKeyState& State)
{
	if (!State.OsDown.IsSet())
	{
		return false;
	}
	const bool bOsDown = State.OsDown.GetValue();
	return State.bEngineDown != bOsDown || (State.SlateModifierDown.IsSet() && State.SlateModifierDown.GetValue() != bOsDown);
}

FString AcHeldKeyReport::DescribeKey(const FAcHeldKeyState& State)
{
	FString Text = FString::Printf(TEXT("%s: engine=%s"), *State.Key, DescribeDown(State.bEngineDown));
	if (State.SlateModifierDown.IsSet())
	{
		Text += FString::Printf(TEXT(" slate=%s"), DescribeDown(State.SlateModifierDown.GetValue()));
	}
	Text += FString::Printf(TEXT(" os=%s gate=%s binding=%s"), DescribeDown(State.OsDown),
		State.bAwaitingRelease ? TEXT("held") : TEXT("no"), State.bBindingActive ? TEXT("held") : TEXT("no"));
	if (IsMismatch(State))
	{
		Text += TEXT(" MISMATCH");
	}
	return Text;
}

FString AcHeldKeyReport::DescribeAll(TConstArrayView<FAcHeldKeyState> Keys, bool bRunKeyHeld)
{
	TArray<FString> Parts;
	Parts.Add(FString::Printf(TEXT("run_key=%s"), bRunKeyHeld ? TEXT("held") : TEXT("up")));
	for (const FAcHeldKeyState& State : Keys)
	{
		Parts.Add(DescribeKey(State));
	}
	return FString::Join(Parts, TEXT("; "));
}

FString AcHeldKeyReport::SummarizeMismatches(TConstArrayView<FAcHeldKeyState> Keys)
{
	TArray<FString> Parts;
	for (const FAcHeldKeyState& State : Keys)
	{
		if (IsMismatch(State))
		{
			FString Part = FString::Printf(TEXT("%s engine=%s"), *State.Key, DescribeDown(State.bEngineDown));
			if (State.SlateModifierDown.IsSet() && State.SlateModifierDown.GetValue() != State.OsDown.GetValue())
			{
				Part += FString::Printf(TEXT(" slate=%s"), DescribeDown(State.SlateModifierDown.GetValue()));
			}
			Part += FString::Printf(TEXT(" os=%s"), DescribeDown(State.OsDown));
			Parts.Add(MoveTemp(Part));
		}
	}
	return Parts.IsEmpty() ? FString(TEXT("none")) : FString::Join(Parts, TEXT("; ")).Left(200);
}
