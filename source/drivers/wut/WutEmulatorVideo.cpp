/****************************************************************************
 * DOSBox Wii
 * Daryl Borth 2026
 * WutEmulatorVideo.cpp
 ***************************************************************************/
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <vector>

#include <coreinit/memdefaultheap.h>
#include <gx2/mem.h>
#include <gx2/surface.h>
#include <gx2/utils.h>
#include <coreinit/cache.h>
#include <dmae/mem.h>
#include <dmae/sync.h>
#include <whb/gfx.h>

#include "WutEmulatorVideo.h"
#include "WutVideoDriver.h"
#include "WutOutputFilter.h"
#include "../EmulatorVideoLayout.h"
#include "shaders/Texture2DShader.h"

namespace
{
	// RGB565 channel -> 8 bit expansion (replicating the top bits into the bottom)
	struct Rgb565Tables
	{
		uint8_t r5[32];
		uint8_t g6[64];

		Rgb565Tables()
		{
			for (int i = 0; i < 32; i++)
				r5[i] = (uint8_t)((i << 3) | (i >> 2));
			for (int i = 0; i < 64; i++)
				g6[i] = (uint8_t)((i << 2) | (i >> 4));
		}
	};

	const Rgb565Tables tables;

	void PixelRectToNdc(float x, float y, float w, float h, int designWidth, int designHeight, float offset[3], float scale[3])
	{
		float centerPxX = x + w * 0.5f;
		float centerPxY = y + h * 0.5f;

		offset[0] = (centerPxX / designWidth) * 2.0f - 1.0f;
		offset[1] = 1.0f - (centerPxY / designHeight) * 2.0f;
		offset[2] = 0.0f;

		scale[0] = w / designWidth;
		scale[1] = h / designHeight;
		scale[2] = 1.0f;
	}
}

WutEmulatorVideo::WutEmulatorVideo()
{
	GX2InitSampler(&sampler, GX2_TEX_CLAMP_MODE_CLAMP, GX2_TEX_XY_FILTER_MODE_LINEAR);
}

WutEmulatorVideo::~WutEmulatorVideo()
{
	destroyTexture();
	free(screenshotSnapshot);
	screenshotSnapshot = nullptr;
}

void WutEmulatorVideo::init(VideoDriver* driver)
{
	videoDriver = static_cast<WutVideoDriver*>(driver);
}

/****************************************************************************
 * resetVideo
 *
 * The emulator takes (or takes back) the display. Nothing about the GX2
 * state needs reconfiguring - WutVideoDriver::prepareFrame() rebinds both
 * targets every frame - so only the placement is recomputed.
 ***************************************************************************/
void WutEmulatorVideo::resetVideo()
{
	drawnFrameShown = false;
	placementDirty = true;
}

/****************************************************************************
 * stopVideo
 *
 * Waits for the GPU to retire the last submitted frame, so nothing of it is
 * still in flight when the menu starts drawing.
 ***************************************************************************/
void WutEmulatorVideo::stopVideo()
{
	videoDriver->waitForIdle();
}

void WutEmulatorVideo::setPixelAspect(float scaleX, float scaleY)
{
	if (scaleX <= 0.0f) scaleX = 1.0f;
	if (scaleY <= 0.0f) scaleY = 1.0f;
	if (scaleX == pixelAspectX && scaleY == pixelAspectY)
		return;

	pixelAspectX = scaleX;
	pixelAspectY = scaleY;
	placementDirty = true;
}

void WutEmulatorVideo::settingsChanged()
{
	samplerDirty = true;
	placementDirty = true;
}

EmulatorVideoCapabilities WutEmulatorVideo::getCapabilities() const
{
	EmulatorVideoCapabilities caps;
	caps.scanlines = true;
	caps.sharpFilter = true;
	// Each output's real shape is known, so there is nothing to tell it
	caps.widescreenSetting = false;
	return caps;
}

bool WutEmulatorVideo::getCanvasRect(float* x, float* y, float* w, float* h)
{
	if (frameWidth <= 0 || frameHeight <= 0)
		return false;

	if (placementDirty)
		recalculatePlacement();

	if (canvasW <= 0.0f || canvasH <= 0.0f)
		return false;

	if (x) *x = canvasX;
	if (y) *y = canvasY;
	if (w) *w = canvasW;
	if (h) *h = canvasH;
	return true;
}

