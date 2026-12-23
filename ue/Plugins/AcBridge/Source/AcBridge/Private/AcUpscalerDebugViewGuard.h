#pragma once

class FSceneView;
class FSceneViewFamily;
struct FEngineShowFlags;

// Keeps a vendor temporal upscaler (DLSS, FSR) out of a frame the engine renders with spatial
// upscaling (issues #3923, #9245).
//
// A buffer or subsurface visualization (ShowFlag.VisualizeBuffer, ShowFlag.VisualizeSSS) makes
// the engine fall back from temporal to spatial upscaling (SceneRendering.cpp,
// PrepareViewRectsForRendering), but DLSS's view extension still installs itself as the frame's
// temporal upscaler and then asserts that it got TemporalUpscale, which takes the editor down.
// The vendored plugin is not ours to edit, so this registers an is-active functor with every
// IUpscalerModularFeature (the engine's interface for steering an upscaler without depending on
// its plugin). The functor answers "not this frame" while such a view is on and gives no answer
// otherwise, so the upscaler's own checks decide every other frame and DLSS returns the frame
// after the view is turned off.
//
// FSR has no such feature: it attaches when a view asks for TemporalUpscale. The engine only falls
// back later, on the render thread, so FSR asserts there the same way. A view extension of ours makes
// the engine's fallback early, while the view is set up, and FSR then leaves the frame alone.
namespace AcUpscalerDebugViewGuard
{
	// Register with every upscaler modular feature, now and as one registers later.
	void Startup();
	void Shutdown();

	// Whether a frame with these final show flags is rendered with spatial upscaling whatever
	// the upscaler (the engine's own fallback condition for a temporal upscale).
	bool RequiresSpatialUpscale(const FEngineShowFlags& ShowFlags);

	// Give a view of such a frame the engine's spatial fallback now; any other view is left as it is.
	void ApplySpatialFallback(const FSceneViewFamily& ViewFamily, FSceneView& View);
}
