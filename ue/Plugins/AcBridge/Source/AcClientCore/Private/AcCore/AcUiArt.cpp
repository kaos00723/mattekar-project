#include "AcCore/AcUiArt.h"

#include "AcCore/AcByteReader.h"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

namespace AcCore
{
	static constexpr uint32_t FormatA8 = 28;
	static constexpr uint32_t FormatLandscapeAlpha = 244;
	static constexpr uint32_t FormatJpeg = 500;
	static constexpr size_t GlyphRecordSize = 11;
	static constexpr uint16_t FallbackCodeUnit = '?';

	struct FPixelLayout
	{
		uint32_t Format = 0;
		uint32_t BytesPerPixel = 0;
		uint32_t Red = 0;
		uint32_t Green = 0;
		uint32_t Blue = 0;
		uint32_t Alpha = 0;
	};

	// The color formats retail describes by channel masks (re/wire/ui-art.md).
	static constexpr FPixelLayout PixelLayouts[] = {
		{20, 3, 0xFF0000, 0xFF00, 0xFF, 0}, // R8G8B8
		{21, 4, 0xFF0000, 0xFF00, 0xFF, 0xFF000000}, // A8R8G8B8
		{22, 4, 0xFF0000, 0xFF00, 0xFF, 0}, // X8R8G8B8
		{23, 2, 0xF800, 0x7E0, 0x1F, 0}, // R5G6B5
		{24, 2, 0x7C00, 0x3E0, 0x1F, 0}, // X1R5G5B5
		{25, 2, 0x7C00, 0x3E0, 0x1F, 0x8000}, // A1R5G5B5
		{26, 2, 0xF00, 0xF0, 0xF, 0xF000}, // A4R4G4B4
		{30, 2, 0xF00, 0xF0, 0xF, 0}, // X4R4G4B4
		{31, 4, 0x3FF, 0xFFC00, 0x3FF00000, 0xC0000000}, // A2B10G10R10
		{32, 4, 0xFF, 0xFF00, 0xFF0000, 0xFF000000}, // A8B8G8R8
		{33, 4, 0xFF, 0xFF00, 0xFF0000, 0}, // X8B8G8R8
		{35, 4, 0x3FF00000, 0xFFC00, 0x3FF, 0xC0000000}, // A2R10G10B10
		{240, 4, 0xFF000000, 0xFF0000, 0xFF00, 0xFF}, // R8G8B8A8
		{241, 4, 0xFF, 0xFF00, 0xFF0000, 0xFF000000}, // A8B8G8R8
		{242, 3, 0xFF, 0xFF00, 0xFF0000, 0}, // B8G8R8
		{243, 3, 0xFF0000, 0xFF00, 0xFF, 0}, // Landscape R8G8B8
	};

	static const FPixelLayout* FindPixelLayout(uint32_t Format)
	{
		const auto Found = std::find_if(std::begin(PixelLayouts), std::end(PixelLayouts),
			[Format](const FPixelLayout& Layout) { return Layout.Format == Format; });
		return Found == std::end(PixelLayouts) ? nullptr : Found;
	}

	// One channel scaled to eight bits, as retail's blit does.
	static uint32_t ReadChannel(uint32_t Pixel, uint32_t Mask)
	{
		const uint32_t LowBit = Mask & (~Mask + 1u);
		return (Pixel & Mask) / LowBit * 255u / (Mask / LowBit);
	}

	bool DecodeUiSurface(const uint8_t* Bytes, size_t Size, FUiSurface& OutSurface)
	{
		OutSurface = {};
		FByteReader Reader(Bytes, Size);
		FUiSurface Surface;
		int32_t Width = 0;
		int32_t Height = 0;
		uint32_t PayloadSize = 0;
		Reader.ReadU32(Surface.Id);
		Reader.ReadU32(Surface.Category);
		Reader.ReadI32(Width);
		Reader.ReadI32(Height);
		Reader.ReadU32(Surface.Format);
		Reader.ReadU32(PayloadSize);
		const uint8_t* Payload = nullptr;
		if (!Reader.ReadBytes(PayloadSize, Payload) || Width < 0 || Height < 0)
		{
			return false;
		}
		Surface.Width = static_cast<uint32_t>(Width);
		Surface.Height = static_cast<uint32_t>(Height);
		if (Surface.Format == FormatJpeg)
		{
			// The stored dimensions are zero; the stream carries its own.
			Surface.Kind = EUiSurfaceKind::Jpeg;
			Surface.Jpeg.assign(Payload, Payload + PayloadSize);
			OutSurface = std::move(Surface);
			return true;
		}
		const FPixelLayout* Layout = FindPixelLayout(Surface.Format);
		const bool bAlpha = Surface.Format == FormatA8 || Surface.Format == FormatLandscapeAlpha;
		if (!Layout && !bAlpha)
		{
			return false;
		}
		const uint64_t BytesPerPixel = Layout ? Layout->BytesPerPixel : 1;
		const uint64_t PixelCount = uint64_t{Surface.Width} * Surface.Height;
		// Every format has at least one byte per pixel, so a valid count never exceeds the
		// payload, which bounds the product and the allocation by the record's own size.
		if (PixelCount > PayloadSize || PixelCount * BytesPerPixel != PayloadSize)
		{
			return false;
		}
		if (!Layout)
		{
			Surface.Kind = EUiSurfaceKind::Alpha;
			Surface.Alpha.assign(Payload, Payload + PayloadSize);
		}
		else
		{
			Surface.Kind = EUiSurfaceKind::Pixels;
			Surface.Pixels.resize(static_cast<size_t>(PixelCount));
			for (size_t Index = 0; Index < Surface.Pixels.size(); ++Index)
			{
				uint32_t Pixel = 0;
				std::memcpy(&Pixel, Payload + Index * Layout->BytesPerPixel, Layout->BytesPerPixel);
				// The blit gives a format without alpha an opaque one.
				const uint32_t Alpha = Layout->Alpha ? ReadChannel(Pixel, Layout->Alpha) : 0xFFu;
				Surface.Pixels[Index] = Alpha << 24 | ReadChannel(Pixel, Layout->Red) << 16 |
					ReadChannel(Pixel, Layout->Green) << 8 | ReadChannel(Pixel, Layout->Blue);
			}
		}
		OutSurface = std::move(Surface);
		return true;
	}

