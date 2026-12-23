#include "AcCharacterPresentationDomain.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCreaturePilotComponent.h"
#include "AcCreaturePilotRegistration.h"
#include "AcCreaturePilotSetComponent.h"
#include "AcParticleTestWorld.h"
#include "AcPresentationFrame.h"
#include "Misc/AutomationTest.h"
#include "Tickable.h"
#include "UObject/StrongObjectPtr.h"

namespace AcCreatureReplacementTickTestPrivate
{
	// Runs where the bridge subsystem does: after the physics tick groups, before the late one.
	class FTickAsSubsystem final : public FTickableGameObject
	{
	public:
		FTickAsSubsystem(UWorld* InWorld, TFunction<void()> InWork) : World(InWorld), Work(MoveTemp(InWork)) {}
		void Tick(float DeltaTime) override { Work(); }
		TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(FTickAsSubsystem, STATGROUP_Tickables); }
		UWorld* GetTickableGameObjectWorld() const override { return World; }
		bool IsTickableInEditor() const override { return true; }

	private:
		UWorld* World = nullptr;
		TFunction<void()> Work;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCreatureReplacementTickTest,
	"AcBridge.CreaturePilot.ReplacementTicks", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A registration sleeps while nothing in the frame wears its setup, ticks in the very frame such an object arrives, and
// keeps ticking after it leaves until its creature and payload are gone (#9386).
bool FAcCreatureReplacementTickTest::RunTest(const FString& Parameters)
{
	using namespace AcCreatureReplacementTickTestPrivate;
	AcParticleComponentTestPrivate::FScopedParticleWorld TestWorld;
	UWorld* World = TestWorld.GetWorld();
	if (!TestNotNull(TEXT("isolated world"), World)) { return false; }
	TStrongObjectPtr<UAcCharacterPresentationDomain> Domain(NewObject<UAcCharacterPresentationDomain>());
	auto Register = [World, &Domain](uint32 SetupId, uint32 ClassId)
	{
		AActor* Host = World->SpawnActor<AActor>();
		UAcCreaturePilotSetComponent* Set = NewObject<UAcCreaturePilotSetComponent>(Host);
		Host->AddInstanceComponent(Set);
		Set->RegisterComponent();
		Domain->CreatureReplacements.Add(AcCreaturePilotRegistrationKey(SetupId, ClassId), Set);
		return Set;
	};
	UAcCreaturePilotSetComponent* Drudge = Register(0x02000001, 7);
	UAcCreaturePilotSetComponent* Olthoi = Register(0x02000002, 0);
	FAcCoherentPresentationFrameV1 Frame;
	Domain->UpdateCreatureReplacementTicks(Frame);
	TestFalse(TEXT("no creature, no tick"), Drudge->IsComponentTickEnabled() || Olthoi->IsComponentTickEnabled());

	FAcAnimatedObjectPresentationFrameV1& Object = Frame.Objects.AddDefaulted_GetRef();
	Object.Object.object_id = 5;
	Object.Object.cell_id = 1;
	Object.Object.setup_id = 0x02000001;
	{
		// The seeded instance is cleared by the component's own tick, which shows that it ran.
		FTickAsSubsystem Subsystem(World, [&Domain, &Frame, Drudge]()
		{
			Domain->UpdateCreatureReplacementTicks(Frame);
			Drudge->Instances.Add(5);
		});
		World->SetShouldTick(true);
		World->Tick(LEVELTICK_All, 0.016f);
		World->SetShouldTick(false);
	}
	TestTrue(TEXT("an arriving creature ticks its registration in the same frame"), Drudge->Instances.IsEmpty());
	TestTrue(TEXT("its registration stays awake"), Drudge->IsComponentTickEnabled());
	TestFalse(TEXT("another setup's registration stays asleep"), Olthoi->IsComponentTickEnabled());

	Drudge->Instances.Add(5);
	Frame.Objects.Reset();
	Domain->UpdateCreatureReplacementTicks(Frame);
	TestTrue(TEXT("a bound creature that left still has to be let go"), Drudge->IsComponentTickEnabled());
	Drudge->Instances.Reset();
	Drudge->Authored = MakeShared<FAcCreaturePilotAuthored>();
	Domain->UpdateCreatureReplacementTicks(Frame);
	TestTrue(TEXT("a held payload still has to be released"), Drudge->IsComponentTickEnabled());
	Drudge->Authored.Reset();
	Domain->UpdateCreatureReplacementTicks(Frame);
	TestFalse(TEXT("then it sleeps again"), Drudge->IsComponentTickEnabled());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
