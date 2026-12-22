#include "AcStarSkyAssetGenInternal.h"

#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionEyeAdaptationInverse.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionWorldPosition.h"

// ---- M_AcLightningBolt: procedural branching storm lightning ribbon (#8958) ----
// Additive HDR plasma core + electric blue-violet corona rendered in MTP_AfterDOF so UE bloom
// produces an authentic halo while depth-testing cleanly behind mountains, trees, and roofs.
static const TCHAR* LightningBoltCode()
{
	return TEXT(R"HLSL(
float branchWeight = VertexColor.r;
float restrikeWeight = VertexColor.g;
float isImpact = VertexColor.b;
float edgeFade = VertexAlpha;

if (isImpact > 0.5)
{
	float2 q = UV * 2.0 - 1.0;
	float r2 = dot(q, q);
	float flash = exp(-r2 * 6.5) * 2.2 + exp(-r2 * 1.8) * 0.55;
	float3 impactCol = lerp(float3(1.10, 1.06, 1.25), float3(0.55, 0.72, 1.45), saturate(r2 * 1.2 + Afterglow * 0.5));
	return impactCol * (flash * ImpactIntensity * Brightness);
}

// Stepped-leader reveal sweeps smoothly from cloud origin (UV.y=0) to ground/tip (UV.y=1).
float leaderMask = smoothstep(BoltProgress + 0.05, BoltProgress - 0.03, UV.y);
// Main trunk pulses on secondary restrikes; outer forks decay cleanly after the primary stroke.
float channelEnvelope = lerp(BranchIntensity, CoreIntensity, restrikeWeight) * branchWeight;

float crossDist = abs(UV.x * 2.0 - 1.0);
float d2 = crossDist * crossDist;
// Tight blazing plasma core (~14% of ribbon width) + cyan-white inner sheath + violet outer corona.
float core = exp(-d2 * 62.0);
float sheath = exp(-d2 * 11.0);
float corona = exp(-d2 * 2.4) * saturate(1.0 - d2);

// Ionized afterglow shifts the fading channel from white-hot toward electric violet-blue.
float3 coreTint = lerp(float3(1.18, 1.15, 1.30), float3(0.68, 0.80, 1.38), Afterglow * 0.75);
float3 sheathTint = lerp(float3(0.72, 0.86, 1.45), float3(0.45, 0.58, 1.30), Afterglow);
float3 coronaTint = float3(0.36, 0.50, 1.22);

float3 radiance = coreTint * (core * 4.2) + sheathTint * (sheath * 1.15) + coronaTint * (corona * 0.34);
// Gentle distance aerial softening past 3.5 km keeps far horizon bolts atmospheric without vanishing.
float distFade = lerp(1.0, 0.72, smoothstep(350000.0, 650000.0, ViewDepth));
return radiance * (channelEnvelope * leaderMask * edgeFade * distFade * Brightness);
)HLSL");
}

namespace AcStarSkyAssetGenInternal
{
	bool BuildLightningBoltMaterial()
	{
		return BuildSkyMaterial(TEXT("M_AcLightningBolt"), BLEND_Additive, MTP_AfterDOF, [](const FAcSkyMaterialGraph& Graph)
		{
			Graph.Material.TwoSided = true;
			Graph.Material.bUseTranslucencyVertexFog = false;
			Graph.Material.bApplyCloudFogging = false;
			Graph.Material.bComputeFogPerPixel = false;

			UMaterialExpressionVertexColor* VertexColor = AddSkyExpression<UMaterialExpressionVertexColor>(Graph.Material);
			UMaterialExpressionPixelDepth* ViewDepth = AddSkyExpression<UMaterialExpressionPixelDepth>(Graph.Material);
			UMaterialExpressionCustom* Bolt = Graph.Custom(
				TEXT("Procedural branching storm lightning plasma core and corona (#8958)"),
				CMOT_Float3,
				LightningBoltCode(),
				{ { TEXT("UV"), Graph.TexCoord(0) },
				  { TEXT("VertexColor"), VertexColor },
				  { TEXT("VertexAlpha"), VertexColor },
				  { TEXT("ViewDepth"), ViewDepth },
				  { TEXT("BoltProgress"), Graph.Scalar(TEXT("BoltProgress"), 1.0f) },
				  { TEXT("CoreIntensity"), Graph.Scalar(TEXT("CoreIntensity"), 0.0f) },
				  { TEXT("BranchIntensity"), Graph.Scalar(TEXT("BranchIntensity"), 0.0f) },
				  { TEXT("Afterglow"), Graph.Scalar(TEXT("Afterglow"), 0.0f) },
				  { TEXT("ImpactIntensity"), Graph.Scalar(TEXT("ImpactIntensity"), 0.0f) },
				  { TEXT("Brightness"), Graph.Scalar(TEXT("Brightness"), 12.0f) } });
			// Output 4 of UMaterialExpressionVertexColor is Alpha (output 0 is RGB).
			Bolt->Inputs[2].Input.Connect(4, VertexColor);

			// Partial eye-adaptation compensation keeps bolts searing bright during daylight storms
			// while preventing night strikes from clipping the whole frame to solid white.
			UMaterialExpressionScalarParameter* ExposureInvariance = Graph.Scalar(TEXT("ExposureInvariance"), 0.65f);
			UMaterialExpressionEyeAdaptationInverse* Adapted =
				AddSkyExpression<UMaterialExpressionEyeAdaptationInverse>(Graph.Material);
			Adapted->LightValueInput.Connect(0, Bolt);
			Adapted->AlphaInput.Connect(0, ExposureInvariance);
			Graph.Material.GetEditorOnlyData()->EmissiveColor.Connect(0, Adapted);
		});
	}