/****************************************************************************
 * recalculatePlacement
 *
 * Places the frame inside each target's own physical pixels with the user's
 * settings (fit, aspect, zoom, shift). Every target's buffer is
 * square-pixel, so a target's aspect ratio is simply width/height and no
 * 16:9 setting is needed: a 16:9 TV and the 4:3-ish GamePad each get a
 * correctly shaped picture.
 ***************************************************************************/
void WutEmulatorVideo::recalculatePlacement()
{
	if (frameWidth <= 0 || frameHeight <= 0)
		return;

	for (int i = 0; i < OUTPUT_TARGET_COUNT; i++)
	{
		const OutputTarget target = static_cast<OutputTarget>(i);

		VideoLayoutInput in;
		in.frameWidth = frameWidth;
		in.frameHeight = frameHeight;
		in.pixelAspectX = pixelAspectX;
		in.pixelAspectY = pixelAspectY;
		in.targetWidth = (float)videoDriver->getTargetWidth(target);
		in.targetHeight = (float)videoDriver->getTargetHeight(target);

		const VideoRect r = ComputeVideoLayout(settings, in);
		placement[i].x = r.x;
		placement[i].y = r.y;
		placement[i].w = r.w;
		placement[i].h = r.h;
	}

	const TargetPlacement& tv = placement[static_cast<int>(OutputTarget::TV)];
	const float toCanvasX = (float)videoDriver->getScreenWidth()  / (float)videoDriver->getTargetWidth(OutputTarget::TV);
	const float toCanvasY = (float)videoDriver->getScreenHeight() / (float)videoDriver->getTargetHeight(OutputTarget::TV);

	canvasX = tv.x * toCanvasX;
	canvasY = tv.y * toCanvasY;
	canvasW = tv.w * toCanvasX;
	canvasH = tv.h * toCanvasY;

	placementDirty = false;
}

/****************************************************************************
 * mapPointerToUnit
 *
 * The pointer is reported in UI-canvas coordinates, which span the whole
 * screen on every output, so they are a fraction of the target the pointer
 * is on. That is mapped through that target's own placement.
 ***************************************************************************/
bool WutEmulatorVideo::mapPointerToUnit(float canvasXPos, float canvasYPos, bool onGamePad, float* u, float* v)
{
	if (!u || !v)
		return false;

	if (placementDirty)
		recalculatePlacement();

	const OutputTarget target = onGamePad ? OutputTarget::DRC : OutputTarget::TV;
	const TargetPlacement& p = placement[static_cast<int>(target)];
	if (p.w <= 0.0f || p.h <= 0.0f) // no frame yet
		return false;

	const float px = (canvasXPos / (float)videoDriver->getScreenWidth())  * (float)videoDriver->getTargetWidth(target);
	const float py = (canvasYPos / (float)videoDriver->getScreenHeight()) * (float)videoDriver->getTargetHeight(target);

	const float fx = (px - p.x) / p.w;
	const float fy = (py - p.y) / p.h;
	*u = fx < 0.0f ? 0.0f : (fx > 1.0f ? 1.0f : fx);
	*v = fy < 0.0f ? 0.0f : (fy > 1.0f ? 1.0f : fy);
	return true;
}

/****************************************************************************
 * rebuildTexture / destroyTexture
 *
 * The texture is recreated only when the frame's width/height changes (see
 * presentFrame), not every frame. Callers must have waited for the GPU to
 * retire any frame that sampled the old one (presentFrame() does, through
 * prepareFrame()).
 ***************************************************************************/
void WutEmulatorVideo::destroyTexture()
{
	if (!texture)
		return;

	if (texture->surface.image)
		MEMFreeToDefaultHeap(texture->surface.image);

	delete texture;
	texture = nullptr;
}

void WutEmulatorVideo::rebuildTexture(int width, int height)
{
	destroyTexture();

	if (width <= 0 || height <= 0)
		return;

	texture = new GX2Texture();
	GX2InitTexture(texture, width, height, 1, 0, GX2_SURFACE_FORMAT_UNORM_R5_G6_B5, GX2_SURFACE_DIM_TEXTURE_2D, GX2_TILE_MODE_LINEAR_ALIGNED);

	GX2CalcSurfaceSizeAndAlignment(&texture->surface);
	texture->compMap = GX2_COMP_MAP(GX2_SQ_SEL_B, GX2_SQ_SEL_G, GX2_SQ_SEL_R, GX2_SQ_SEL_1);
	GX2InitTextureRegs(texture);

	texture->surface.image = MEMAllocFromDefaultHeapEx(texture->surface.imageSize, texture->surface.alignment);
	if (!texture->surface.image)
	{
		delete texture;
		texture = nullptr;
	}
}

