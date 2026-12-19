#include "AcUiSkin.h"

#include "AcBridgeLog.h"
#include "AcUiTheme.h"

#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Layout/Geometry.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif

namespace AcUiSkinPrivate
{
	static void OnSkinChanged(IConsoleVariable* Variable)
	{
		(void)Variable;
		AcUiTheme::Reload();
	}

	static TAutoConsoleVariable<FString> CVarSkin(
		TEXT("ac.Ui.Skin"),
		TEXT(""),
		TEXT("The interface skin windows draw from, over the theme's own (Content/Mattekar/UI/Theme/skin.<name>.json): "
			"classic, acui, or none for the token drawing. Empty (the default): the theme's. A developer's switch; "
			"repainted at once."),
		FConsoleVariableDelegate::CreateStatic(&OnSkinChanged),
		ECVF_Default);

	/** A missing texture is looked for again after this long, so a piece imported meanwhile (the editor) shows. */
	static constexpr double MissRetrySeconds = 5.0;

	struct FLoadedPiece
	{
		TStrongObjectPtr<UTexture2D> Texture;
		/** The other sets' textures, as Piece.Sets draws them. */
		TArray<TStrongObjectPtr<UTexture2D>, TInlineAllocator<4>> SetTextures;
		AcUiSkin::FPiece Piece;
	};

	struct FSkinState
	{
		bool bRead = false;
		TOptional<AcUiSkin::FSkinSpec> Spec;
		/** By texture name; never freed, so a pointer handed out stays valid. */
		TMap<FName, TUniquePtr<FLoadedPiece>> Loaded;
		/** When a texture was last found missing. */
		TMap<FName, double> Misses;
	};

	/** By skin; each held apart, so a spec pointer handed out survives another skin's first read. */
	static TMap<FName, TUniquePtr<FSkinState>> GSkins;

	static bool ReadPair(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, FVector2D& OutPair)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object->TryGetArrayField(Key, Values) || Values->Num() != 2)
		{
			return false;
		}
		OutPair = FVector2D((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber());
		return true;
	}

	static void ReadMargins(const TSharedPtr<FJsonObject>& Object, FMargin& OutMargins)
	{
		const TArray<TSharedPtr<FJsonValue>>* Margins = nullptr;
		if (Object->TryGetArrayField(TEXT("margins"), Margins) && Margins->Num() == 4)
		{
			OutMargins = FMargin(static_cast<float>((*Margins)[0]->AsNumber()),
				static_cast<float>((*Margins)[1]->AsNumber()), static_cast<float>((*Margins)[2]->AsNumber()),
				static_cast<float>((*Margins)[3]->AsNumber()));
		}
	}

	/** Load a piece's texture, finished building (the editor builds one in the background); null when missing. */
	static UTexture2D* LoadPieceTexture(const FString& AssetRoot, const FString& Texture)
	{
		const FString Asset = FString::Printf(TEXT("%s/%s.%s"), *AssetRoot, *Texture, *Texture);
		UTexture2D* Loaded = LoadObject<UTexture2D>(nullptr, *Asset, nullptr, LOAD_NoWarn | LOAD_Quiet);
#if WITH_EDITOR
		// The editor builds a loaded texture in the background and shows a small stand-in meanwhile; a brush made then
		// kept drawing the stand-in. Finish it first.
		if (Loaded && Loaded->IsCompiling())
		{
			FTextureCompilingManager::Get().FinishCompilation({Loaded});
		}
#endif
		return Loaded;
	}

	static bool ReadDraw(const FString& Draw, AcUiSkin::EDraw& OutDraw)
	{
		using AcUiSkin::EDraw;
		static const TPair<const TCHAR*, EDraw> Names[] = {{TEXT("whole"), EDraw::Whole},
			{TEXT("nine-slice"), EDraw::NineSlice}, {TEXT("tile"), EDraw::Tile}, {TEXT("tile-x"), EDraw::TileX},
			{TEXT("tile-y"), EDraw::TileY}};
		for (const TPair<const TCHAR*, EDraw>& Name : Names)
		{
			if (Draw.Equals(Name.Key, ESearchCase::CaseSensitive))
			{
				OutDraw = Name.Value;
				return true;
			}
		}
		return false;
	}

	/** The states to try for State before the family's resting picture, nearest first. */
	static void StateKin(FName State, TArray<FName, TInlineAllocator<4>>& OutKin)
	{
		const FString Name = State.ToString();
		if (Name == TEXT("held"))
		{
			OutKin.Add(TEXT("pressed"));
		}
		else if (Name == TEXT("pressed"))
		{
			OutKin.Add(TEXT("held"));
		}
		// A compound state falls back to its resting part: "on_hover" and "current_hover" to "on" and "current", an
		// interaction's; "disabled_on" to "on".
		FString Left;
		FString Right;
		if (Name.Split(TEXT("_"), &Left, &Right))
		{
			const bool bRightIsInteraction = Right == TEXT("hover") || Right == TEXT("held") || Right == TEXT("pressed");
			OutKin.Add(FName(bRightIsInteraction ? *Left : *Right));
		}
	}
}