	// ---- M_AcRainCurtain: distant horizon rain curtains / virga (#8998) ----
	// Rendered in MTP_AfterMotionBlur (display-referred, matching M_AcWeatherDustSprite #8959) so
	// wide soft curtains never destabilize volumetric cloud TSR/DLSS temporal history while still
	// depth-testing cleanly behind nearer mountains and coastal islands.
	bool BuildRainCurtainMaterial()
	{
		return BuildSkyMaterial(TEXT("M_AcRainCurtain"), BLEND_Translucent, MTP_AfterMotionBlur, [](const FAcSkyMaterialGraph& Graph)
		{
			Graph.Material.TwoSided = true;
			Graph.Material.bUseTranslucencyVertexFog = false;
			Graph.Material.bApplyCloudFogging = false;
			Graph.Material.bComputeFogPerPixel = false;

			UMaterialExpressionWorldPosition* WorldPos = AddSkyExpression<UMaterialExpressionWorldPosition>(Graph.Material);
			UMaterialExpressionCameraPositionWS* CameraPos = AddSkyExpression<UMaterialExpressionCameraPositionWS>(Graph.Material);
			UMaterialExpressionCameraVectorWS* CameraVec = AddSkyExpression<UMaterialExpressionCameraVectorWS>(Graph.Material);
			UMaterialExpressionVertexColor* VertexColor = AddSkyExpression<UMaterialExpressionVertexColor>(Graph.Material);
			UMaterialExpressionVectorParameter* CloudParams =
				Graph.Vector(TEXT("CloudParams"), FLinearColor(0.6f, 0.6f, 240000.0f, 0.0f));
			UMaterialExpressionVectorParameter* CurtainParams =
				Graph.Vector(TEXT("CurtainParams"), FLinearColor(0.0f, 1.0f, 0.0f, 0.0f));

			UMaterialExpressionCustom* Curtain = Graph.Custom(
				TEXT("Distant horizon rain curtains & virga locked to volumetric StormCell cores (#8998)"),
				CMOT_Float3,
				TEXT("float3 DisplayCol = 0.0f;\n")
				TEXT("float Opacity = 0.0f;\n")
				TEXT("AcRainCurtainEvaluate(WorldPos, CameraPos, CameraVec, CurtainUV, float4(CardColor.rgb, CardColorA), ")
				TEXT("CloudTravel.rgb, WindDirection.rgb, float4(CloudParams.rgb, CloudParamsA), ")
				TEXT("float4(CurtainParams.rgb, CurtainParamsA), SunDirection.rgb, FogTint.rgb, ")
				TEXT("LightningPosKm.rgb, LightningIntensity, DisplayCol, Opacity);\n")
				TEXT("OutOpacity = Opacity;\n")
				TEXT("return DisplayCol;"),
				{ { TEXT("WorldPos"), WorldPos },
				  { TEXT("CameraPos"), CameraPos },
				  { TEXT("CameraVec"), CameraVec },
				  { TEXT("CurtainUV"), Graph.TexCoord(0) },
				  { TEXT("CardColor"), VertexColor },
				  { TEXT("CardColorA"), VertexColor },
				  { TEXT("CloudTravel"), Graph.Vector(TEXT("CloudTravel"), FLinearColor(0.0f, 0.0f, 900000.0f, 0.0f)) },
				  { TEXT("WindDirection"), Graph.Vector(TEXT("WindDirection"), FLinearColor(0.819f, 0.574f, 0.35f, 0.0f)) },
				  { TEXT("CloudParams"), CloudParams },
				  { TEXT("CloudParamsA"), CloudParams },
				  { TEXT("CurtainParams"), CurtainParams },
				  { TEXT("CurtainParamsA"), CurtainParams },
				  { TEXT("SunDirection"), Graph.Vector(TEXT("SunDirection"), FLinearColor(0.0f, 0.0f, 1.0f, 0.0f)) },
				  { TEXT("FogTint"), Graph.Vector(TEXT("FogTint"), FLinearColor(0.35f, 0.40f, 0.46f, 1.0f)) },
				  { TEXT("LightningPosKm"), Graph.Vector(TEXT("LightningPosKm"), FLinearColor::Black) },
				  { TEXT("LightningIntensity"), Graph.Scalar(TEXT("LightningIntensity"), 0.0f) } });
			// Output 4 of VertexColor / VectorParameter is Alpha (output 0 is RGB).
			Curtain->Inputs[5].Input.Connect(4, VertexColor);
			Curtain->Inputs[9].Input.Connect(4, CloudParams);
			Curtain->Inputs[11].Input.Connect(4, CurtainParams);
			Curtain->IncludeFilePaths.Add(TEXT("/Plugin/AcBridge/Private/AcRainCurtain.ush"));
			Curtain->AdditionalOutputs.Add({ TEXT("OutOpacity"), CMOT_Float1 });
			Curtain->RebuildOutputs();

			UMaterialEditorOnlyData& Inputs = *Graph.Material.GetEditorOnlyData();
			Inputs.EmissiveColor.Connect(0, Curtain);
			Inputs.Opacity.Connect(1, Curtain);
		});
	}