/****************************************************************************
 * uploadFrame
 *
 * Copies the RGB565 frame (R in the top 5 bits of each host-endian
 * uint16_t) into the RGB565 texture, a row at a time, byte-swapping each
 * texel for the GPU. `pitch` is bytes between source rows.
 ***************************************************************************/
void WutEmulatorVideo::uploadFrame(const uint16_t* pixels, int width, int height, int pitch, const uint8_t* changedLines)
{
	if (!texture || !texture->surface.image)
		return;

	uint8_t* dst = static_cast<uint8_t*>(texture->surface.image);
	const uint32_t dstStride = texture->surface.pitch * 2; // bytes/row, RGB565

	int first = height, last = 0;

	static const uint32_t DMA_MIN_BYTES = 5120;
	const uint32_t rowBytes = (uint32_t)width * 2;
	DMAETimeStamp lastCopy = 0;
	static std::vector<uint8_t> dmaRow;
	dmaRow.assign(height, 0);
	for (int y = 0; y < height;)
	{
		if (changedLines && !changedLines[y]) { dmaRow[y++] = 0; continue; }
		int end = y + 1;
		while (end < height && (!changedLines || changedLines[end]))
			end++;
		const bool dma = (uint32_t)(end - y) * rowBytes >= DMA_MIN_BYTES;
		for (int r = y; r < end; r++)
			dmaRow[r] = dma;
		if (dma)
		{
			if ((uint32_t)pitch == dstStride)
			{
				const uint8_t* src = reinterpret_cast<const uint8_t*>(pixels) + (size_t)y * pitch;
				const uint32_t bytes = (uint32_t)(end - y) * dstStride;
				DCFlushRange((void*)src, bytes);
				lastCopy = DMAECopyMem(dst + (size_t)y * dstStride, src, bytes / 4, DMAE_SWAP_16);
			}
			else
			{
				for (int r = y; r < end; r++)
				{
					const uint8_t* src = reinterpret_cast<const uint8_t*>(pixels) + (size_t)r * pitch;
					DCFlushRange((void*)src, (rowBytes + 3) & ~3u);
					lastCopy = DMAECopyMem(dst + (size_t)r * dstStride, src, (rowBytes + 3) / 4, DMAE_SWAP_16);
				}
			}
		}
		y = end;
	}

	for (int y = 0; y < height; y++)
	{
		if (changedLines && !changedLines[y])
			continue;
		if (dmaRow[y])
		{
			if (y < first)
				first = y;
			last = y + 1;
			continue;
		}
		if (y < first)
			first = y;
		last = y + 1;

		const uint16_t* srcRow = reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(pixels) + (size_t)y * pitch);
		uint16_t* out = reinterpret_cast<uint16_t*>(dst + (size_t)y * dstStride);

		const uint32_t* src32 = reinterpret_cast<const uint32_t*>(srcRow);
		uint32_t* out32 = reinterpret_cast<uint32_t*>(out);
		for (int x = 0; x < width / 2; x++)
		{
			const uint32_t v = src32[x];
			out32[x] = ((v >> 8) & 0x00FF00FFu) | ((v & 0x00FF00FFu) << 8);
		}
		if (width & 1)
			out[width - 1] = __builtin_bswap16(srcRow[width - 1]);
	}

	if (lastCopy)
		while (!DMAEWaitDone(lastCopy)) {}
	if (last > first)
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE, dst + (size_t)first * dstStride, (uint32_t)(last - first) * dstStride);
}

/****************************************************************************
 * drawQuad
 *
 * Draws the frame into the TV target, then the GamePad target, sized and
 * positioned per target by placement[].
 ***************************************************************************/
