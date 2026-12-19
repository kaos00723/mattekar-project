#include "AcHoverCardPin.h"

AcHoverCardPin::EOutcome AcHoverCardPin::Step(FState& State, const FInput& Input)
{
	// Shift counts as up while another program has the focus.
	const bool bShift = Input.bShiftDown && Input.bAppActive;
	if (!State.bHeld)
	{
		State.Side = FAcUiHoverCardHot();
		if (bShift && Input.bItemCardShown)
		{
			State.bHeld = true;
			State.Side = Input.Hot;
			return EOutcome::Held;
		}
		return EOutcome::None;
	}
	if (!Input.bAppActive || Input.bPressed || !Input.bSourceAlive)
	{
		State = FState();
		return EOutcome::Close;
	}
	if (!bShift)
	{
		State = FState();
		return Input.bPointerOnSource ? EOutcome::Released : EOutcome::Close;
	}
	State.Side = Input.Hot;
	return EOutcome::StaysHeld;
}

FVector2D AcHoverCardPin::PlaceSideWindow(const FBox2D& Card, const FVector2D& SideSize, const FVector2D& Viewport,
	double Gap, bool bAlignFoot, double AnchorTop)
{
	const double RightX = Card.Max.X + Gap;
	double X = RightX + SideSize.X <= Viewport.X ? RightX : Card.Min.X - Gap - SideSize.X;
	X = FMath::Clamp(X, 0.0, FMath::Max(0.0, Viewport.X - SideSize.X));
	double Y = bAlignFoot ? FMath::Max(Card.Min.Y, Card.Max.Y - SideSize.Y) : AnchorTop;
	Y = FMath::Clamp(Y, 0.0, FMath::Max(0.0, Viewport.Y - SideSize.Y));
	return FVector2D(X, Y);
}
