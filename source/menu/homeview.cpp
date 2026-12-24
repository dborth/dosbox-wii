/****************************************************************************
 * DOSBox Wii Home Menu
 * Daryl Borth 2026
 * homeview.cpp
 ***************************************************************************/
#include "homeview.h"
#include "controlsui.h"
#include "controlsmodel.h"
#include "menu.h"
#include "menustyle.h"
#include "menuart.h"
#include "menuicon.h"
#include "filelist.h"

namespace {

// Widths are for 4:3; a wider screen adds to them (see LeftExtra / RightExtra)
// The tiles under the controllers: three across, as short as they can be, to leave the controllers their room
const int TILE_H = 52;
const int TILE_GAP = 9;
const int COLUMN_GAP = 12;
// The Game card across the top of the body, and the room it leaves the cards under it
const int GAME_CARD_H = 56;
const int GAME_TILE = 40;
const int GAME_TEXT_W = 262;
const int QUICK_W = 256;
const int BODY_GAP = 8;
const int QUICK_ROW_H = 50;
// The controllers card: its inner width, a player's slot, and the row of shared devices under the players
const int CONTROLLERS_INNER_W = 244;
const int PLAYER_SLOT_W = 58;
const int PLAYER_SLOT_H = 80;
const int PLAYER_SLOT_PAD = 8;	// air between a slot's highlight and the icon and label inside it
const int DEVICE_ROW_H = 28;
const int STEPPER_PLUS_NUDGE = 2;	// the + of a stepper rides high in its circle: capitals and signs sit above the middle of the font's line
const int FOOTER_TEXT_NUDGE = 1;	// likewise the footer buttons' words
const int FOOTER_ICON_NUDGE = 1;	// and their icons ride a little higher, to stay level with the words
const int DEVICE_ROW_H_CHARGE = 32;	// the row when a GamePad is there: its battery goes under it, as a player's does

const PixelColor Dark() { return MenuPaletteCurrent().text; }
const PixelColor Light() { return MenuChromeText(); }

// The width a wider screen adds, shared by the two columns of the body
int LeftExtra() { return MenuExtraW() / 2; }
int RightExtra() { return MenuExtraW() - LeftExtra(); }
int RightW() { return 264 + RightExtra(); }

} // namespace

// ---- building blocks

// A pill for the bars: the bar buttons' look, an icon and a word. The icon and the word go white when it is highlighted
// (the face goes dark), as GuiTextButton does for its label.
GuiCard& HomeView::pill(const char * text, int icon, int w, int h, int font, UiCallback onClick, UiCallback onFocus, std::function<void(UiText&)> textFn, bool marked, int textNudge, int iconNudge)
{
	GuiCard& c = ui.card().size(w, h).style(MenuBarButtonStyle(marked)).corners(GuiCorners(h / 2.0f)).pad(0, 0).onClick(onClick).onFocus(onFocus);
	const int iconSize = font + 2;
	GuiLayout& row = ui.row().gap(6).align(LAYOUT_ALIGN::CENTRE).justifyContent(LAYOUT_JUSTIFY::CENTRE).size(w, h);
	MenuIcon * ic = nullptr;
	if(icon != MENU_ICON_NONE)
	{
		ic = &ui.make<MenuIcon>(icon, iconSize, Dark());
		if(iconNudge)
		{
			// the row centers what it holds, so an icon that rides higher sits at the top of a box taller than itself
			row.add(ui.column().size(iconSize, iconSize + 2 * iconNudge).add(*ic));
		}
		else
			row.add(*ic);
	}
	GuiLabel& label = ui.label(text).fontSize(font).textColor(Dark()).nudgeY(textNudge);
	if(textFn)
		label.bind(textFn);
	row.add(label);
	c.add(row, GuiItem().at(LAYOUT_ALIGN::CENTRE, LAYOUT_ALIGN::CENTRE));
	int last = -1;
	ui.bind([&c, &label, ic, last]() mutable {
		const int lit = c.isSelected() ? 1 : 0;
		if(lit == last)
			return;
		last = lit;
		const PixelColor col = lit ? Light() : Dark();
		label.textColor(col);
		if(ic)
			ic->setColor(col);
	});
	return c;
}

