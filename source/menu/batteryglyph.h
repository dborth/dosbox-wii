/****************************************************************************
 * DOSBox Wii
 *
 * Daryl Borth 2026
 *
 * batteryglyph.h
 *
 * A controller's battery icon.
 ***************************************************************************/
#pragma once

#include <cmath>
#include "libgui/Gui.h"

//!A battery: a 1px casing and nub with up to four bars, drawn as one element so every edge can be put on a
//!whole pixel. A design unit is rarely a whole number of pixels (0.75 wide on a 16:9 Wii, 1.5 at 720p),
//!so parts laid out in units would smear, or come out with uneven gaps. Each part is given a whole size for
//!the output it is drawn on, and the Wii U draws it separately for the TV and the GamePad.
class BatteryGlyph : public GuiElement
{
	public:
		static const int BODY_W = 23, BODY_H = 9;
		static const int NUB_W = 2;

		BatteryGlyph() : bars(0), tint{255, 255, 255, 255}
		{
			width = BODY_W + NUB_W;
			height = BODY_H;
		}

		//!\param lit Number of bars to show, 0 to 4
		void set(int lit, PixelColor color)
		{
			bars = lit;
			tint = color;
		}

		void draw() override
		{
			if(!isVisible())
				return;

			VideoDriver * video = platform->getVideo();
			for(int i = 0; i < video->getOutputCount(); i++)
			{
				video->setDrawOutput(i);
				drawOn(video->getOutputView(i));
			}
			video->setDrawOutput(VideoDriver::ALL_OUTPUTS);

			updateEffects();
		}

	private:
		//!Draws the battery in one output's pixels
		void drawOn(const ViewTransform& view)
		{
			// the casing is as thick as the gaps: between casing and bars, and between bars
			const int border = atLeastOne(view.scaleX);
			const int borderY = atLeastOne(view.scaleY);
			// the bars take what is left, to keep the whole as near its design size as whole pixels allow
			const int segW = atLeastOne((BODY_W * view.scaleX - 7 * border) / 4);
			const int segH = atLeastOne(BODY_H * view.scaleY - 4 * borderY);
			const int nubW = atLeastOne(NUB_W * view.scaleX);
			const int bodyW = 7 * border + 4 * segW;
			const int bodyH = 4 * borderY + segH;
			int nubH = atLeastOne(3 * view.scaleY);
			if((bodyH - nubH) % 2)
				nubH++; // same parity as the casing, so it centers

			const int left = (int)floorf(view.x + (getLeft() + width * 0.5f) * view.scaleX - (bodyW + nubW) * 0.5f + 0.5f);
			const int top = (int)floorf(view.y + (getTop() + height * 0.5f) * view.scaleY - bodyH * 0.5f + 0.5f);

			PixelColor c = tint;
			c.a = (uint8_t)(c.a * getAlpha() / 255);

			rect(view, left, top, bodyW, borderY, c);
			rect(view, left, top + bodyH - borderY, bodyW, borderY, c);
			rect(view, left, top + borderY, border, bodyH - 2 * borderY, c);
			rect(view, left + bodyW - border, top + borderY, border, bodyH - 2 * borderY, c);
			rect(view, left + bodyW, top + (bodyH - nubH) / 2, nubW, nubH, c);
			for(int i = 0; i < bars; i++)
				rect(view, left + 2 * border + i * (segW + border), top + 2 * borderY, segW, segH, c);
		}

		static int atLeastOne(float pixels)
		{
			const int p = (int)(pixels + 0.5f);
			return p < 1 ? 1 : p;
		}

		//!Draws a rectangle given in framebuffer pixels
		static void rect(const ViewTransform& view, int x, int y, int w, int h, PixelColor c)
		{
			const float x0 = (x - view.x) / view.scaleX, x1 = (x + w - view.x) / view.scaleX;
			const float y0 = (y - view.y) / view.scaleY, y1 = (y + h - view.y) / view.scaleY;
			const MeshVertex v[6] = {
				{x0, y0, c}, {x1, y0, c}, {x1, y1, c},
				{x0, y0, c}, {x1, y1, c}, {x0, y1, c}
			};
			platform->getVideo()->getImageRenderer()->drawMesh(v, 6);
		}

		int bars;
		PixelColor tint;
};
