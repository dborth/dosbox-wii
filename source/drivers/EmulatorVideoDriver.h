/****************************************************************************
 * libgui
 *
 * Daryl Borth 2009-2026
 * EmulatorVideoDriver.h
 ***************************************************************************/
#pragma once

#include <stdint.h>
#include "VideoDriver.h"
#include "EmulatorVideoSettings.h"

//! Describes the frame captured by EmulatorVideoDriver::snapshotFrame()
struct FrameSnapshotInfo
{
	int width;     //!< snapshot width in pixels of the frame
	int height;    //!< snapshot height in pixels of the frame
	//! Where the frame was on the UI canvas (the 640x480 design space of the
	//! menu) when it was captured: aspect, scale and position already applied,
	//! so a background built from it lines up with what the player was looking at.
	//! The canvas is the menu's: where the emulator's video mode shows a different
	//! part of the screen than the menu's (Wii output modes), the rect has been
	//! moved to cover the same part, and can run past the canvas edge.
	float x, y, w, h;
};

class EmulatorVideoDriver
{
	public:
		virtual ~EmulatorVideoDriver() = default;

		virtual void init(VideoDriver* videoDriver) = 0;
		//! Takes the display for the emulator. Also used to take it back from the menu.
		virtual void resetVideo() = 0;

		//! The emulator gives up the display (eg. for the menu). Waits until the
		//! last frame handed to presentFrame() has actually been displayed, so
		//! nothing of it is still in flight when something else starts drawing.
		//! Safe at any time, including before the first frame. Pairs with
		//! resetVideo().
		virtual void stopVideo() {}

		//! Largest frame width or height, in pixels, that presentFrame() accepts.
		virtual int getMaxFrameDimension() const { return 1024; }

		//! Draws and presents one emulator frame.
		//! \param pixels   RGB565 (big-endian, native) row-major frame, 32-byte aligned
		//! \param width    frame width in pixels
		//! \param height   frame height in pixels
		//! \param pitch    bytes between the start of consecutive rows
		virtual void presentFrame(const uint16_t* pixels, int width, int height, int pitch) = 0;

		virtual void presentChangedFrame(const uint16_t* pixels, int width, int height, int pitch, const uint8_t* changedLines)
		{
			(void)changedLines;
			presentFrame(pixels, width, height, pitch);
		}

		//! False while presentFrame() would have to wait for the display (the last
		//! frame has not been shown yet). A caller that must not stall, such as the
		//! emulation thread, which also mixes the audio, checks this, skips the
		//! present and tries again later. Drivers whose presentFrame() never waits
		//! keep the default.
		virtual bool isReadyToPresent() const { return true; }

		//! Pixel aspect of the frame (DOSBox's GFX_SetSize scalex/scaley), used
		//! to size the quad on screen. 1.0/1.0 is square pixels.
		virtual void setPixelAspect(float scaleX, float scaleY) { (void)scaleX; (void)scaleY; }

		//! The user's display options (fit, aspect, filter, scanlines, zoom, shift,
		//! 16:9). Safe to call at any time, from the menu too: the driver only
		//! records them and applies them on the next presentFrame(). Values are
		//! clamped. Everything not in here (pixel aspect, frame size) is
		//! emulator state, not a user option.
		void setSettings(const EmulatorVideoSettings& newSettings)
		{
			EmulatorVideoSettings next = newSettings;
			next.clamp();
			if (next == settings)
				return;
			settings = next;
			settingsChanged();
		}
		const EmulatorVideoSettings& getSettings() const { return settings; }

		//! What this driver can do, for hiding or disabling menu rows
		virtual EmulatorVideoCapabilities getCapabilities() const { return EmulatorVideoCapabilities(); }

		//! The output mode emulation will be in when it resumes, for the
		//! Video and Status pages. Where the mode cannot be chosen, all defaults.
		virtual VideoOutputInfo getOutputInfo() const { return VideoOutputInfo(); }