// A narrow tile: an icon with the title under it
GuiCard& HomeView::tile(const char * title, int icon, Action action, const char * hintText)
{
	const std::string h = hintText;
	const int tileW = (RightW() - 2 * TILE_GAP) / 3;
	GuiCard& c = ui.card().size(tileW, TILE_H).style(MenuTileStyle()).corners(GuiCorners(12.0f)).pad(4, 4)
		.onClick([this, action]{ pending = action; actionPlayer = -1; })
		.onFocus([this, h]{ hint = h; });
	GuiLayout& col = ui.column().gap(2).align(LAYOUT_ALIGN::CENTRE).size(tileW - 8, TILE_H - 8);
	col.add(ui.make<MenuIcon>(icon, 24, Dark()));
	col.add(ui.label(title).fontSize(14));
	c.add(col, GuiItem().at(LAYOUT_ALIGN::CENTRE, LAYOUT_ALIGN::CENTRE));
	return c;
}

// - value +
GuiLayout& HomeView::stepper(std::function<void(UiText&)> value, std::function<void(bool)> step, const char * hintText)
{
	const std::string h = hintText;
	GuiTextButton& less = ui.button("-").size(30, 30).fontSize(22).style(MenuStepperStyle())
		.onClick([step]{ step(false); }).onFocus([this, h]{ hint = h; });
	GuiTextButton& more = ui.button("+").size(30, 30).fontSize(22).textNudge(STEPPER_PLUS_NUDGE).style(MenuStepperStyle())
		.onClick([step]{ step(true); }).onFocus([this, h]{ hint = h; });
	// the label does not reserve more room when its text grows, so it sits in a box of its own
	GuiLayout& valueBox = ui.row().size(50 + LeftExtra() / 6, 30).align(LAYOUT_ALIGN::CENTRE).justifyContent(LAYOUT_JUSTIFY::CENTRE)
		.add(ui.label().fontSize(UI_FONT_HEADING).bind(value));
	return ui.row().gap(2).align(LAYOUT_ALIGN::CENTRE).add(less).add(valueBox).add(more);
}

// Two choices side by side; the one in use is outlined
GuiLayout& HomeView::choice(const char * firstText, const char * secondText, std::function<bool()> firstOn, std::function<void(bool)> set, const char * hintText, int firstW, int secondW)
{
	const std::string h = hintText;
	GuiTextButton& a = ui.button(firstText).size(firstW, 28).fontSize(13).style(MenuBarButtonStyle(true))
		.onClick([set]{ set(true); }).onFocus([this, h]{ hint = h; });
	GuiTextButton& b = ui.button(secondText).size(secondW, 28).fontSize(13).style(MenuBarButtonStyle(false))
		.onClick([set]{ set(false); }).onFocus([this, h]{ hint = h; });
	int last = -1;
	ui.bind([&a, &b, firstOn, last]() mutable {
		const int on = firstOn() ? 1 : 0;
		if(on == last)
			return;
		last = on;
		a.style(MenuBarButtonStyle(on == 1));
		b.style(MenuBarButtonStyle(on == 0));
	});
	return ui.row().gap(4).align(LAYOUT_ALIGN::CENTRE).add(a).add(b);
}

// One line of the quick settings: icon, what it is and a note, the control at the right
void HomeView::quickRow(GuiLayout& column, int icon, const char * labelText, std::function<void(UiText&)> note, GuiLayout& control)
{
	GuiLayout& text = ui.column().gap(4).align(LAYOUT_ALIGN::START);
	text.add(ui.label(labelText).fontSize(UI_FONT_HEADING - 4));
	text.add(ui.label().fontSize(12).muted().bind(note));
	column.add(ui.row().size(QUICK_W + LeftExtra(), QUICK_ROW_H).gap(8).align(LAYOUT_ALIGN::CENTRE)
		.add(ui.make<MenuIcon>(icon, 24, Dark())).add(text).addSpace().add(control));
}