	// ---- M_AcRainbow: physically oriented rainbows during sun-breaks and passing showers (#9068) ----
	// Additive display-referred pass in MTP_AfterMotionBlur (matching #8959 and #8998) so the broad
	// spectral dispersion arc never destabilizes TSR/DLSS volumetric cloud history while depth-testing
	// cleanly behind nearer hills, trees, and buildings.
	bool BuildRainbowMaterial()
	{
		return BuildSkyMaterial(TEXT("M_AcRainbow"), BLEND_Additive, MTP_AfterMotionBlur, [](const FAcSkyMaterialGraph& Graph)
		{
			Graph.Material.TwoSided = false;
			Graph.Material.bUseTranslucencyVertexFog = false;
			Graph.Material.bApplyCloudFogging = false;
			Graph.Material.bComputeFogPerPixel = false;

			UMaterialExpressionWorldPosition* WorldPos = AddSkyExpression<UMaterialExpressionWorldPosition>(Graph.Material);
			UMaterialExpressionCameraPositionWS* CameraPos = AddSkyExpression<UMaterialExpressionCameraPositionWS>(Graph.Material);
			UMaterialExpressionVectorParameter* CloudParams =
				Graph.Vector(TEXT("CloudParams"), FLinearColor(0.55f, 0.50f, 250000.0f, 0.0f));
			UMaterialExpressionVectorParameter* RainbowParams =
				Graph.Vector(TEXT("RainbowParams"), FLinearColor(0.0f, 0.0f, 1.0f, 0.0f));

			UMaterialExpressionCustom* Rainbow = Graph.Custom(
				TEXT("Physically oriented primary and secondary rainbows (#9068)"),
				CMOT_Float3,
				TEXT("return AcRainbowEvaluate(WorldPos, CameraPos, SunDirection.rgb, SunColor.rgb, ")
				TEXT("CloudTravel.rgb, WindDirection.rgb, float4(CloudParams.rgb, CloudParamsA), ")
				TEXT("float4(RainbowParams.rgb, RainbowParamsA));"),
				{ { TEXT("WorldPos"), WorldPos },
				  { TEXT("CameraPos"), CameraPos },
				  { TEXT("SunDirection"), Graph.Vector(TEXT("SunDirection"), FLinearColor(0.0f, 0.0f, 1.0f, 0.0f)) },
				  { TEXT("SunColor"), Graph.Vector(TEXT("SunColor"), FLinearColor::White) },
				  { TEXT("CloudTravel"), Graph.Vector(TEXT("CloudTravel"), FLinearColor(0.0f, 0.0f, 620000.0f, 0.0f)) },
				  { TEXT("WindDirection"), Graph.Vector(TEXT("WindDirection"), FLinearColor(0.819f, 0.574f, 0.0f, 0.0f)) },
				  { TEXT("CloudParams"), CloudParams },
				  { TEXT("CloudParamsA"), CloudParams },
				  { TEXT("RainbowParams"), RainbowParams },
				  { TEXT("RainbowParamsA"), RainbowParams } });
			// Output 4 of VectorParameter is Alpha (output 0 is RGB).
			Rainbow->Inputs[7].Input.Connect(4, CloudParams);
			Rainbow->Inputs[9].Input.Connect(4, RainbowParams);
			Rainbow->IncludeFilePaths.Add(TEXT("/Plugin/AcBridge/Private/AcRainbow.ush"));

			Graph.Material.GetEditorOnlyData()->EmissiveColor.Connect(0, Rainbow);
		});
	}

