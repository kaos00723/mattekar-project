#include "AcRuntimeMaterialBinding.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRuntimeContentAdditiveMasterTest,
	"Mattekar.RuntimeContent.AdditiveMaster",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #8361: a retail model's additive surface at full luminosity is the unlit texel, added after the
// tone curve like retail's display-space add. One below it takes light, which only the scene pass
// can expose and tone map, so it binds the Lit twin drawn there.
bool FAcRuntimeContentAdditiveMasterTest::RunTest(const FString& Parameters)
{
	struct FCase
	{
		const TCHAR* Name;
		uint32 SurfaceType;
		float Luminosity;
		bool bDisplayReferred;
	};
	const FCase Cases[] = {
		{TEXT("A luminous additive surface"), 0x10102u, 1.0f, true},
		{TEXT("A brighter one"), 0x10102u, 2.0f, true},
		{TEXT("The spire beam at luminosity 0"), 0x10102u, 0.0f, false},
		{TEXT("A half-luminous one"), 0x10102u, 0.5f, false},
		{TEXT("A Luminous-flagged one at luminosity 0"), 0x10142u, 0.0f, true},
	};
	for (const FCase& Case : Cases)
	{
		FAcRuntimeMaterialBindingData Data;
		Data.SurfaceType = Case.SurfaceType;
		Data.BlendMode = EAcRuntimeMaterialBlendMode::Additive;
		Data.Luminosity = Case.Luminosity;
		Data.ColorArgb = 0xFF4080C0u;
		FAcRuntimeMaterialInstance Instance;
		FString Error;
		if (!TestTrue(FString::Printf(TEXT("%s binds"), Case.Name),
				FAcRuntimeMaterialBinding::CreateTransientWithTexture(Data, nullptr, Instance, Error)))
		{
			AddError(Error);
			continue;
		}
		const UMaterial* Master = Instance.Material->GetMaterial();
		if (!TestNotNull(FString::Printf(TEXT("%s has a master"), Case.Name), Master))
		{
			continue;
		}
		TestEqual(FString::Printf(TEXT("%s picks its master"), Case.Name), Master->GetName(),
			FString(Case.bDisplayReferred ? TEXT("M_RuntimeContentAdditive") : TEXT("M_RuntimeContentAdditiveLit")));
		TestEqual(FString::Printf(TEXT("%s draws after the tone curve only when display-referred"), Case.Name),
			Master->TranslucencyPass.GetValue() == MTP_AfterMotionBlur, Case.bDisplayReferred);
		TestEqual(FString::Printf(TEXT("%s adds"), Case.Name), Master->GetBlendMode(), BLEND_Additive);
	}
	return true;
}
#endif