// A battery: a 1px casing, four bars inside it and the terminal, on whole pixels
struct BatteryShapes {
	GuiShape * body = nullptr;
	GuiShape * nub = nullptr;
	GuiShape * seg[4] = { nullptr, nullptr, nullptr, nullptr };
};

// How many of the four bars a charge in percent lights; -1 for no battery to show
static int BatterySegments(int percent)
{
	if(percent < 0)
		return -1;
	return percent * 4 / 100 > 4 ? 4 : percent * 4 / 100;
}

// The four players (device, battery), then under a rule the shared devices: the GamePad (Wii U), keyboard and mouse.
// A player's slot opens that player's setup; the devices are only shown.
GuiLayout& HomeView::playersStrip()
{
	const int innerW = CONTROLLERS_INNER_W + RightExtra();
	const int slotW = PLAYER_SLOT_W + RightExtra() / 8;
	struct Slot {
		GuiImage * icon = nullptr; GuiShape * ring = nullptr; BatteryShapes battery;
		GuiLabel * label = nullptr; GuiCard * card = nullptr; int key = -1;
	};
	const PadType kinds[] = { PadType::WIIMOTE, PadType::WIIMOTE_NUNCHUK, PadType::CLASSIC, PadType::WIIU_PRO, PadType::GAMECUBE, PadType::GAMEPAD };
	GuiImageData * images[7] = { nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
	for(size_t k = 0; k < sizeof(kinds) / sizeof(kinds[0]); k++)
		images[(int)kinds[k]] = &ui.own<GuiImageData>(Controls_PadIcon(kinds[k]));

	const MenuPalette& pal = MenuPaletteCurrent();
	auto makeBattery = [this](BatteryShapes& b) -> GuiLayout& {
		b.body = &ui.make<GuiShape>(23, 9);
		b.nub = &ui.make<GuiShape>(2, 3);
		GuiLayout& bars = ui.row().size(23, 9).pad(2, 2).gap(1);
		for(int k = 0; k < 4; k++)
		{
			b.seg[k] = &ui.make<GuiShape>(4, 5);
			bars.add(*b.seg[k]);
		}
		GuiLayout& battery = ui.overlay().size(25, 9);
		battery.add(*b.body, GuiItem().at(LAYOUT_ALIGN::START, LAYOUT_ALIGN::CENTRE));
		battery.add(bars, GuiItem().at(LAYOUT_ALIGN::START, LAYOUT_ALIGN::CENTRE));
		battery.add(*b.nub, GuiItem().at(LAYOUT_ALIGN::END, LAYOUT_ALIGN::CENTRE));
		return battery;
	};
	auto showBattery = [pal](BatteryShapes& b, int segs) {
		const bool shown = segs >= 0;
		const PixelColor tint = segs <= 1 ? pal.mark : pal.text;
		b.body->setVisible(shown);
		b.nub->setVisible(shown);
		if(shown)
		{
			b.body->setPaint(GuiPaint().stroke(1.0f, tint));
			b.nub->setPaint(GuiPaint().color(tint));
		}
		for(int k = 0; k < 4; k++)
		{
			b.seg[k]->setVisible(shown && k < segs);
			if(shown && k < segs)
				b.seg[k]->setPaint(GuiPaint().color(tint));
		}
	};

	// each player: the device, its battery and P1..P4, in a slot tall enough for the tallest device (the Wiimote's 40)
	GuiLayout& players = ui.row().size(innerW, PLAYER_SLOT_H).align(LAYOUT_ALIGN::CENTRE).justifyContent(LAYOUT_JUSTIFY::SPACE_BETWEEN);
	for(int i = 0; i < 4; i++)
	{
		Slot& s = ui.own<Slot>();
		const std::string h = "Set up this player's buttons";
		s.card = &ui.card().size(slotW, PLAYER_SLOT_H).style(MenuRowHighlightStyle()).corners(GuiCorners(8.0f)).pad(0, 0)
			.onClick([this, i]{ pending = Action::CONTROLLERS; actionPlayer = i; })
			.onFocus([this, h]{ hint = h; });

		s.icon = &ui.make<GuiImage>();
		s.ring = &ui.make<GuiShape>(10, 14);
		s.ring->setShape(SHAPE::ELLIPSE);
		s.ring->setPaint(GuiPaint().stroke(1.5f, pal.outlineStrong));
		GuiLayout& iconBox = ui.overlay().size(slotW, 40);
		iconBox.add(*s.icon, GuiItem().at(LAYOUT_ALIGN::CENTRE, LAYOUT_ALIGN::CENTRE));
		iconBox.add(*s.ring, GuiItem().at(LAYOUT_ALIGN::CENTRE, LAYOUT_ALIGN::CENTRE));

		GuiLayout& battery = makeBattery(s.battery);
		s.label = &ui.label(GuiFormat("P%d", i + 1).c_str()).fontSize(13);
		GuiLayout& col = ui.column().gap(3).align(LAYOUT_ALIGN::CENTRE).size(slotW, PLAYER_SLOT_H).pad(0, PLAYER_SLOT_PAD).add(iconBox).add(battery).add(*s.label);
		s.card->add(col, GuiItem().at(LAYOUT_ALIGN::CENTRE, LAYOUT_ALIGN::CENTRE));
		players.add(*s.card);
		playerCards[i] = s.card;

		ui.bind([&s, i, images, showBattery]{
			const PlayerInfo p = Controls().player(i);
			const bool present = p.connected;
			const int segs = present ? BatterySegments(p.battery) : -1;
			const int key = (present ? 1 + (int)p.type : 0) | ((segs + 1) << 4);
			if(key == s.key)
				return;
			s.key = key;
			s.icon->setVisible(present);
			s.ring->setVisible(!present);
			if(present)
				s.icon->setImage(images[(int)p.type]);
			s.label->setAlpha(present ? 255 : 110);
			s.card->disabled(!present);
			showBattery(s.battery, segs);
		});
	}

	// the shared devices, dimmed until one is attached: the GamePad with its charge (only where there is one), the
	// keyboard and the mouse
	GuiShape& rule = ui.make<GuiShape>(innerW, 1);
	rule.setPaint(GuiPaint().color(pal.outline));
	const bool hasPad = Controls().devices().gamepadPresent;
	GuiLayout& devices = ui.row().size(innerW, hasPad ? DEVICE_ROW_H_CHARGE : DEVICE_ROW_H).gap(18).align(LAYOUT_ALIGN::CENTRE).justifyContent(LAYOUT_JUSTIFY::CENTRE);
	GuiImage * padImage = nullptr;
	BatteryShapes * padBattery = nullptr;
	if(hasPad)
	{
		GuiImageData& padData = ui.own<GuiImageData>(icon_gamepad_png);
		padImage = &ui.make<GuiImage>(&padData);
		padBattery = &ui.own<BatteryShapes>();
		GuiLayout& padCharge = makeBattery(*padBattery);
		devices.add(ui.column().gap(3).align(LAYOUT_ALIGN::CENTRE).add(*padImage).add(padCharge));
	}
	GuiImageData& kbdData = ui.own<GuiImageData>(icon_keyboard_png);
	GuiImageData& mouseData = ui.own<GuiImageData>(icon_mouse_png);
	GuiImage& kbd = ui.make<GuiImage>(&kbdData);
	GuiImage& mouse = ui.make<GuiImage>(&mouseData);
	if(hasPad)
	{
		// the keyboard and mouse stand level with the GamePad, over the room its battery takes
		devices.add(ui.column().align(LAYOUT_ALIGN::CENTRE).add(kbd).addGap(12));
		devices.add(ui.column().align(LAYOUT_ALIGN::CENTRE).add(mouse).addGap(12));
	}
	else
	{
		devices.add(kbd);
		devices.add(mouse);
	}
	int padKey = -2;
	ui.bind([&kbd, &mouse, padImage, padBattery, showBattery, padKey]() mutable {
		const DeviceStatus d = Controls().devices();
		kbd.setAlpha(d.keyboard ? 255 : 90);
		mouse.setAlpha(d.mouse ? 255 : 90);
		if(padImage)
			padImage->setAlpha(d.gamepadPresent ? 255 : 90);
		if(padBattery)
		{
			const int segs = d.gamepadPresent ? BatterySegments(d.gamepadBattery) : -1;
			if(segs != padKey)
			{
				padKey = segs;
				showBattery(*padBattery, segs);
			}
		}
	});

	return ui.column().size(innerW, 0).gap(5).align(LAYOUT_ALIGN::CENTRE).add(players).add(rule).add(devices);
}

// ---- the screen

HomeView::HomeView(HomeSettings& s, const char * version) :
	settings(s), pending(Action::NONE), actionPlayer(-1), resumeCard(nullptr), exitCard(nullptr), restartCard(nullptr), creditsCard(nullptr), gamesCard(nullptr), saveCard(nullptr),
	configureCard(nullptr), keyboardCard(nullptr), settingsCard(nullptr), statusCard(nullptr), playerCards(), hint("Pick something, or Resume to go back to the game")
{
	const int sw = platform->getVideo()->getScreenWidth();
	const int sh = platform->getVideo()->getScreenHeight();
	const int bodyH = sh - MENU_BAR_TOP_H - MENU_BAR_BOTTOM_H - 8;

	// header: the logo, then what is running, and Resume at the right
	GuiImageData& logoData = ui.own<GuiImageData>(logo_png);
	GuiImage& logo = ui.make<GuiImage>(&logoData);
	GuiLayout& versionBox = ui.column().size(34, 48).justifyContent(LAYOUT_JUSTIFY::END)
		.add(ui.label(version).fontSize(14).textColor(MenuChromeTextMuted()));
	GuiShape& rule = ui.make<GuiShape>(1, 38);
	rule.setPaint(GuiPaint().color(MenuRGBA(255, 255, 255, 80)));
	GuiLabel& program = ui.label().fontSize(UI_FONT_HEADING - 2).textColor(MenuChromeText())
		.bind([](UiText& t){ const std::string p = Controls().runningProgram(); t.set(p.empty() ? "DOS prompt" : p.c_str()); });
	program.setMaxWidth(150 + MenuExtraW());
	GuiLabel& headerGame = ui.label().fontSize(13).textColor(MenuChromeTextMuted())
		.bind([this](UiText& t){
			const std::string game = settings.gameName();
			if(game.empty())
				t.set("No game");
			else
				t.format("Game: %s", game.c_str());
		});
	headerGame.setMaxWidth(150 + MenuExtraW());
	GuiLayout& running = ui.column().gap(4).align(LAYOUT_ALIGN::START).add(program).add(headerGame);
	resumeCard = &pill("Resume", MENU_ICON_PLAY, 118, 40, 20, [this]{ pending = Action::RESUME; }, [this]{ hint = "Go back to the game"; });
	GuiLayout& header = ui.row().size(sw, MENU_BAR_TOP_H).pad(MENU_PAGE_MARGIN, 0).gap(10).align(LAYOUT_ALIGN::CENTRE)
		.add(logo).add(versionBox).add(rule).add(running).addSpace().add(*resumeCard);

	// body, left: quick settings, one card
	const int quickW = QUICK_W + LeftExtra();
	GuiLayout& quick = ui.column().size(quickW, 0).gap(0);
	HomeSettings * hs = &settings;
	quickRow(quick, MENU_ICON_GAUGE, "Speed", [hs](UiText& t){ t.set(hs->speedNote().c_str()); },
		stepper([hs](UiText& t){ t.set(hs->speed().c_str()); }, [hs](bool up){ hs->stepSpeed(up); }, "- slows DOS down, + speeds it up (CPU cycles)"));
	quick.add(MenuPopover_Divider(ui, quickW));
	quickRow(quick, MENU_ICON_FRAMES, "Frameskip", [](UiText& t){ t.set("Skips frames"); },
		stepper([hs](UiText& t){ t.set(hs->frameskip().c_str()); }, [hs](bool up){ hs->stepFrameskip(up); }, "More skipped frames runs heavy games faster, but choppier"));
	quick.add(MenuPopover_Divider(ui, quickW));
	// the two-way choices: a wide screen has room to fit each button to its word
	const bool roomy = MenuExtraW() >= 128;
	quickRow(quick, MENU_ICON_ASPECT, "Aspect", [](UiText& t){ t.set("Pixel shape"); },
		choice("Original", "Uncorrected", [hs]{ return hs->aspectOriginal(); }, [hs](bool o){ hs->setAspectOriginal(o); }, "Original is the shape the monitor gave it, 4:3 for most games. Uncorrected makes every pixel square, so 320x200 looks wider", roomy ? 76 : 62, roomy ? 96 : 78));
	quick.add(MenuPopover_Divider(ui, quickW));
	quickRow(quick, MENU_ICON_FILTER, "Filter", [](UiText& t){ t.set("Pixel edges"); },
		choice("Sharp", "Smooth", [hs]{ return hs->filterSharp(); }, [hs](bool sharp){ hs->setFilterSharp(sharp); }, "Sharp keeps pixel edges crisp. Smooth blends them", roomy ? 68 : 78, roomy ? 76 : 58));
	const int cardsH = bodyH - GAME_CARD_H - BODY_GAP;
	GuiCard& quickCard = ui.card().selectable(false).style(MenuPageCardStyle()).corners(GuiCorners(14.0f)).pad(10, 6).size(quickW + 20, cardsH);
	quickCard.add(quick, GuiItem().at(LAYOUT_ALIGN::CENTRE, LAYOUT_ALIGN::CENTRE));

	// body, right: controllers, then four tiles. The tiles are short, and the controllers take what they leave.
	configureCard = &pill("Configure", MENU_ICON_NONE, 76, 26, 13, [this]{ pending = Action::CONTROLLERS; actionPlayer = -1; }, [this]{ hint = "Set up the buttons of each controller"; });
	const int innerW = CONTROLLERS_INNER_W + RightExtra();
	GuiLayout& controllersHead = ui.row().size(innerW, 28).gap(6).align(LAYOUT_ALIGN::CENTRE)
		.add(ui.make<MenuIcon>(MENU_ICON_PAD, 24, Dark())).add(ui.label("Controllers").fontSize(UI_FONT_HEADING - 4).nudgeY(2)).addSpace().add(*configureCard);
	GuiLayout& controllersBody = ui.column().size(innerW, 0).gap(4).align(LAYOUT_ALIGN::CENTRE).add(controllersHead).add(playersStrip());
	const int controllersH = cardsH - TILE_H - 8;
	GuiCard& controllersCard = ui.card().selectable(false).style(MenuPageCardStyle()).corners(GuiCorners(14.0f)).pad(10, 4).size(RightW(), controllersH);
	controllersCard.add(controllersBody, GuiItem().at(LAYOUT_ALIGN::CENTRE, LAYOUT_ALIGN::CENTRE));

	keyboardCard = &tile("Keyboard", MENU_ICON_KEYBOARD, Action::KEYBOARD, "Type into DOS with an on-screen keyboard");
	settingsCard = &tile("Settings", MENU_ICON_GEAR, Action::SETTINGS, "Video, audio, DOS, drives and everything else");
	statusCard = &tile("Status", MENU_ICON_PULSE, Action::STATUS, "What DOSBox is set to and doing right now");
	GuiLayout& right = ui.column().size(RightW(), cardsH).gap(8).align(LAYOUT_ALIGN::CENTRE).add(controllersCard)
		.add(ui.row().gap(TILE_GAP).add(*keyboardCard).add(*settingsCard).add(*statusCard));

	// the Game card: a tile with the game's first letter, its title and one line about it, then Games and Save. At the
	// plain prompt the tile is empty, the title says so, and Save becomes Save as game.
	HomeSettings * gs = &settings;
	gamesCard = &pill("Games", MENU_ICON_NONE, 76, 28, 14, [this]{ pending = Action::GAMES; actionPlayer = -1; },
		[this, gs]{ hint = gs->gameName().empty() ? "Pick a game. DOSBox restarts into it" : "Switch game. DOSBox restarts"; });
	saveCard = &pill("Save", MENU_ICON_NONE, 108, 28, 14, [this]{ pending = Action::SAVE; actionPlayer = -1; },
		[this, gs]{ hint = gs->gameName().empty() ? "Save this session as a new game" : "Save this game as it is now"; },
		[gs](UiText& t){ t.set(gs->gameName().empty() ? "Save as game" : "Save"); }, true);
	const int cardW = RightW() + COLUMN_GAP + quickW + 20;
	const MenuPalette& pal = MenuPaletteCurrent();
	GuiShape& tileShape = ui.make<GuiShape>(GAME_TILE, GAME_TILE);
	tileShape.setCorners(GuiCorners(10.0f));
	GuiLabel& tileLetter = ui.label().fontSize(24).bind([gs](UiText& t){
		const std::string title = gs->gameName().empty() ? std::string() : gs->gameTitle();
		if(title.empty())
		{
			t.set("+");
			return;
		}
		const unsigned char c = (unsigned char)title[0];
		t.format("%c", (c < 128 && isalnum(c)) ? (char)toupper(c) : '#');
	});
	GuiLayout& tileBox = ui.overlay().size(GAME_TILE, GAME_TILE);
	tileBox.add(tileShape, GuiItem().at(LAYOUT_ALIGN::CENTRE, LAYOUT_ALIGN::CENTRE));
	tileBox.add(tileLetter, GuiItem().at(LAYOUT_ALIGN::CENTRE, LAYOUT_ALIGN::CENTRE));
	GuiLabel& gameTitle = ui.label().fontSize(UI_FONT_HEADING - 2)
		.bind([gs](UiText& t){ t.set(gs->gameName().empty() ? "Plain DOSBox" : gs->gameTitle().c_str()); });
	gameTitle.setMaxWidth(GAME_TEXT_W + MenuExtraW());
	GuiLabel& gameNote = ui.label().fontSize(12).muted()
		.bind([gs](UiText& t){
			if(gs->gameName().empty())
			{
				t.set("Nothing is saved from this session");
				return;
			}
			const std::string program = gs->gameProgram();
			if(program.empty())
				t.set("Its controls and settings are saved");
			else
				t.format("Runs %s", program.c_str());
		});
	gameNote.setMaxWidth(GAME_TEXT_W + MenuExtraW());
	int namedLast = -1;
	ui.bind([&tileShape, &tileLetter, &gameTitle, gs, pal, namedLast]() mutable {
		const int named = gs->gameName().empty() ? 0 : 1;
		if(named == namedLast)
			return;
		namedLast = named;
		tileShape.setPaint(GuiPaint().color(named ? pal.mark : pal.accentTint));
		tileLetter.textColor(named ? pal.accentDark : pal.textMuted);
		gameTitle.textColor(named ? Dark() : pal.textMuted);
	});
	GuiLayout& gameText = ui.column().gap(2).align(LAYOUT_ALIGN::START).add(gameTitle).add(gameNote);
	GuiLayout& gameRow = ui.row().size(cardW - 20, GAME_CARD_H - 12).gap(10).align(LAYOUT_ALIGN::CENTRE)
		.add(tileBox).add(gameText).addSpace().add(*gamesCard).add(*saveCard);
	GuiCard& gameCard = ui.card().selectable(false).style(MenuPageCardStyle()).corners(GuiCorners(14.0f)).pad(10, 6).size(cardW, GAME_CARD_H);
	gameCard.add(gameRow, GuiItem().at(LAYOUT_ALIGN::CENTRE, LAYOUT_ALIGN::CENTRE));

	GuiLayout& cards = ui.row().gap(COLUMN_GAP).align(LAYOUT_ALIGN::CENTRE).add(quickCard).add(right);
	GuiLayout& body = ui.column().size(sw, sh).pad(MENU_PAGE_MARGIN, MENU_BAR_TOP_H + 4, MENU_PAGE_MARGIN, MENU_BAR_BOTTOM_H + 4).gap(BODY_GAP)
		.align(LAYOUT_ALIGN::CENTRE).justifyContent(LAYOUT_JUSTIFY::CENTRE).add(gameCard).add(cards);

	// footer: Exit, what the highlighted thing does, Credits
	exitCard = &pill("Exit", MENU_ICON_POWER, 76, 34, 15, [this]{ pending = Action::EXIT; }, [this]{ hint = "Exit DOSBox"; }, nullptr, false, FOOTER_TEXT_NUDGE, FOOTER_ICON_NUDGE);
	restartCard = &pill("Restart", MENU_ICON_RESTART, 96, 34, 15, [this]{ pending = Action::RESTART; }, [this]{ hint = "Close DOSBox and start it again. Whatever is running is lost"; }, nullptr, false, FOOTER_TEXT_NUDGE, FOOTER_ICON_NUDGE);
	creditsCard = &pill("Credits", MENU_ICON_INFO, 96, 34, 15, [this]{ pending = Action::CREDITS; }, [this]{ hint = "Who made this"; }, nullptr, false, FOOTER_TEXT_NUDGE, FOOTER_ICON_NUDGE);
	GuiLabel& hintLabel = ui.label().fontSize(MENU_PAGE_HINT_FONT).textColor(MenuChromeTextMuted())
		.bind([this](UiText& t){ t.set((status.empty() ? hint : status).c_str()); });
	hintLabel.setMaxWidth(sw - 2 * MENU_PAGE_MARGIN - 132 - 106 - 108 - 36);
	hintLabel.setScroll(SCROLL::HORIZONTAL);
	GuiLayout& footer = ui.row().size(sw, MENU_BAR_BOTTOM_H).pad(MENU_PAGE_MARGIN, 0).gap(12).align(LAYOUT_ALIGN::CENTRE)
		.add(*exitCard).add(*restartCard).add(hintLabel).addSpace().add(*creditsCard);

	add(header, GuiItem().at(LAYOUT_ALIGN::START, LAYOUT_ALIGN::START));
	add(body, GuiItem().at(LAYOUT_ALIGN::START, LAYOUT_ALIGN::START));
	add(footer, GuiItem().at(LAYOUT_ALIGN::START, LAYOUT_ALIGN::END));
	setFixedSize(sw, sh);
	setAlignment(ALIGN_H::LEFT, ALIGN_V::TOP);
	setPosition(0, 0);
	ui.attachTo(*this);
}

HomeView::Action HomeView::takeAction()
{
	const Action a = pending;
	pending = Action::NONE;
	return a;
}

void HomeView::selectPlayer(int player)
{
	if(player >= 0 && player < 4 && playerCards[player])
		playerCards[player]->select();
}

void HomeView::select(Action which)
{
	GuiCard * c = nullptr;
	switch(which)
	{
		case Action::RESUME: c = resumeCard; break;
		case Action::EXIT: c = exitCard; break;
		case Action::RESTART: c = restartCard; break;
		case Action::KEYBOARD: c = keyboardCard; break;
		case Action::SETTINGS: c = settingsCard; break;
		case Action::STATUS: c = statusCard; break;
		case Action::GAMES: c = gamesCard; break;
		case Action::SAVE: c = saveCard; break;
		case Action::CONTROLLERS: c = configureCard; break;
		case Action::CREDITS: c = creditsCard; break;
		default: break;
	}
	if(c)
		c->select();
}