void WutEmulatorVideo::drawQuad()
{
	videoDriver->flushDrawQueue();

	if (!texture || !videoDriver->isForeground())
		return;

	if (samplerDirty)
	{
		// Sharp samples linearly too: the output filter does the sharpening
		GX2InitSampler(&sampler, GX2_TEX_CLAMP_MODE_CLAMP,
			settings.filter == VideoFilter::Nearest ? GX2_TEX_XY_FILTER_MODE_POINT : GX2_TEX_XY_FILTER_MODE_LINEAR);
		samplerDirty = false;
	}

	const float colorIntensity[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	Texture2DShader* shader = Texture2DShader::instance();

	auto placementNdc = [&](OutputTarget target, float offset[3], float scale[3]) {
		const TargetPlacement& p = placement[static_cast<int>(target)];
		PixelRectToNdc(p.x, p.y, p.w, p.h, videoDriver->getTargetWidth(target), videoDriver->getTargetHeight(target), offset, scale);
	};

	auto drawPass = [&](OutputTarget target) {
		float offset[3];
		float scale[3];
		placementNdc(target, offset, scale);

		shader->setShaders();
		shader->setAttributeBuffer();
		shader->setAngle(0.0f);
		shader->setOffset(offset);
		shader->setScale(scale);
		shader->setColorIntensity(colorIntensity);
		shader->clearBlur();
		shader->setTextureAndSampler(texture, &sampler);
		shader->draw(GX2_PRIMITIVE_MODE_QUADS, 4);
	};

	const bool sharp = settings.filter == VideoFilter::Sharp;
	const float scanlines = settings.scanlines;

	// Sharp bilinear and/or scanlines go through the output filter; if it is
	// unavailable (shader failed to set up) the plain textured quad is drawn
	auto drawGame = [&](OutputTarget target) {
		if (sharp || scanlines > 0.0f)
		{
			const TargetPlacement& p = placement[static_cast<int>(target)];

			WutOutputFilter::Params pp;
			pp.texture = texture;
			placementNdc(target, pp.offset, pp.scale);
			pp.outWidth = p.w;
			pp.outHeight = p.h;
			pp.linear = settings.filter != VideoFilter::Nearest;
			pp.sharp = sharp;
			pp.scanlineStrength = scanlines;
			// the emulated lines the quad covers, so the gaps follow the picture's own lines
			pp.sourceLines = (float)frameHeight;
			if (WutOutputFilter::instance()->draw(pp))
				return;
		}
		drawPass(target);
	};

	WHBGfxBeginRenderTV();
	drawGame(OutputTarget::TV);
	if (overlayFn)
	{
		drawOverlay();
	}
	else
	{
		WHBGfxBeginRenderDRC();
		drawGame(OutputTarget::DRC);
	}
}

void WutEmulatorVideo::drawOverlay()
{
	// The GamePad shows the overlay instead of the game. Its draws are
	// replayed into the GamePad only; the TV keeps the game.
	WHBGfxBeginRenderDRC();
	videoDriver->setUiTargets(1u << (unsigned)OutputTarget::DRC);
	overlayFn(overlayData);
	videoDriver->flushDrawQueue();
	videoDriver->setUiTargets(WutVideoDriver::kAllTargets);
}

bool WutEmulatorVideo::setGamePadOverlay(void (*fn)(void* userdata), void* userdata)
{
	overlayFn = fn;
	overlayData = fn ? userdata : nullptr;
	return true;
}

void WutEmulatorVideo::refreshGamePadOverlay()
{
	if (!overlayFn)
		return;

	// Nothing can be drawn without the foreground; and when the last frame has
	// not finished, this one is skipped rather than waited for, so a caller on
	// the emulation thread (which can ask every scan) never blocks it
	if (!videoDriver->isForeground() || videoDriver->isPresentPending())
		return;

	// Only the GamePad is cleared and redrawn. The TV's colour buffer is not
	// touched, so presenting sends it the picture it already has: no game
	// frame is converted or drawn.
	videoDriver->prepareFrame(1u << (unsigned)OutputTarget::DRC);
	drawOverlay();
	videoDriver->presentBuffer();
}

/****************************************************************************
 * isReadyToPresent
 *
 * presentFrame() waits for the GPU to retire the previous frame, which
 * includes the swap, so it takes up to one refresh. The emulation thread also
 * mixes the audio, so a program that draws faster than the display would fall 
 * behind real time and starve the audio.
 * The caller skips the frame while this is false and presents again later.
 * Without the foreground there is nothing to wait for.
 ***************************************************************************/
bool WutEmulatorVideo::isReadyToPresent() const
{
	return !videoDriver->isForeground() || !videoDriver->isPresentPending();
}

/****************************************************************************
 * presentFrame
 *
 * prepareFrame() first: it waits for the GPU to retire the previous frame
 * (so the texture can be rewritten or replaced) and rebinds/clears both
 * targets.
 ***************************************************************************/
void WutEmulatorVideo::presentFrame(const uint16_t* pixels, int width, int height, int pitch)
{
	presentChangedFrame(pixels, width, height, pitch, nullptr);
}

void WutEmulatorVideo::presentChangedFrame(const uint16_t* pixels, int width, int height, int pitch, const uint8_t* changedLines)
{
	if (!pixels || width <= 0 || height <= 0)
		return;

	drawnFrameShown = false;
	videoDriver->prepareFrame();

	if (!videoDriver->isForeground())
		return;

	if (!texture || width != frameWidth || height != frameHeight)
	{
		rebuildTexture(width, height);
		frameWidth = texture ? width : 0;
		frameHeight = texture ? height : 0;
		placementDirty = true;
		changedLines = nullptr;
	}

	if (texture)
	{
		if (placementDirty)
			recalculatePlacement();

		uploadFrame(pixels, width, height, pitch, changedLines);
		drawQuad();
	}

	videoDriver->presentBuffer();
}

bool WutEmulatorVideo::presentDrawnFrame(int width, int height, WutFrameDrawFn fn, void* userdata)
{
	drawnFrameShown = false;

	if (!fn || width <= 0 || height <= 0 || !videoDriver->isForeground() || videoDriver->isPresentPending())
		return false;

	videoDriver->prepareFrame();
	destroyTexture();

	frameWidth = width;
	frameHeight = height;
	pixelAspectX = 1.0f;
	pixelAspectY = (width * 3.0f) / (height * 4.0f);
	recalculatePlacement();

	auto drawTarget = [&](OutputTarget target, GX2ColorBuffer* buffer) {
		const TargetPlacement& p = placement[static_cast<int>(target)];
		VideoRect rect;
		rect.x = p.x;
		rect.y = p.y;
		rect.w = p.w;
		rect.h = p.h;
		fn(buffer, rect, userdata);
	};

	drawTarget(OutputTarget::TV, WHBGfxGetTVColourBuffer());
	if (overlayFn)
		drawOverlay();
	else
		drawTarget(OutputTarget::DRC, WHBGfxGetDRCColourBuffer());

	videoDriver->presentBuffer();
	drawnFrameShown = true;
	return true;
}

/****************************************************************************
 * snapshotFrame / getSnapshotInfo / readFrameRowRGB24
 ***************************************************************************/
void WutEmulatorVideo::snapshotFrame()
{
	free(screenshotSnapshot);
	screenshotSnapshot = nullptr;

	if (!texture || !texture->surface.image || frameWidth <= 0 || frameHeight <= 0)
		return;

	screenshotSnapshot = (uint8_t*)malloc(texture->surface.imageSize);
	if (!screenshotSnapshot)
		return;

	memcpy(screenshotSnapshot, texture->surface.image, texture->surface.imageSize);
	snapWidth  = frameWidth;
	snapHeight = frameHeight;
	snapPitch  = texture->surface.pitch;

	if (placementDirty)
		recalculatePlacement();
	snapX = canvasX; snapY = canvasY; snapW = canvasW; snapH = canvasH;
}

bool WutEmulatorVideo::getSnapshotInfo(FrameSnapshotInfo* info) const
{
	if (!screenshotSnapshot || !info || snapW <= 0.0f || snapH <= 0.0f)
		return false;

	info->width  = snapWidth;
	info->height = snapHeight;
	info->x = snapX; info->y = snapY; info->w = snapW; info->h = snapH;
	return true;
}

bool WutEmulatorVideo::readFrameRowRGB24(int y, uint8_t* dst)
{
	if (!screenshotSnapshot || !dst || y < 0 || y >= snapHeight)
		return false;

	const uint32_t srcStride = snapPitch * 2; // bytes/row, RGB565
	const uint16_t* srcRow = reinterpret_cast<const uint16_t*>(screenshotSnapshot + (size_t)y * srcStride);

	for (int x = 0; x < snapWidth; x++)
	{
		const uint16_t px = __builtin_bswap16(srcRow[x]);
		dst[x * 3 + 0] = tables.r5[px >> 11];
		dst[x * 3 + 1] = tables.g6[(px >> 5) & 0x3F];
		dst[x * 3 + 2] = tables.r5[px & 0x1F];
	}
	return true;
}

void WutEmulatorVideo::releaseSnapshot()
{
	free(screenshotSnapshot);
	screenshotSnapshot = nullptr;
}