	bool FUiFont::Decode(const uint8_t* Bytes, size_t Size, FUiFont& OutFont)
	{
		OutFont = {};
		FByteReader Reader(Bytes, Size);
		FUiFont Font;
		uint32_t Count = 0;
		Reader.ReadU32(Font.Metrics.Id);
		Reader.ReadU32(Font.Metrics.MaxCharHeight);
		Reader.ReadU32(Font.Metrics.MaxCharWidth);
		Reader.ReadU32(Count);
		if (Reader.HasFailed() || Count > 0xFFFF || Count > Reader.GetRemaining() / GlyphRecordSize)
		{
			return false;
		}
		Font.Glyphs.resize(Count);
		for (FUiGlyph& Glyph : Font.Glyphs)
		{
			Reader.ReadU16(Glyph.CodeUnit);
			Reader.ReadU16(Glyph.AtlasX);
			Reader.ReadU16(Glyph.AtlasY);
			Reader.ReadU8(Glyph.Width);
			Reader.ReadU8(Glyph.Height);
			Reader.ReadI8(Glyph.BearingBefore);
			Reader.ReadI8(Glyph.BearingAfter);
			Reader.ReadI8(Glyph.BearingTop);
		}
		Reader.ReadU32(Font.Metrics.HorizontalBorder);
		Reader.ReadU32(Font.Metrics.VerticalBorder);
		Reader.ReadI32(Font.Metrics.BaselineOffset);
		Reader.ReadU32(Font.Metrics.ForegroundSurface);
		Reader.ReadU32(Font.Metrics.BackgroundSurface);
		if (Reader.HasFailed() || Reader.GetRemaining())
		{
			return false;
		}
		if (!Font.Glyphs.empty())
		{
			// The map spans the lowest to highest listed unit. A later duplicate wins, and a
			// unit in the span that no glyph lists keeps index zero.
			uint16_t Min = 0xFFFF;
			uint16_t Max = 0;
			for (const FUiGlyph& Glyph : Font.Glyphs)
			{
				Min = std::min(Min, Glyph.CodeUnit);
				Max = std::max(Max, Glyph.CodeUnit);
			}
			Font.MinCodeUnit = Min;
			Font.CharacterMap.assign(size_t{Max} - Min + 1, 0);
			for (size_t Index = 0; Index < Font.Glyphs.size(); ++Index)
			{
				Font.CharacterMap[Font.Glyphs[Index].CodeUnit - Min] = static_cast<uint16_t>(Index);
			}
		}
		OutFont = std::move(Font);
		return true;
	}

	bool FUiFont::ContainsCodeUnit(uint16_t CodeUnit) const
	{
		const size_t Offset = static_cast<size_t>(CodeUnit) - MinCodeUnit;
		return !Glyphs.empty() && CodeUnit >= MinCodeUnit && Offset < CharacterMap.size();
	}

	const FUiGlyph* FUiFont::FindGlyph(uint32_t CodePoint) const
	{
		if (Glyphs.empty())
		{
			return nullptr;
		}
		uint16_t CodeUnit = static_cast<uint16_t>(CodePoint);
		for (;;)
		{
			const size_t Offset = static_cast<size_t>(CodeUnit) - MinCodeUnit;
			if (CodeUnit >= MinCodeUnit && Offset < CharacterMap.size())
			{
				return &Glyphs[CharacterMap[Offset]];
			}
			if (CodeUnit == FallbackCodeUnit)
			{
				return nullptr;
			}
			CodeUnit = FallbackCodeUnit;
		}
	}
}