		//! Where the picture is (or, before the next frame, will be) on the UI
		//! canvas with the current settings and frame size, for previewing a
		//! change over the menu background without presenting a frame. Same
		//! coordinate space as FrameSnapshotInfo::x/y/w/h. False until a frame size
		//! is known.
		virtual bool getCanvasRect(float* x, float* y, float* w, float* h) { (void)x; (void)y; (void)w; (void)h; return false; }

		//! Convenience for callers that only know the old on/off option. Off is
		//! Nearest; on is Bilinear unless a smoothing filter (Sharp) is already
		//! chosen, which it leaves alone.
		void setSmoothing(bool smooth)
		{
			EmulatorVideoSettings next = settings;
			if (!smooth)
				next.filter = VideoFilter::Nearest;
			else if (next.filter == VideoFilter::Nearest)
				next.filter = VideoFilter::Bilinear;
			setSettings(next);
		}

		//! Captures the last presented frame for the menu's background: its size
		//! and where it was on the canvas. A driver that can read its frame again
		//! later does not copy it (no presentFrame() runs while the menu is up);
		//! the snapshot is valid until releaseSnapshot(), or the next
		//! presentFrame(), whichever comes first.
		virtual void snapshotFrame() = 0;

		//! Describes the frame the last snapshotFrame() captured. Returns false
		//! if there isn't one (nothing was presented yet, or it was released).
		virtual bool getSnapshotInfo(FrameSnapshotInfo* info) const { (void)info; return false; }

		//! Writes row `y` of the snapshot as packed RGB24 to dst
		//! (FrameSnapshotInfo::width * 3 bytes). A row at a time, so the caller
		//! never needs the whole frame converted at once. Does not consume the
		//! snapshot. Returns false, leaving dst untouched, if there is no
		//! snapshot or y is out of range.
		virtual bool readFrameRowRGB24(int y, uint8_t* dst) = 0;

		//! Drops the snapshot. Call when the background is built.
		virtual void releaseSnapshot() {}

		//! Sets the initial console dimensions, before the first presentFrame() call
		virtual void renderInit(int width, int height) { (void)width; (void)height; }

		//! Maps a UI-canvas pointer position (IR pointer / touch, in the same canvas
		//! coordinates as InputPadData::cursor_x/y) to a normalized position (0..1 on
		//! each axis, clamped) within the game picture, following its actual on-screen
		//! placement (aspect, zoom, fixed scale, shift). Returns false until the
		//! placement is known.
		//! onGamePad selects the output the pointer is on (touch is GamePad-only), since
		//! the game can be placed differently on the TV and the GamePad.
		virtual bool mapPointerToUnit(float canvasX, float canvasY, bool onGamePad, float* u, float* v)
		{
			(void)canvasX; (void)canvasY; (void)onGamePad; (void)u; (void)v;
			return false;
		}

		//! Draws an overlay on the GamePad in place of the game picture (the TV is
		//! untouched). fn(userdata) does ordinary GUI draw calls, in the UI canvas
		//! coordinates the GUI draws in. The driver calls it for each frame it
		//! presents and for each refreshGamePadOverlay(), after the GamePad has
		//! been cleared. Pass nullptr to remove it; the game comes back on the
		//! GamePad with the next presented frame.
		//! Returns false (and does nothing) if the platform has no second screen.
		virtual bool setGamePadOverlay(void (*fn)(void* userdata), void* userdata)
		{
			(void)fn; (void)userdata;
			return false;
		}

		//! Draws the overlay and shows it now, without presenting the game frame
		//! again (the TV keeps its picture). Never waits: if the last frame has
		//! not finished it does nothing, so it can be called as often as wanted
		//! and the overlay is refreshed about once per frame. Does nothing if
		//! there is no overlay.
		virtual void refreshGamePadOverlay() {}

	protected:
		//! Called when setSettings() changed something. Mark state dirty; do not
		//! touch the GPU here, the menu may own it.
		virtual void settingsChanged() {}

		EmulatorVideoSettings settings;
};