	// ---- M_AcGroundWindWisp: ground-hugging snow spindrift and desert sand wisps (#8997) ----
	// Display-referred MTP_AfterMotionBlur (matching #8959 and #8998) so sweeping ground ribbons
	// never shimmer volumetric clouds while depth-testing cleanly around rocks, trees, and characters.
	bool BuildGroundWindWispMaterial()
	{
		return BuildSkyMaterial(TEXT("M_AcGroundWindWisp"), BLEND_Translucent, MTP_AfterMotionBlur, [](const FAcSkyMaterialGraph& Graph)
		{
			Graph.Material.TwoSided = true;
			Graph.Material.bUseTranslucencyVertexFog = false;
			Graph.Material.bApplyCloudFogging = false;
			Graph.Material.bComputeFogPerPixel = false;

			UMaterialExpressionWorldPosition* WorldPos = AddSkyExpression<UMaterialExpressionWorldPosition>(Graph.Material);
			UMaterialExpressionCameraPositionWS* CameraPos = AddSkyExpression<UMaterialExpressionCameraPositionWS>(Graph.Material);
			UMaterialExpressionVertexColor* VertexColor = AddSkyExpression<UMaterialExpressionVertexColor>(Graph.Material);
			UMaterialExpressionVectorParameter* WispParams =
				Graph.Vector(TEXT("WispParams"), FLinearColor(0.0f, 1.0f, 0.0f, 0.0f));

			UMaterialExpressionCustom* Wisp = Graph.Custom(
				TEXT("Ground-hugging snow spindrift and desert sand wisps (#8997)"),
				CMOT_Float3,
				TEXT("float3 DisplayCol = 0.0f;\n")
				TEXT("float Opacity = 0.0f;\n")
				TEXT("AcGroundWindWispEvaluate(WorldPos, CameraPos, WispUV, float4(RibbonColor.rgb, RibbonColorA), ")
				TEXT("float4(WispParams.rgb, WispParamsA), SunDirection.rgb, SunColor.rgb, FogTint.rgb, DisplayCol, Opacity);\n")
				TEXT("OutOpacity = Opacity;\n")
				TEXT("return DisplayCol;"),
				{ { TEXT("WorldPos"), WorldPos },
				  { TEXT("CameraPos"), CameraPos },
				  { TEXT("WispUV"), Graph.TexCoord(0) },
				  { TEXT("RibbonColor"), VertexColor },
				  { TEXT("RibbonColorA"), VertexColor },
				  { TEXT("WispParams"), WispParams },
				  { TEXT("WispParamsA"), WispParams },
				  { TEXT("SunDirection"), Graph.Vector(TEXT("SunDirection"), FLinearColor(0.0f, 0.0f, 1.0f, 0.0f)) },
				  { TEXT("SunColor"), Graph.Vector(TEXT("SunColor"), FLinearColor::White) },
				  { TEXT("FogTint"), Graph.Vector(TEXT("FogTint"), FLinearColor(0.45f, 0.50f, 0.55f, 1.0f)) } });
			// Output 4 of VertexColor / VectorParameter is Alpha (output 0 is RGB).
			Wisp->Inputs[4].Input.Connect(4, VertexColor);
			Wisp->Inputs[6].Input.Connect(4, WispParams);
			Wisp->IncludeFilePaths.Add(TEXT("/Plugin/AcBridge/Private/AcGroundWindWisp.ush"));
			Wisp->AdditionalOutputs.Add({ TEXT("OutOpacity"), CMOT_Float1 });
			Wisp->RebuildOutputs();

			UMaterialEditorOnlyData& Inputs = *Graph.Material.GetEditorOnlyData();
			Inputs.EmissiveColor.Connect(0, Wisp);
			Inputs.Opacity.Connect(1, Wisp);
		});
	}
}