namespace AcUiSkin
{
	bool Parse(const FString& Json, FSkinSpec& OutSkin, FString& OutError)
	{
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
		{
			OutError = TEXT("not a JSON object");
			return false;
		}
		FString Schema;
		if (!Root->TryGetStringField(TEXT("schema"), Schema) || Schema != TEXT("mattekar.ui.skin"))
		{
			OutError = TEXT("schema is not mattekar.ui.skin");
			return false;
		}
		OutSkin = FSkinSpec();
		FString Name;
		Root->TryGetStringField(TEXT("name"), Name);
		OutSkin.Name = FName(*Name);
		Root->TryGetStringField(TEXT("assetRoot"), OutSkin.AssetRoot);
		Root->TryGetStringField(TEXT("texturePrefix"), OutSkin.TexturePrefix);
		Root->TryGetNumberField(TEXT("texelsPerUnit"), OutSkin.TexelsPerUnit);
		Root->TryGetBoolField(TEXT("premultiplied"), OutSkin.bPremultipliedAlpha);
		if (OutSkin.AssetRoot.IsEmpty() || OutSkin.TexelsPerUnit <= 0.0)
		{
			OutError = TEXT("assetRoot or texelsPerUnit missing");
			return false;
		}
		// The other texture sets, keyed for the pieces by their number ("80").
		TMap<FString, int32> SetIndexByKey;
		const TArray<TSharedPtr<FJsonValue>>* Sets = nullptr;
		if (Root->TryGetArrayField(TEXT("sets"), Sets))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Sets)
			{
				const TSharedPtr<FJsonObject>* Object = nullptr;
				FSetSpec Set;
				double Key = 0.0;
				if (!Value.IsValid() || !Value->TryGetObject(Object) || !(*Object)->TryGetNumberField(TEXT("set"), Key)
					|| !(*Object)->TryGetNumberField(TEXT("texelsPerUnit"), Set.TexelsPerUnit)
					|| !(*Object)->TryGetStringField(TEXT("assetRoot"), Set.AssetRoot) || Set.TexelsPerUnit <= 0.0
					|| Set.AssetRoot.IsEmpty())
				{
					UE_LOG(LogAcUi, Warning, TEXT("Skin %s: a set skipped (no set, texelsPerUnit or assetRoot)"), *Name);
					continue;
				}
				SetIndexByKey.Add(FString::FromInt(FMath::RoundToInt32(Key)), OutSkin.Sets.Add(MoveTemp(Set)));
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Pieces = nullptr;
		if (!Root->TryGetArrayField(TEXT("pieces"), Pieces))
		{
			OutError = TEXT("no pieces");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Pieces)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object))
			{
				continue;
			}
			FPieceSpec Spec;
			FString PieceName;
			FString Family;
			FString State;
			FString Draw;
			(*Object)->TryGetStringField(TEXT("name"), PieceName);
			if (PieceName.IsEmpty() || !(*Object)->TryGetStringField(TEXT("draw"), Draw)
				|| !AcUiSkinPrivate::ReadDraw(Draw, Spec.Draw))
			{
				UE_LOG(LogAcUi, Warning, TEXT("Skin %s: piece '%s' skipped (no name or an unknown draw '%s')"),
					*Name, *PieceName, *Draw);
				continue;
			}
			Spec.Name = FName(*PieceName);
			Spec.Family = (*Object)->TryGetStringField(TEXT("family"), Family) ? FName(*Family) : Spec.Name;
			Spec.State = (*Object)->TryGetStringField(TEXT("state"), State) ? FName(*State) : NAME_None;
			FVector2D Size{FVector2D::ZeroVector};
			if (!AcUiSkinPrivate::ReadPair(*Object, TEXT("display"), Spec.Display))
			{
				if (!AcUiSkinPrivate::ReadPair(*Object, TEXT("size"), Size))
				{
					UE_LOG(LogAcUi, Warning, TEXT("Skin %s: piece '%s' skipped (no size or display)"), *Name, *PieceName);
					continue;
				}
				Spec.Display = Size / OutSkin.TexelsPerUnit;
			}
			AcUiSkinPrivate::ReadMargins(*Object, Spec.MarginTexels);
			double Pad = 0.0;
			(*Object)->TryGetNumberField(TEXT("pad"), Pad);
			Spec.Pad = static_cast<float>(Pad);
			const TSharedPtr<FJsonObject>* PieceSets = nullptr;
			if ((*Object)->TryGetObjectField(TEXT("sets"), PieceSets))
			{
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : (*PieceSets)->Values)
				{
					const int32* SetIndex = SetIndexByKey.Find(Entry.Key);
					const TSharedPtr<FJsonObject>* SetObject = nullptr;
					FPieceSetSpec Set;
					if (!SetIndex || !Entry.Value.IsValid() || !Entry.Value->TryGetObject(SetObject)
						|| !AcUiSkinPrivate::ReadPair(*SetObject, TEXT("size"), Set.SizeTexels)
						|| Set.SizeTexels.X <= 0.0 || Set.SizeTexels.Y <= 0.0)
					{
						continue;
					}
					Set.SetIndex = *SetIndex;
					AcUiSkinPrivate::ReadMargins(*SetObject, Set.MarginTexels);
					Spec.Sets.Add(Set);
				}
			}
			OutSkin.Pieces.Add(Spec);
		}
		return true;
	}

	const FPieceSpec* Resolve(const FSkinSpec& Skin, FName Family, FName State)
	{
		const auto FindExact = [&Skin, Family](FName Wanted) -> const FPieceSpec*
		{
			return Skin.Pieces.FindByPredicate([Family, Wanted](const FPieceSpec& Spec)
				{ return Spec.Family == Family && Spec.State == Wanted; });
		};
		if (const FPieceSpec* Exact = FindExact(State))
		{
			return Exact;
		}
		TArray<FName, TInlineAllocator<4>> Kin;
		if (!State.IsNone())
		{
			AcUiSkinPrivate::StateKin(State, Kin);
		}
		Kin.Append({NAME_None, FName(TEXT("ready")), FName(TEXT("off"))});
		for (const FName Each : Kin)
		{
			if (const FPieceSpec* Near = FindExact(Each))
			{
				return Near;
			}
		}
		return nullptr;
	}

	FVector2D FPiece::GetBoxSize() const
	{
		return Brush.ImageSize - FVector2D(2.0 * Pad, 2.0 * Pad);
	}

	FPickedSet FPiece::PickSet(float PixelsPerUnit) const
	{
		// A hair under a set's density still takes it: a UI scale of 1 must not reach for the next set up.
		constexpr float Tolerance = 0.01f;
		FPickedSet Best{&Brush, TexelsPerUnit};
		FPickedSet Densest = Best;
		bool bFound = TexelsPerUnit + Tolerance >= PixelsPerUnit;
		for (const FPieceSet& Set : Sets)
		{
			if (Set.TexelsPerUnit > Densest.TexelsPerUnit)
			{
				Densest = {&Set.Brush, Set.TexelsPerUnit};
			}
			if (Set.TexelsPerUnit + Tolerance >= PixelsPerUnit && (!bFound || Set.TexelsPerUnit < Best.TexelsPerUnit))
			{
				Best = {&Set.Brush, Set.TexelsPerUnit};
				bFound = true;
			}
		}
		return bFound ? Best : Densest;
	}

	float GetPixelsPerUnit(const FPiece& Piece, const FGeometry& Geometry, const FVector2f& Size)
	{
		float PixelsPerUnit = Geometry.GetAccumulatedLayoutTransform().GetScale();
		const FVector2D Box = Piece.GetBoxSize();
		if (Piece.Brush.DrawAs == ESlateBrushDrawType::Image && Piece.Brush.Tiling == ESlateBrushTileType::NoTile
			&& Box.X > 0.0 && Box.Y > 0.0)
		{
			// A whole picture fills its box, so one drawn larger than its own needs that many more texels.
			PixelsPerUnit *= FMath::Max(1.0f, FMath::Max(Size.X / static_cast<float>(Box.X),
				Size.Y / static_cast<float>(Box.Y)));
		}
		return PixelsPerUnit;
	}

	void MakeBrush(const FSkinSpec& Skin, const FPieceSpec& Spec, FSlateBrush& OutBrush)
	{
		OutBrush.DrawAs = Spec.Draw == EDraw::NineSlice ? ESlateBrushDrawType::Box : ESlateBrushDrawType::Image;
		switch (Spec.Draw)
		{
		case EDraw::Tile: OutBrush.Tiling = ESlateBrushTileType::Both; break;
		case EDraw::TileX: OutBrush.Tiling = ESlateBrushTileType::Horizontal; break;
		case EDraw::TileY: OutBrush.Tiling = ESlateBrushTileType::Vertical; break;
		default: OutBrush.Tiling = ESlateBrushTileType::NoTile; break;
		}
		OutBrush.ImageSize = Spec.Display;
		// The margins follow from the display size at the skin's density, not the texture's own size: in the editor
		// that reads wrong until the texture has compiled, which made margins overlap on a fresh launch (#7687).
		const double Width = Spec.Display.X * Skin.TexelsPerUnit;
		const double Height = Spec.Display.Y * Skin.TexelsPerUnit;
		OutBrush.Margin = FMargin(0.0f);
		if (Width > 0.0 && Height > 0.0)
		{
			OutBrush.Margin = FMargin(Spec.MarginTexels.Left / Width, Spec.MarginTexels.Top / Height,
				Spec.MarginTexels.Right / Width, Spec.MarginTexels.Bottom / Height);
		}
	}

	FName GetActiveSkin()
	{
		const FString Forced = AcUiSkinPrivate::CVarSkin.GetValueOnGameThread();
		if (Forced.IsEmpty())
		{
			return AcUiTheme::Get().Skin;
		}
		return Forced == TEXT("none") ? NAME_None : FName(*Forced);
	}

	const FSkinSpec* FindSkin(FName Skin)
	{
		using namespace AcUiSkinPrivate;
		check(IsInGameThread());
		if (Skin.IsNone())
		{
			return nullptr;
		}
		TUniquePtr<FSkinState>& Slot = GSkins.FindOrAdd(Skin);
		if (!Slot)
		{
			Slot = MakeUnique<FSkinState>();
		}
		FSkinState& State = *Slot;
		if (!State.bRead)
		{
			State.bRead = true;
			const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Mattekar/UI/Theme"),
				FString::Printf(TEXT("skin.%s.json"), *Skin.ToString()));
			FString Json;
			FSkinSpec Spec;
			FString Error;
			if (!FFileHelper::LoadFileToString(Json, *Path))
			{
				UE_LOG(LogAcUi, Warning, TEXT("Skin: %s not found; the kit's drawing stays"), *Path);
			}
			else if (!Parse(Json, Spec, Error))
			{
				UE_LOG(LogAcUi, Warning, TEXT("Skin: %s ignored: %s"), *Path, *Error);
			}
			else
			{
				State.Spec = MoveTemp(Spec);
			}
		}
		return State.Spec.IsSet() ? &State.Spec.GetValue() : nullptr;
	}

	const FPiece* FindIn(FName Skin, FName Family, FName State)
	{
		using namespace AcUiSkinPrivate;
		const FSkinSpec* Spec = FindSkin(Skin);
		const FPieceSpec* PieceSpec = Spec ? Resolve(*Spec, Family, State) : nullptr;
		if (!PieceSpec)
		{
			return nullptr;
		}
		FSkinState& SkinState = *GSkins.FindChecked(Skin);
		if (const TUniquePtr<FLoadedPiece>* Found = SkinState.Loaded.Find(PieceSpec->Name))
		{
			return &(*Found)->Piece;
		}
		const double Now = FPlatformTime::Seconds();
		if (const double* Missed = SkinState.Misses.Find(PieceSpec->Name); Missed && Now - *Missed < MissRetrySeconds)
		{
			return nullptr;
		}
		const FString Texture = Spec->TexturePrefix + PieceSpec->Name.ToString();
		UTexture2D* Loaded = LoadPieceTexture(Spec->AssetRoot, Texture);
		if (!Loaded)
		{
			SkinState.Misses.Add(PieceSpec->Name, Now);
			return nullptr;
		}
		TUniquePtr<FLoadedPiece> Piece = MakeUnique<FLoadedPiece>();
		Piece->Texture.Reset(Loaded);
		Piece->Piece.Brush.SetResourceObject(Loaded);
		MakeBrush(*Spec, *PieceSpec, Piece->Piece.Brush);
		Piece->Piece.Pad = PieceSpec->Pad;
		Piece->Piece.TexelsPerUnit = static_cast<float>(Spec->TexelsPerUnit);
		Piece->Piece.bPremultipliedAlpha = Spec->bPremultipliedAlpha;
		// The other sets draw the same box: the base brush with their texture and their margins' share of it. A set
		// whose texture is missing is left out, and its draws take the nearest set there is.
		for (const FPieceSetSpec& SetSpec : PieceSpec->Sets)
		{
			UTexture2D* SetTexture = Spec->Sets.IsValidIndex(SetSpec.SetIndex)
				? LoadPieceTexture(Spec->Sets[SetSpec.SetIndex].AssetRoot, Texture) : nullptr;
			if (!SetTexture)
			{
				continue;
			}
			FPieceSet& Set = Piece->Piece.Sets.AddDefaulted_GetRef();
			Set.Brush = Piece->Piece.Brush;
			Set.Brush.SetResourceObject(SetTexture);
			Set.Brush.Margin = FMargin(SetSpec.MarginTexels.Left / SetSpec.SizeTexels.X,
				SetSpec.MarginTexels.Top / SetSpec.SizeTexels.Y, SetSpec.MarginTexels.Right / SetSpec.SizeTexels.X,
				SetSpec.MarginTexels.Bottom / SetSpec.SizeTexels.Y);
			Set.TexelsPerUnit = static_cast<float>(Spec->Sets[SetSpec.SetIndex].TexelsPerUnit);
			Piece->SetTextures.Emplace(SetTexture);
		}
		Piece->Piece.Sets.Sort([](const FPieceSet& Left, const FPieceSet& Right)
			{ return Left.TexelsPerUnit < Right.TexelsPerUnit; });
		SkinState.Misses.Remove(PieceSpec->Name);
		return &SkinState.Loaded.Add(PieceSpec->Name, MoveTemp(Piece))->Piece;
	}

	const FPiece* Find(FName Family, FName State)
	{
		const FName Skin = GetActiveSkin();
		return Skin.IsNone() ? nullptr : FindIn(Skin, Family, State);
	}

	bool HasExactState(FName Family, FName State)
	{
		const FName Skin = GetActiveSkin();
		const FSkinSpec* Spec = Skin.IsNone() ? nullptr : FindSkin(Skin);
		if (!Spec || Family.IsNone())
		{
			return false;
		}
		for (const FPieceSpec& Piece : Spec->Pieces)
		{
			if (Piece.Family == Family && Piece.State == State)
			{
				return true;
			}
		}
		return false;
	}

	void Draw(const FPiece& Piece, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Position, const FVector2f& Size, ESlateDrawEffect Effect, const FLinearColor& Tint)
	{
		const FVector2f Grown = Size + FVector2f(2.0f * Piece.Pad, 2.0f * Piece.Pad);
		if (Grown.X <= 0.0f || Grown.Y <= 0.0f)
		{
			return;
		}
		// Drawn in texel space and scaled down, so a nine-slice's edges and a tile's repeat (both of which Slate sizes
		// from the texture itself) come out at the skin's density; a whole picture just fills its box either way.
		const FVector2f Origin = Position - FVector2f(Piece.Pad, Piece.Pad);
		const FPickedSet Set = Piece.PickSet(GetPixelsPerUnit(Piece, Geometry, Size));
		const float Density = Set.TexelsPerUnit > 0.0f ? Set.TexelsPerUnit : 1.0f;
		ESlateDrawEffect EffectiveEffect = Effect;
		FLinearColor EffectiveTint = Tint;
		if (Piece.bPremultipliedAlpha)
		{
			EffectiveEffect |= ESlateDrawEffect::PreMultipliedAlpha;
			// Slate's DisabledEffect scales only OutColor.a by 0.45 in SlateElementPixelShader.usf, leaving
			// premultiplied RGB unscaled; fold that fade into EffectiveTint.A and scale RGB below.
			if (EnumHasAnyFlags(EffectiveEffect, ESlateDrawEffect::DisabledEffect))
			{
				EffectiveEffect &= ~ESlateDrawEffect::DisabledEffect;
				EffectiveTint.A *= 0.45f;
			}
			const float Alpha = FMath::Clamp(EffectiveTint.A, 0.0f, 1.0f);
			EffectiveTint.A = Alpha;
			if (Alpha < 1.0f)
			{
				// Under gamma-corrected SDR Slate, ApplyGammaCorrection applies LinearTo709 (SlateShaders.cpp:123,
				// GammaCorrectionCommon.ush:7) before sRGB blending; invert Rec.709 on Alpha so output luminance scales
				// by Alpha. When NoGamma bypasses GammaCorrect, scale linearly by Alpha.
				const bool bGammaBypassed = EnumHasAnyFlags(EffectiveEffect, ESlateDrawEffect::NoGamma);
				const float RgbScale = bGammaBypassed
					? Alpha
					: (Alpha > 0.081f ? FMath::Pow((Alpha + 0.099f) / 1.099f, 1.0f / 0.45f) : Alpha / 4.5f);
				EffectiveTint.R *= RgbScale;
				EffectiveTint.G *= RgbScale;
				EffectiveTint.B *= RgbScale;
			}
		}
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
			Geometry.ToPaintGeometry(Grown * Density, FSlateLayoutTransform(1.0f / Density, Origin)), Set.Brush,
			EffectiveEffect, EffectiveTint);
	}
}
