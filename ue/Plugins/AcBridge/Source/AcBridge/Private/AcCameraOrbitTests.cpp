#include "AcCameraOrbit.h"
#include "AcBridgeInput.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AcViewportPointerRouting.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "HAL/IConsoleManager.h"
#include "Layout/WidgetPath.h"
#include "Misc/AutomationTest.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SViewport.h"
#include "Widgets/SVirtualWindow.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCameraFramingDefaultsTest,
	"Mattekar.Camera.FramingDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCameraFramingDefaultsTest::RunTest(const FString&)
{
	const UAcBridgeInput* Input = NewObject<UAcBridgeInput>();
	TestNotNull(TEXT("Input defaults are constructible"), Input);
	if (Input)
	{
		TestEqual(TEXT("Default arm length banks the accepted wider framing"),
			Input->GetCameraArmLengthCm(), 600.0f);
	}
	const IConsoleVariable* CameraFov =
		IConsoleManager::Get().FindConsoleVariable(TEXT("ac.CameraFOV"));
	TestNotNull(TEXT("Camera FOV control is registered"), CameraFov);
	if (CameraFov)
	{
		TestEqual(TEXT("Default FOV banks the accepted wider framing"),
			CameraFov->GetFloat(), 105.0f);
	}
	const IConsoleVariable* PitchOverride =
		IConsoleManager::Get().FindConsoleVariable(TEXT("ac.CameraPitchOverride"));
	TestNotNull(TEXT("Comparison-shot pitch override is registered"), PitchOverride);
	if (PitchOverride)
	{
		TestTrue(TEXT("Pitch override defaults to live input"), PitchOverride->GetFloat() < -80.0f);
	}
	const IConsoleVariable* ArmOverride =
		IConsoleManager::Get().FindConsoleVariable(TEXT("ac.CameraArmOverrideCm"));
	TestNotNull(TEXT("Comparison-shot arm override is registered"), ArmOverride);
	if (ArmOverride)
	{
		TestTrue(TEXT("Arm override defaults to live input"), ArmOverride->GetFloat() < 120.0f);
	}
	TestEqual(TEXT("In-range pitch override replaces live input"),
		FAcCameraOverrideRange::Resolve(-18.814955f, -5.0f, -80.0f, 25.0f), -18.814955f);
	TestEqual(TEXT("Pitch override accepts its lower boundary"),
		FAcCameraOverrideRange::Resolve(-80.0f, -5.0f, -80.0f, 25.0f), -80.0f);
	TestEqual(TEXT("Out-of-range pitch override preserves live input"),
		FAcCameraOverrideRange::Resolve(-80.01f, -5.0f, -80.0f, 25.0f), -5.0f);
	TestEqual(TEXT("In-range arm override replaces live input"),
		FAcCameraOverrideRange::Resolve(1200.0f, 600.0f, 120.0f, 1200.0f), 1200.0f);
	TestEqual(TEXT("Out-of-range arm override preserves live input"),
		FAcCameraOverrideRange::Resolve(1200.01f, 600.0f, 120.0f, 1200.0f), 600.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCameraOrbitGestureTest,
	"Mattekar.Camera.OrbitGesture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCameraOrbitGestureTest::RunTest(const FString&)
{
	FAcCameraOrbitGesture Gesture;
	Gesture.Begin(FVector2D(100.0, 100.0), 1.0);
	TestFalse(TEXT("Six pixels remains a click"), Gesture.Move(FVector2D(6.0, 0.0)));
	TestEqual(TEXT("Release selects"), Gesture.End(true), 1);
	Gesture.Begin(FVector2D(102.0, 100.0), 1.2);
	TestEqual(TEXT("Second click selects and uses"), Gesture.End(true), 2);
	Gesture.Begin(FVector2D(102.0, 100.0), 1.3);
	TestEqual(TEXT("Triple click is not a second use"), Gesture.End(true), 1);
	Gesture.Begin(FVector2D(102.0, 100.0), 1.4);
	TestTrue(TEXT("Beyond threshold starts orbit"), Gesture.Move(FVector2D(7.0, 0.0)));
	TestTrue(TEXT("Returning to origin remains a drag"), Gesture.Move(FVector2D(-7.0, 0.0)));
	TestEqual(TEXT("Drag never selects or uses, including second press"), Gesture.End(true), 0);
	Gesture.Begin(FVector2D(102.0, 100.0), 1.5);
	TestEqual(TEXT("Drag breaks double-click pairing"), Gesture.End(true), 1);
	Gesture.Begin(FVector2D(200.0, 100.0), 1.6);
	TestEqual(TEXT("Different target location is not a double-click"), Gesture.End(true), 1);
	Gesture.Begin(FVector2D(200.0, 100.0), 1.7);
	TestEqual(TEXT("Release over HUD or outside never selects"), Gesture.End(false), 0);
	Gesture.Begin(FVector2D(100.0, 100.0), 2.0);
	Gesture.Move(FVector2D(20.0, 0.0));
	Gesture.Cancel();
	TestFalse(TEXT("Focus/modal cancellation releases drag"), Gesture.IsHeld());
	TestEqual(TEXT("Canceled gesture cannot replay a click"), Gesture.End(true), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCameraOrbitRefusalTest,
	"Mattekar.Camera.OrbitRefusal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCameraOrbitRefusalTest::RunTest(const FString&)
{
	// #8164: a left press that will not orbit names its gate once it is dragged, once, and not too often.
	FAcCameraOrbitRefusal Refusal;
	TestTrue(TEXT("Nothing noted reports nothing"), Refusal.TakeDragReason(FVector2D(50.0, 0.0), true, 0.0).IsEmpty());
	Refusal.Note(TEXT("pressed on a HUD panel"));
	TestTrue(TEXT("A click-sized move is not an orbit attempt"),
		Refusal.TakeDragReason(FVector2D(5.0, 0.0), true, 1.0).IsEmpty());
	TestEqual(TEXT("Past the orbit threshold the gate is named"),
		Refusal.TakeDragReason(FVector2D(2.0, 0.0), true, 1.0), FString(TEXT("pressed on a HUD panel")));
	TestTrue(TEXT("Once per press"), Refusal.TakeDragReason(FVector2D(20.0, 0.0), true, 1.0).IsEmpty());

	Refusal.Note(TEXT("pressed on a Decal window"));
	TestTrue(TEXT("A second refused drag soon after stays quiet"),
		Refusal.TakeDragReason(FVector2D(20.0, 0.0), true, 2.0).IsEmpty());
	Refusal.Note(TEXT("input held back by text_entry"));
	TestEqual(TEXT("A later refused drag reports again"),
		Refusal.TakeDragReason(FVector2D(20.0, 0.0), true, 20.0), FString(TEXT("input held back by text_entry")));

	Refusal.Note(TEXT("pressed on a HUD panel"));
	TestTrue(TEXT("Moving with the button up forgets the press"),
		Refusal.TakeDragReason(FVector2D(1.0, 0.0), false, 40.0).IsEmpty());
	TestTrue(TEXT("A forgotten press never reports"), Refusal.TakeDragReason(FVector2D(20.0, 0.0), true, 40.0).IsEmpty());
	Refusal.Note(TEXT("pressed on a HUD panel"));
	Refusal.Clear();
	TestTrue(TEXT("An accepted press clears the refusal"),
		Refusal.TakeDragReason(FVector2D(20.0, 0.0), true, 60.0).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCameraOrbitReturnTest,
	"Mattekar.Camera.OrbitReturn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCameraOrbitReturnTest::RunTest(const FString&)
{
	const FVector Position(100, 200, 0);
	TestFalse(TEXT("Stationary pose does not count as motion"),
		FAcCameraOrbitYaw::HasPlayerMotion(Position, Position, 10, 10));
	TestTrue(TEXT("Turning in place counts as motion"),
		FAcCameraOrbitYaw::HasPlayerMotion(Position, Position, 10, 12));
	TestTrue(TEXT("Turning across yaw wrap counts as motion"),
		FAcCameraOrbitYaw::HasPlayerMotion(Position, Position, 179, -179));
	TestFalse(TEXT("Heading noise does not start a return"),
		FAcCameraOrbitYaw::HasPlayerMotion(Position, Position, 10, 10.01f));
	TestFalse(TEXT("Pose discontinuity does not count as motion"),
		FAcCameraOrbitYaw::HasPlayerMotion(Position, Position + FVector(10000, 0, 0), 10, 180));
	// A stance change steps the pose about 20 cm while standing Ready (peace style 0x3D, magic 0x49, Ready 0x0003):
	// an orbit set while buffing must hold through it. Walking, running, backing up, strafing and turning still move.
	TestFalse(TEXT("A stance step while Ready is not locomotion"), FAcCameraOrbitYaw::IsLocomotion(0x003D0003u, 0.0f, 0.0f));
	TestFalse(TEXT("Casting in magic stance is not locomotion"), FAcCameraOrbitYaw::IsLocomotion(0x00490003u, 0.0f, 0.0f));
	TestTrue(TEXT("Walking is locomotion"), FAcCameraOrbitYaw::IsLocomotion(0x003D0005u, 0.0f, 0.0f));
	TestTrue(TEXT("Backing up is locomotion"), FAcCameraOrbitYaw::IsLocomotion(0x003D0006u, 0.0f, 0.0f));
	TestTrue(TEXT("Running is locomotion"), FAcCameraOrbitYaw::IsLocomotion(0x00490007u, 0.0f, 0.0f));
	TestTrue(TEXT("Strafing is locomotion"), FAcCameraOrbitYaw::IsLocomotion(0x003D0003u, -1.0f, 0.0f));
	TestTrue(TEXT("Turning is locomotion"), FAcCameraOrbitYaw::IsLocomotion(0x003D0003u, 0.0f, 1.5f));
	TestTrue(TEXT("Falling through a run-jump is locomotion"), FAcCameraOrbitYaw::IsLocomotion(0x003D0015u, 0.0f, 0.0f));
	FAcCameraOrbitYaw Orbit;
	TestEqual(TEXT("Default follows character"), Orbit.Update(10, 0, false, false, false, false, 0, 0.1f), 10.0f);
	TestEqual(TEXT("Orbit can look at character front"), Orbit.Update(10, 180, true, true, false, false, 1, 0.1f), -170.0f);
	TestEqual(TEXT("Movement before one second preserves orbit"), Orbit.Update(10, 0, false, false, false, true, 1.99, 0.1f), -170.0f);
	TestEqual(TEXT("Stationary never recenters even after timeout"), Orbit.Update(10, 0, false, false, false, false, 20, 0.1f), -170.0f);
	TestEqual(TEXT("Holding a drag prevents recentering"), Orbit.Update(10, 0, false, true, false, true, 20, 0.1f), -170.0f);
	const float Returning = Orbit.Update(10, 0, false, false, false, true, 20, 0.1f);
	TestTrue(TEXT("Return is gradual, not a snap"), Returning > -170.0f && Returning < 10.0f);
	TestEqual(TEXT("Stopping movement pauses return"), Orbit.Update(10, 0, false, false, false, false, 21, 0.1f), Returning);
	TestEqual(TEXT("Vertical-only rotation resets timeout"), Orbit.Update(10, 0, true, true, false, true, 22, 0.1f), Returning);
	TestEqual(TEXT("Fresh rotation grants another one second"), Orbit.Update(10, 0, false, false, false, true, 22.99, 0.1f), Returning);
	TestEqual(TEXT("RMB resumes character-following"), Orbit.Update(35, 0, false, false, true, false, 27, 0.1f), 35.0f);
	Orbit.Update(179, 2, true, false, false, false, 30, 0.1f);
	const float Wrapped = Orbit.Update(179, 0, false, false, false, true, 35, 0.1f);
	TestTrue(TEXT("Return crosses wrap by the short arc"), Wrapped < -179.0f);
	FAcCameraOrbitYaw OtherRate = Orbit;
	const float OneStep = Orbit.Update(179, 0, false, false, false, true, 36, 0.1f);
	OtherRate.Update(179, 0, false, false, false, true, 36, 0.05f);
	const float TwoSteps = OtherRate.Update(179, 0, false, false, false, true, 36.05, 0.05f);
	TestTrue(TEXT("Return rate is frame-rate independent"), FMath::IsNearlyEqual(OneStep, TwoSteps, 0.001f));
	FAcCameraOrbitYaw TurningOrbit;
	TurningOrbit.Update(0, 120, true, false, false, false, 0, 0.1f);
	TestEqual(TEXT("Turning also respects the one-second timeout"),
		TurningOrbit.Update(2, 0, false, false, false,
			FAcCameraOrbitYaw::HasPlayerMotion(Position, Position, 0, 2), 0.99, 0.1f), 120.0f);
	TestTrue(TEXT("Turning in place starts a smooth return after timeout"),
		TurningOrbit.Update(4, 0, false, false, false,
			FAcCameraOrbitYaw::HasPlayerMotion(Position, Position, 2, 4), 1.0, 0.1f) < 120.0f);
	FAcCameraOrbitYaw MovingFollowOrbit;
	MovingFollowOrbit.Update(0, 90, true, false, false, false, 0, 0.1f);
	MovingFollowOrbit.Update(0, 0, false, false, false, true, 2.0, 0.1f);
	FAcCameraOrbitYaw StationaryFollowOrbit = MovingFollowOrbit;
	const float WithoutFollowTurn = StationaryFollowOrbit.Update(
		0, 0, false, false, false, true, 2.1, 0.1f);
	const float WithFollowTurn = MovingFollowOrbit.Update(
		12, 0, false, false, false, true, 2.1, 0.1f);
	TestTrue(TEXT("Recentering applies character turns without smoothing them"),
		FMath::IsNearlyEqual(
			FMath::FindDeltaAngleDegrees(WithoutFollowTurn, WithFollowTurn), 12.0f, 0.001f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCameraOrbitRigTest,
	"Mattekar.Camera.OrbitRig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCameraOrbitRigTest::RunTest(const FString&)
{
	FAcCameraOrbitRig Rig;
	const FVector Pivot(1000, 2000, 155);
	Rig.Update(Pivot, FRotator(-15, 0, 0), 600, 0, 0.0f);
	for (int32 Frame = 0; Frame < 30; ++Frame)
	{
		Rig.Update(Pivot, FRotator(-35, Frame < 15 ? 120 : -120, 0), 600, 0, 1.0f / 60.0f);
		const FVector Location = Rig.GetCameraLocation();
		TestTrue(TEXT("Stationary orbit pivot does not drift"), Rig.GetPivot().Equals(Pivot));
		TestTrue(TEXT("Orbit never cuts across the circle or pumps its radius"),
			FMath::IsNearlyEqual(FVector::Distance(Location, Pivot), 600.0, 0.001));
		TestTrue(TEXT("Position and aim use the same orbit angle"),
			(Location + Rig.GetRotation().Vector() * 600.0).Equals(Pivot, 0.001));
	}
	Rig.Update(Pivot, FRotator(-15, 90, 0), 600, 50, 0.0f);
	TestTrue(TEXT("Shoulder view preserves its camera-local offset"),
		Rig.GetRotation().UnrotateVector(Rig.GetCameraLocation() - Pivot)
			.Equals(FVector(-600, 50, 0), 0.001));
	const FVector MovingPivot = Pivot + FVector(420, -175, 900);
	Rig.Update(MovingPivot, FRotator(-15, 120, 0), 600, 50, 1.0f / 60.0f);
	TestTrue(TEXT("Moving character and camera pivot translate together"),
		Rig.GetPivot().Equals(MovingPivot));
	TestEqual(TEXT("Free distance is not filtered again"), Rig.ResolveCollisionDistance(350, false, 0.016f), 350.0f);
	TestEqual(TEXT("Zoom out is not double-smoothed"), Rig.ResolveCollisionDistance(430, false, 0.016f), 430.0f);
	TestEqual(TEXT("Zoom in is not double-smoothed"), Rig.ResolveCollisionDistance(350, false, 0.016f), 350.0f);
	TestEqual(TEXT("Collision clips inward immediately"), Rig.ResolveCollisionDistance(200, true, 0.016f), 200.0f);
	const float Recovering = Rig.ResolveCollisionDistance(350, false, 0.016f);
	TestTrue(TEXT("Collision recovery eases out"), Recovering > 200 && Recovering < 350);
	for (int32 Frame = 0; Frame < 100; ++Frame) { Rig.ResolveCollisionDistance(350, false, 0.016f); }
	TestEqual(TEXT("Finished recovery no longer delays zoom"), Rig.ResolveCollisionDistance(430, false, 0.016f), 430.0f);
	// #3713: outdoor map mode ignores collision; a recovery under way when it starts is over, so leaving it at once does
	// not ease the follow view out.
	Rig.ResolveCollisionDistance(200, true, 0.016f);
	TestEqual(TEXT("A view that ignores collision takes its distance at once"), Rig.IgnoreCollision(45000.0f), 45000.0f);
	TestEqual(TEXT("and leaves no recovery behind"), Rig.ResolveCollisionDistance(600, false, 0.016f), 600.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCameraOrbitReturnFromOriginalViewTest,
	"Mattekar.Camera.OrbitRigReturnFromOriginalView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCameraOrbitReturnFromOriginalViewTest::RunTest(const FString&)
{
	constexpr float DeltaSeconds = 1.0f / 60.0f;
	FAcCameraOrbitRig Rig;
	Rig.Update(FVector::ZeroVector, FRotator(-15, 0, 0), 600, 0, DeltaSeconds);
	Rig.ResolveCollisionDistance(200, true, DeltaSeconds);

	Rig.Reset();
	const FVector CurrentPivot(130, -90, 150);
	const FRotator CurrentRotation(-20, 120, 0);
	Rig.Update(CurrentPivot, CurrentRotation, 400, 50, DeltaSeconds);

	TestTrue(TEXT("The first Remastered frame points along the current aim"),
		Rig.GetRotation().Equals(CurrentRotation, 0.001));
	TestTrue(TEXT("The first Remastered frame uses the current pivot, arm and shoulder"),
		CurrentRotation.UnrotateVector(Rig.GetCameraLocation() - CurrentPivot)
			.Equals(FVector(-400, 50, 0), 0.001));
	TestEqual(TEXT("An earlier collision cannot shorten the returning camera arm"),
		Rig.ResolveCollisionDistance(400, false, DeltaSeconds), 400.0f);

	Rig.Update(CurrentPivot, FRotator(-20, 150, 0), 400, 50, DeltaSeconds);
	const double NextYaw = Rig.GetRotation().Yaw;
	TestTrue(TEXT("Subsequent Remastered frames still smooth new turns"), NextYaw > 120 && NextYaw < 150);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCameraProximityFadeTest,
	"Mattekar.Camera.ProximityFade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCameraProximityFadeTest::RunTest(const FString&)
{
	// The shipped tuning: fade from 220 cm, a 0.9 ghost from 140 cm.
	const auto Fade = [](float DistanceCm) { return FAcCameraProximityFade::Dissolve(DistanceCm, 220.0f, 140.0f, 0.9f); };
	TestEqual(TEXT("A camera beyond the fade zone leaves the character opaque"), Fade(300.0f), 0.0f);
	TestEqual(TEXT("Halfway into the fade zone the character is half the ghost"), Fade(180.0f), 0.45f, 1.0e-4f);
	TestEqual(TEXT("The closest zoom keeps the ghost, not a hidden character"), Fade(120.0f), 0.9f, 1.0e-4f);
	// #8286: a wall pushing the camera into the head hid the body but left a ghost of the ears across the view.
	TestEqual(TEXT("A camera inside the head hides the character"), Fade(50.0f), 1.0f);
	TestEqual(TEXT("A camera at the pivot hides the character"), Fade(0.0f), 1.0f);
	float Previous = 0.0f;
	bool bMonotonic = true;
	for (float DistanceCm = 300.0f; DistanceCm >= 0.0f; DistanceCm -= 5.0f)
	{
		const float Current = Fade(DistanceCm);
		bMonotonic = bMonotonic && Current >= Previous;
		Previous = Current;
	}
	TestTrue(TEXT("The fade only deepens as the camera closes in"), bMonotonic);
	TestTrue(TEXT("A fade zone tuned inside the hide band still starts smoothly"),
		FAcCameraProximityFade::Dissolve(99.0f, 60.0f, 40.0f, 0.9f) < 0.05f);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWorldClickDiagnosticsTest,
	"Mattekar.Camera.WorldClickDiagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWorldClickDiagnosticsTest::RunTest(const FString&)
{
	// #8422: a world click that selects nothing names why, so a player's log tells the cause apart.
	FAcWorldClickRelease Release;
	Release.bPressAccepted = true;
	Release.bPressHeld = true;
	TestTrue(TEXT("A latched click needs no reason"), Release.DescribeDroppedClick(1).IsEmpty());
	Release.bDragged = true;
	TestTrue(TEXT("A drag is not a dropped click"), Release.DescribeDroppedClick(0).IsEmpty());
	Release.bDragged = false;
	Release.HudAtRelease = TEXT("Chat");
	TestEqual(TEXT("A release on a HUD panel names it"), Release.DescribeDroppedClick(0),
		FString(TEXT("released on a HUD panel (Chat)")));
	Release.ViewportBlocker = TEXT("Slate hit SButton outside the game viewport");
	TestEqual(TEXT("The release names the widget that took the hit"), Release.DescribeDroppedClick(0),
		Release.ViewportBlocker);
	Release.bMouseLook = true;
	TestEqual(TEXT("A held mouse-look is named"), Release.DescribeDroppedClick(0), FString(TEXT("mouse-look held")));
	Release.Suppression = TEXT("text entry");
	TestEqual(TEXT("Suppression is named first among release causes"), Release.DescribeDroppedClick(0),
		FString(TEXT("input held back by text entry")));
	Release.bPressHeld = false;
	TestEqual(TEXT("An accepted press cancelled mid-press names the cause it saw at release"),
		Release.DescribeDroppedClick(0), FString(TEXT("the click was cancelled before its release (input held back by text entry)")));
	Release.Suppression.Reset();
	Release.bMouseLook = false;
	Release.ViewportBlocker.Reset();
	Release.HudAtRelease.Reset();
	TestEqual(TEXT("A cancelled click with no cause at release still says it was cancelled"),
		Release.DescribeDroppedClick(0), FString(TEXT("the click was cancelled before its release")));
	Release.bPressAccepted = false;
	TestEqual(TEXT("A press that never reached the game says so"), Release.DescribeDroppedClick(0),
		FString(TEXT("the press never reached the game")));
	Release.PressRefusal = TEXT("pressed on a Decal window");
	TestEqual(TEXT("A refused press carries its refusal"), Release.DescribeDroppedClick(0),
		FString(TEXT("the press was refused: pressed on a Decal window")));

	FAcRepeatLogThrottle Throttle(2.0, 30.0);
	TestTrue(TEXT("The first reason logs"), Throttle.ShouldLog(TEXT("A"), 100.0));
	TestFalse(TEXT("A new reason inside the floor waits"), Throttle.ShouldLog(TEXT("B"), 101.0));
	TestTrue(TEXT("A new reason after the floor logs"), Throttle.ShouldLog(TEXT("B"), 103.0));
	TestFalse(TEXT("The same reason waits for the repeat window"), Throttle.ShouldLog(TEXT("B"), 120.0));
	TestTrue(TEXT("A stuck reason shows up again after the repeat window"), Throttle.ShouldLog(TEXT("B"), 134.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWorldClickSlateRoutingTest,
	"Mattekar.Camera.WorldClickSlateRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWorldClickSlateRoutingTest::RunTest(const FString&)
{
	FSlateApplication& Slate = FSlateApplication::Get();
	const TSharedRef<FSlateVirtualUserHandle> Handle = Slate.FindOrCreateVirtualUser(8422);
	const TSharedPtr<FSlateUser> User = Slate.GetUser(Handle->GetUserIndex());
	if (!TestTrue(TEXT("The test has a virtual Slate user"), User.IsValid()))
	{
		return false;
	}
	const TSharedRef<SVirtualWindow> Window = SNew(SVirtualWindow);
	const TSharedRef<SViewport> Viewport = SNew(SViewport);
	const TSharedRef<SButton> Button = SNew(SButton);
	const TSharedRef<SOverlay> Overlay = SNew(SOverlay)
		+ SOverlay::Slot()[Viewport]
		+ SOverlay::Slot()[Button];
	Window->SetContent(Overlay);
	const auto MakeHitPath = [&Window, &Overlay](const TSharedRef<SWidget>& Hit)
	{
		FArrangedChildren Arranged(EVisibility::All);
		Arranged.AddWidget(FArrangedWidget(Window, FGeometry()));
		Arranged.AddWidget(FArrangedWidget(Overlay, FGeometry()));
		Arranged.AddWidget(FArrangedWidget(Hit, FGeometry()));
		return FWidgetPath(Window, Arranged);
	};
	const FWidgetPath ButtonHit = MakeHitPath(Button);
	const FWidgetPath WorldHit = MakeHitPath(Viewport);
	constexpr uint32 PointerIndex = 0;
	if (!TestTrue(TEXT("A UI button can capture the pointer"), User->SetPointerCaptor(PointerIndex, Button, ButtonHit)))
	{
		return false;
	}
	TestEqual(TEXT("The button keeps its capture even when the pointer hits the world"),
		AcViewportPointerRouting::DescribeBlocker(WorldHit, *Viewport, User.Get(), PointerIndex),
		FString(TEXT("pointer captured by SButton")));
	User->ReleaseCapture(PointerIndex);
	TestFalse(TEXT("Slate has yet to deliver mouse enter to the viewport"), Viewport->IsHovered());
	TestTrue(TEXT("The first press after UI capture can start selection or orbit before mouse enter"),
		AcViewportPointerRouting::DescribeBlocker(WorldHit, *Viewport, User.Get(), PointerIndex).IsEmpty());
	TestEqual(TEXT("An actual hit on UI still refuses the world press"),
		AcViewportPointerRouting::DescribeBlocker(ButtonHit, *Viewport, User.Get(), PointerIndex),
		FString(TEXT("Slate hit SButton outside the game viewport")));
	return true;
}
#endif
