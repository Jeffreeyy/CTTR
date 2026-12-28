// Renderer override parsing adapted from ps2-native-recomp, GPL-3.0-or-later.
// What each fix sets follows GameEntry::applyGSHardwareFixes in PCSX2 v2.8.2's pcsx2/GameDatabase.cpp (Copyright 2002-2026 PCSX2 Dev Team, GPL-3.0+).
#include "gs/pcsx2/profile.hpp"

#include "GS/GS.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>

namespace cttr::machine::gs::pcsx2 {

namespace {

using Options = Pcsx2Config::GSOptions;

enum class Result
{
	set,
	hint,    // PCSX2 only shows a message for it
	unknown, // no such fix, or no such function in the renderer
	value,   // PCSX2 ignores a value out of range too
};

template <typename T>
Result ranged(T& field, int value, T last)
{
	if (value < 0 || value > static_cast<int>(last))
		return Result::value;
	field = static_cast<T>(value);
	return Result::set;
}

template <typename T>
constexpr T before(T count)
{
	return static_cast<T>(static_cast<int>(count) - 1);
}

Result set_fix(Options& gs, std::string_view name, std::string_view text)
{
	// Functions of the renderer, by name. Zero clears a previous selection.
	const auto function = [&](s16& field, s16 (*lookup)(std::string_view)) {
		const s16 id = lookup(text);
		if (id < 0 && text != "0")
			return Result::unknown;
		field = id;
		return Result::set;
	};
	if (name == "getSkipCount")
		return function(gs.GetSkipCountFunctionId, GSLookupGetSkipCountFunctionId);
	if (name == "beforeDraw")
		return function(gs.BeforeDrawFunctionId, GSLookupBeforeDrawFunctionId);
	if (name == "moveHandler")
		return function(gs.MoveHandlerFunctionId, GSLookupMoveHandlerFunctionId);

	int value = 1;
	if (!text.empty())
	{
		const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
		if (error != std::errc() || end != text.data() + text.size())
			return Result::value;
	}

#define GS_SWITCH(fix, field) \
	if (name == fix) \
	{ \
		gs.field = value > 0; \
		return Result::set; \
	}
	GS_SWITCH("cpuFramebufferConversion", UserHacks_CPUFBConversion)
	GS_SWITCH("readTCOnClose", UserHacks_ReadTCOnClose)
	GS_SWITCH("disableDepthSupport", UserHacks_DisableDepthSupport)
	GS_SWITCH("preloadFrameData", PreloadFrameWithGSData)
	GS_SWITCH("disablePartialInvalidation", UserHacks_DisablePartialInvalidation)
	GS_SWITCH("alignSprite", UserHacks_AlignSpriteX)
	GS_SWITCH("mergeSprite", UserHacks_MergePPSprite)
	GS_SWITCH("forceEvenSpritePosition", UserHacks_ForceEvenSpritePosition)
	GS_SWITCH("nativePaletteDraw", UserHacks_NativePaletteDraw)
	GS_SWITCH("estimateTextureRegion", UserHacks_EstimateTextureRegion)
	GS_SWITCH("drawBuffering", UserHacks_DrawBuffering)
	GS_SWITCH("PCRTCOffsets", PCRTCOffsets)
	GS_SWITCH("PCRTCOverscan", PCRTCOverscan)
	GS_SWITCH("mipmap", HWMipmap)
	GS_SWITCH("accurateAlphaTest", HWAccurateAlphaTest)
#undef GS_SWITCH

	if (name == "autoFlush")
		return ranged(gs.UserHacks_AutoFlush, value, GSHWAutoFlushLevel::Enabled);
	if (name == "textureInsideRT")
		return ranged(gs.UserHacks_TextureInsideRt, value, GSTextureInRtMode::MergeTargets);
	if (name == "limit24BitDepth")
		return ranged(gs.UserHacks_Limit24BitDepth, value, GSLimit24BitDepth::PrioritizeLower);
	if (name == "bilinearUpscale")
		return ranged(gs.UserHacks_BilinearHack, value, before(GSBilinearDirtyMode::MaxCount));
	if (name == "halfPixelOffset")
		return ranged(gs.UserHacks_HalfPixelOffset, value, before(GSHalfPixelOffset::MaxCount));
	if (name == "nativeScaling")
		return ranged(gs.UserHacks_NativeScaling, value, before(GSNativeScaling::MaxCount));
	if (name == "gpuTargetCLUT")
		return ranged(gs.UserHacks_GPUTargetCLUTMode, value, GSGPUTargetCLUTMode::InsideTarget);

	if (name == "skipDrawStart" || name == "skipDrawEnd" || name == "roundSprite" || name == "cpuSpriteRenderBW" || name == "cpuSpriteRenderLevel" || name == "cpuCLUTRender")
	{
		if (value < 0)
			return Result::value;
		if (name == "skipDrawStart")
			gs.SkipDrawStart = value;
		else if (name == "skipDrawEnd")
			gs.SkipDrawEnd = value;
		else if (name == "roundSprite")
			gs.UserHacks_RoundSprite = static_cast<s8>(value);
		else if (name == "cpuSpriteRenderBW")
			gs.UserHacks_CPUSpriteRenderBW = static_cast<u8>(value);
		else if (name == "cpuSpriteRenderLevel")
			gs.UserHacks_CPUSpriteRenderLevel = static_cast<u8>(value);
		else
			gs.UserHacks_CPUCLUTRender = static_cast<u8>(value);
		return Result::set;
	}

	if (name == "trilinearFiltering")
		return ranged(gs.TriFilter, value, TriFiltering::Forced);
	if (name == "deinterlace")
		return ranged(gs.InterlaceMode, value, before(GSInterlaceMode::Count));
	if (name == "texturePreloading")
		return ranged(gs.TexturePreloading, value, TexturePreloadingLevel::Full);
	if (name == "gpuPaletteConversion")
	{
		// 2: on if whole textures are preloaded, else as it was
		if (value <= 1)
			gs.GPUPaletteConversion = value != 0;
		else if (gs.TexturePreloading == TexturePreloadingLevel::Full)
			gs.GPUPaletteConversion = true;
		return Result::set;
	}
	if (name == "minimumBlendingLevel" || name == "maximumBlendingLevel")
	{
		AccBlendLevel limit;
		const Result result = ranged(limit, value, AccBlendLevel::Maximum);
		if (result == Result::set)
			gs.AccurateBlendingUnit = name[1] == 'i' ? std::max(gs.AccurateBlendingUnit, limit) : std::min(gs.AccurateBlendingUnit, limit);
		return result;
	}
	if (name == "recommendedBlendingLevel" || name == "recommendedAccurateAlphaTest" || name == "recommendedHWAA1")
		return Result::hint;
	return Result::unknown;
}

} // namespace

void apply_profile(Options& gs, int blending, std::string_view overrides)
{
	// SLUS-21191 settings from PCSX2 v2.8.2 GameIndex.yaml.
	const char* enabled = std::getenv("PS2_GS_LIST");
	if (!enabled || std::string_view(enabled) != "0")
	{
		gs.UserHacks_HalfPixelOffset = GSHalfPixelOffset::NativeWTexOffset;
		gs.UserHacks_NativePaletteDraw = true;
		gs.PCRTCOverscan = true;
	}
	gs.MaskUpscalingHacks();

	// Manual overrides also apply at native scale.
	if (blending >= 0)
		gs.AccurateBlendingUnit = static_cast<AccBlendLevel>(std::min(blending, static_cast<int>(AccBlendLevel::Maximum)));
	while (!overrides.empty())
	{
		const auto end = overrides.find(',');
		auto item = overrides.substr(0, end);
		overrides.remove_prefix(end == overrides.npos ? overrides.size() : end + 1);
		while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
		while (!item.empty() && item.back() == ' ') item.remove_suffix(1);
		if (item.empty()) continue;
		const auto split = item.find('=');
		const auto value = split == item.npos ? std::string_view{} : item.substr(split + 1);
		if (set_fix(gs, item.substr(0, split), value) != Result::set)
			std::fprintf(stderr, "[gs] ignored PS2_GS_FIXES entry %.*s\n", static_cast<int>(item.size()), item.data());
	}
	gs.SkipDrawEnd = std::max(gs.SkipDrawStart, gs.SkipDrawEnd);
}

} // namespace cttr::machine::gs::pcsx2
