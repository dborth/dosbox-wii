/****************************************************************************
 * DOSBox Wii Home Menu
 * Daryl Borth 2009-2026
 * controlsui.cpp
 ***************************************************************************/
#include "controlsui.h"
#include <algorithm>
#include "menu.h"
#include "menupage.h"
#include "menustyle.h"
#include "menuart.h"
#include "filelist.h"

static PixelColor rgb(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
{
	PixelColor c = { r, g, b, a };
	return c;
}

GuiPaint UiBackdropPaint()
{
	const GuiTheme& t = GuiTheme::current();
	return GuiPaint().color(rgb(t.background.r, t.background.g, t.background.b, 224));
}

// ---- helpers

namespace {

// The setup screen's fixed geometry (design pixels). The card holds the same block whatever controller is drawn:
// kContentH is what the GameCube drawing, the tallest with groups, needs; kGroupsH is the three columns under the
// drawing; kPlayerNameW holds "Player 1" and "Player 4" alike, so the switcher's arrows never move.
const int kContentH = 262;
const int kGroupsH = 124;
const int kPlayerNameW = 74;
const int kPlayerNameH = 44;

// How many controllers are connected
int ConnectedCount()
{
	int n = 0;
	for(int i = 0; i < Controls().playerCount(); i++)
		n += Controls().player(i).connected ? 1 : 0;
	return n;
}

// The next connected player after `from`, going `dir` (+1 or -1) and wrapping; `from` when there is no other
int NextPlayer(int from, int dir)
{
	const int count = Controls().playerCount();
	for(int step = 1; step < count; step++)
	{
		const int n = ((from + dir * step) % count + count) % count;
		if(Controls().player(n).connected)
			return n;
	}
	return from;
}

// The player to show for a slot: itself when a controller is in it, else the first connected one (the slot itself when none is)
int ResolvePlayer(int slot)
{
	if(slot >= 0 && slot < Controls().playerCount() && Controls().player(slot).connected)
		return slot;
	for(int i = 0; i < Controls().playerCount(); i++)
		if(Controls().player(i).connected)
			return i;
	return slot < 0 ? 0 : slot;
}

// ---- device icons for the rail

GuiImage& iconImage(UiScope& ui, const unsigned char * png)
{
	GuiImageData& data = ui.own<GuiImageData>(png);
	return ui.make<GuiImage>(&data);
}

} // namespace

// ---- controller setup

int ControllerConfigView::highlighted() const
{
	if(!view)
		return 0;
	const std::vector<int>& h = view->getHighlight();
	return h.empty() ? 0 : h[0];
}

void ControllerConfigView::selectHeader(Pick which)
{
	GuiCard * b = which == Pick::EMULATED ? emulatedButton : (which == Pick::PRESET ? presetButton : nullptr);
	if(b)
		b->select();
}

GuiPopover::Anchor ControllerConfigView::anchorFor(Pick which)
{
	GuiCard * b = which == Pick::EMULATED ? emulatedButton : (which == Pick::PRESET ? presetButton : nullptr);
	// A preset previews on the rows and the drawing behind it, so its popover keeps to the left (the two left-hand
	// rows and the sticks), leaving the right-hand rows, the D-pad and the face buttons in view
	// on a wider screen the header buttons sit beyond the content, so the margin would leave the panel short of its button
	const bool atMargin = which == Pick::PRESET && MenuExtraW() == 0;
	return b ? GuiPopover::Anchor(*b, atMargin ? GuiPopover::Anchor::LEFT_MARGIN : GuiPopover::Anchor::AUTO) : GuiPopover::Anchor();
}

GuiPopover::Anchor ControllerConfigView::anchorForRow(int binding)
{
	for(size_t i = 0; i < rowsById.size(); i++)
		if(rowsById[i].first == binding)
		{
			GuiCard * r = rowsById[i].second;
			// the popover is wide: it goes to the other side of the screen, so the row being changed (and the line to its control) stay in view
			const bool leftHalf = r->getLeft() + r->getWidth() / 2 < platform->getVideo()->getScreenWidth() / 2;
			return GuiPopover::Anchor(*r, leftHalf ? GuiPopover::Anchor::RIGHT_MARGIN : GuiPopover::Anchor::LEFT_MARGIN);
		}
	return GuiPopover::Anchor();
}

bool ControllerConfigView::takeRequest(ProfileRow& row)
{
	if(!hasRequest)
		return false;
	row = request;
	hasRequest = false;
	return true;
}

bool ControllerConfigView::outOfDate() const
{
	const PlayerInfo now = Controls().player(playerSlot);
	// a different controller, a Wiimote turned on its side (another drawing), or a different number of players (the switcher)
	// (a device joining or leaving the channel changes the rail, and a flipped-to device leaving the drawing)
	return (now.connected ? now.type : PadType::NONE) != padType || (now.connected && now.sideways) != sideways || ConnectedCount() != shownPlayers ||
		(now.connected ? now.devices : std::vector<PadType>()) != deviceList;
}

// What a stick row says it does
static std::string stickUseText(int player, int stick, ControlsModel::StickUse use)
{
	switch(use)
	{
		case ControlsModel::StickUse::MOUSE:
			return "Mouse";
		case ControlsModel::StickUse::KEYS:
			return "Arrow keys";
		default:
			// a stick the DOS joystick uses drives it; one it leaves alone does nothing
			return Controls().stickFree(player, stick) ? "Off" : "Joystick axes";
	}
}

// A list row: the control's icon and what it does. The control's name is on the hint line while the row is
// highlighted, along with a line drawn to the control on the picture. Clicking asks to change it.
GuiCard& ControllerConfigView::bindingRow(const ProfileRow& r, Side side, int width)
{
	const int pl = playerSlot;
	const int id = r.binding;
	const int stick = r.stick;
	const int padX = 10;	// room between the highlight box and what is in it
	const char * fixed = r.fixed;
	const char * name = r.name;
	const bool info = fixed || stick; // shown, not changed

	// what the row says: a button's target, or for a stick what the DOS side does with it
	// (while a preset popover is open, a button shows what that preset would give it)
	const std::function<void(UiText&)> text = [this, pl, id, fixed, stick](UiText& out) {
		if(stick)
		{
			// a stick the DOS joystick does not use can move the mouse; any stick can press the arrow keys instead
			out.set(stickUseText(pl, stick - 1, Controls().stickUse(pl, stick - 1)).c_str());
			return;
		}
		if(fixed)
		{
			out.set(fixed);
			return;
		}
		out.set((previewPreset >= 0 ? Controls().describeTarget(pl, Controls().presetBinding(previewPreset, id)) : Controls().describe(pl, id)).c_str());
	};

	GuiLabel& target = ui.label().fontSize(UI_FONT_SMALL + 1);
	target.setMaxWidth(width - 2 * padX - 19 - 8); // long choices are cut rather than spilling out of the row
	target.bind(text);

	GuiLayout& content = ui.row().size(width - 2 * padX, 0).gap(8).align(LAYOUT_ALIGN::CENTRE);
	GuiGlyph& icon = ui.glyph(r.glyph, r.letter);
	if(side == Side::LEFT)
		content.addSpace().add(target).add(icon);
	else
		content.add(icon).add(target);

	GuiCard& row = ui.card();
	row.size(width, 0).style(MenuRowHighlightStyle()).pad(padX, 4);
	row.corners(GuiCorners(9.0f));
	const int control = r.control;
	// the hint for the row: a stick the DOS joystick leaves alone says what A does; one it uses, a button's change, a fixed row its text
	const std::function<std::string()> hint = [this, pl, stick, name, info, text]() -> std::string {
		UiText shown;
		text(shown);
		if(stick)
			return GuiFormat("%s: %s. A: %s", name, shown.c_str(), stickUseText(pl, stick - 1, Controls().nextStickUse(pl, stick - 1)).c_str());
		return info ? GuiFormat("%s: %s", name, shown.c_str()) : GuiFormat("A changes what %s does", name);
	};
	row.onFocus([this, &row, control, side, hint]{
		view->setHighlight(control);
		const float midY = (float)(row.getTop() + row.getHeight() / 2);
		if(side == Side::LEFT)
			view->setLeader(true, (float)(row.getLeft() + row.getWidth()), midY);
		else if(side == Side::RIGHT)
			view->setLeader(true, (float)row.getLeft(), midY);
		else
			view->setLeader(true, (float)(row.getLeft() + row.getWidth() / 2), (float)row.getTop());
		// the hint holds about 30 characters beside the footer buttons (it scrolls when longer), so just the facts
		status = hint();
	});
	if(!info)
	{
		const ProfileRow copy = r;
		row.onClick([this, copy]{
			request = copy;
			hasRequest = true;
		});
	}
	else if(stick)
	{
		// a stick: A steps through what it can do (the DOS joystick or off, the mouse where the joystick leaves it free, the arrow keys)
		row.onClick([this, pl, stick, hint]{
			Controls().setStickUse(pl, stick - 1, Controls().nextStickUse(pl, stick - 1));
			status = hint();
		});
	}
	else
	{
		// Hovering shows what it is, but clicking does nothing. It still needs a handler: a card with none is never
		// told its click was seen, so it stays in the clicked state and ignores the pointer from then on.
		row.onClick([]{});
	}
	row.add(content);
	rowCards.push_back(&row);
	if(!info)
		rowsById.push_back(std::make_pair(id, &row));
	return row;
}

// A chip that opens a popover: what it chooses in small capitals, what is chosen under it, and an arrow pointing the way the popover opens. A card, so the whole face is the target.
static GuiCard& PickerChip(UiScope& ui, int width, const char * what, std::function<void(UiText&)> value, bool opensUp)
{
	const std::string title = what;
	GuiLabel& caption = ui.label(title.c_str()).fontSize(UI_FONT_SMALL - 2).muted();
	GuiLabel& chosen = ui.label().fontSize(UI_FONT_SMALL + 1).bind(value);
	chosen.setMaxWidth(width - 20 - 16);
	GuiShape& arrow = ui.own<GuiShape>(10, 6);
	arrow.setArrow(opensUp ? SHAPE::TRIANGLE_UP : SHAPE::TRIANGLE_DOWN, MenuBarArrowRest(), MenuBarArrowRest());
	GuiLayout& content = ui.row().size(width - 20, 0).gap(6).align(LAYOUT_ALIGN::CENTRE)
		.add(ui.column().gap(2).add(caption).add(chosen)).addSpace().add(arrow);
	GuiCard& chip = ui.card();
	chip.size(width, 40).style(MenuChipStyle()).corners(GuiCorners(10.0f)).pad(10, 4);
	chip.add(content);
	return chip;
}

ControllerConfigView::ControllerConfigView(int player, PadType show) :
	playerSlot(player), padType(PadType::NONE), shownIndex(0), flipRequest(PadType::NONE), sideways(false), view(nullptr), status("Move over a control to see what it does"), hasRequest(false), pickRequest(Pick::NONE), switchRequest(0), shownPlayers(ConnectedCount()), backBtn(nullptr), emulatedButton(nullptr), presetButton(nullptr), previewPreset(-1)
{
	GuiTrigger& cancel = ui.own<GuiTrigger>();
	cancel.setSecondaryTrigger();

	const PlayerInfo info = Controls().player(player);
	padType = info.connected ? info.type : PadType::NONE;
	if(info.connected)
		deviceList = info.devices;
	for(size_t i = 0; i < deviceList.size(); i++)
		if(deviceList[i] == show)
			shownIndex = i;
	sideways = info.connected && info.sideways;
	const bool empty = padType == PadType::NONE;
	const bool several = shownPlayers >= 2;
	if(empty)
		status = "Press a button on a controller to connect it";

	// Header: who (this player: the switcher, only with two or more controllers; else just the page name), then what
	// the buttons start from (Preset: this player) and what DOS sees (In DOS: the whole game). The footer has Back.
	// Left of the middle is about the player, right of it about the game.
	MenuPageFrame f = MenuPage_Build(ui, *this, "Controls", [this](UiText& t){ t.set(status.c_str()); }, 250);
	if(!empty)
	{
		// "Player N" with, under it, what the DOS side does with this player (the caption belongs to the name above it)
		f.title->setVisible(false);
		const int slot = player;
		GuiLabel& who = ui.label(GuiFormat("Player %d", player + 1).c_str()).fontSize(UI_FONT_HEADING).textColor(MenuChromeText());
		GuiLabel& caption = ui.label(info.role.c_str()).fontSize(UI_FONT_SMALL).textColor(MenuChromeTextMuted())
			.bind([slot](UiText& t){ t.set(Controls().player(slot).role.c_str()); });
		caption.setMaxWidth(110);
		// a fixed width, so the arrows stay put whatever the name and caption say ("Player 1" is narrower than "Player 4")
		GuiLayout& nameBlock = ui.column().gap(4).size(kPlayerNameW, kPlayerNameH).align(LAYOUT_ALIGN::START).justifyContent(LAYOUT_JUSTIFY::START).add(who).add(caption);
		if(several)
		{
			// a small page-turning arrow, centred in its button (dark on the white face, white once it is highlighted)
			const auto arrowIcon = [this](SHAPE dir) -> GuiShape& {
				GuiShape& a = ui.own<GuiShape>(9, 14);
				a.setArrow(dir, MenuBarArrowRest(), MenuBarArrowLit());
				a.setAlignment(ALIGN_H::CENTRE, ALIGN_V::MIDDLE);
				return a;
			};
			// drawn arrows: the font has no clean < and >
			GuiTextButton& prev = ui.button("").size(34, 34).style(MenuStepperStyle())
				.onClick([this]{ switchRequest = -1; })
				.onFocus([this]{ status = "A shows the previous controller"; });
			prev.setIcon(&arrowIcon(SHAPE::TRIANGLE_LEFT));
			GuiTextButton& next = ui.button("").size(34, 34).style(MenuStepperStyle())
				.onClick([this]{ switchRequest = 1; })
				.onFocus([this]{ status = "A shows the next controller"; });
			next.setIcon(&arrowIcon(SHAPE::TRIANGLE_RIGHT));
			// room between the buttons and the name, so a highlighted one never touches the text
			f.headerLeft->gap(14).add(prev).add(nameBlock).add(next);
		}
		else
			f.headerLeft->add(nameBlock);
	}

	const int pl = playerSlot;
	GuiCard& emulatedBtn = PickerChip(ui, 168 + MenuExtraW() / 6, "IN DOS",
		[](UiText& t){ ControlsModel& m = Controls(); t.set(m.emulatedModes()[(size_t)m.currentEmulated()].name.c_str()); }, false);
	emulatedBtn.onClick([this]{ pickRequest = Pick::EMULATED; });
	emulatedBtn.onFocus([this]{ status = "A chooses what DOS sees: a joystick, two, or none (the whole game)"; });
	if(!empty)
	{
		GuiCard& presetBtn = PickerChip(ui, 172 + MenuExtraW() / 6, "PRESET",
			[pl](UiText& t){ ControlsModel& m = Controls(); t.set(m.presets()[(size_t)m.currentPreset(pl)].name.c_str()); }, false);
		presetBtn.onClick([this]{ pickRequest = Pick::PRESET; });
		presetBtn.onFocus([this]{ status = "A chooses a preset for this player's buttons"; });
		presetButton = &presetBtn;
		f.headerRight->add(presetBtn);
	}
	emulatedButton = &emulatedBtn;
	f.headerRight->add(emulatedBtn);

	if(empty)
	{
		// nothing to set up yet: say so, and what to do
		GuiLayout& message = ui.column().size(MenuPage_ContentW(), 220).gap(6).align(LAYOUT_ALIGN::CENTRE).justifyContent(LAYOUT_JUSTIFY::CENTRE)
			.add(ui.label("No controller connected").fontSize(UI_FONT_HEADING))
			.add(ui.label("Press a button on a Wiimote, Classic, GameCube or Wii U controller.").fontSize(UI_FONT_SMALL).muted())
			.add(ui.label("The keyboard and mouse keep working.").fontSize(UI_FONT_SMALL).muted());
		f.content->add(message);
	}
	else
	{
		const ControllerProfile profile = Controllers_Profile(info, (int)shownIndex);
		view = &ui.make<ControllerView>(*profile.layout, profile.scale);
		// no text on the drawing: the buttons are too small to carry it legibly, and the rows beside it name each control
		view->setLabelFilter([](int){ return false; });
		// lit while held, so pressing a button on the controller shows which control it is
		view->setLit([pl](int id){ return id > 0 && id < CTL_CAPTURE && (Controls().held(pl) & (uint32_t)id) != 0; });
		// a wider screen gives the rows more room for their text, and more air between them and the drawing
		const int contentW = MenuPage_ContentW();
		const int sideW = 168 + MenuExtraW() / 6;
		const int stageGap = 4 + MenuExtraW() / 8;
		// Two or more devices on the channel (a Wiimote and a GameCube pad): a rail of their icons down the left, the
		// one drawn lit, A on another draws that one. It takes room from the left rows only where the drawing leaves none.
		const bool rail = deviceList.size() > 1;
		const int railW = 56;
		int leftW = sideW;
		if(rail)
		{
			const int drawW = (int)(profile.layout->width * profile.scale);
			const int over = railW + 4 + 2 * sideW + 2 * stageGap + drawW - contentW;
			leftW = std::max(110, sideW - std::max(0, over));
		}
		const int groupSectionW = (contentW - 12) / 3;

		GuiLayout& left = ui.column().gap(1).align(LAYOUT_ALIGN::END);
		for(size_t i = 0; i < profile.left.size(); i++)
			left.add(bindingRow(profile.left[i], Side::LEFT, leftW));
		GuiLayout * railColumn = nullptr;
		if(rail)
		{
			railColumn = &ui.column().gap(6);
			for(size_t i = 0; i < deviceList.size(); i++)
			{
				const PadType type = deviceList[i];
				const bool active = i == shownIndex;
				GuiImage& img = iconImage(ui, Controls_PadIcon(type));
				if(!active)
					img.setAlpha(150);
				GuiCard& tile = ui.card();
				tile.size(railW, railW).style(MenuRailTileStyle(active)).corners(GuiCorners(10.0f)).pad(8, 8);
				tile.onFocus([this, type, active]{ status = GuiFormat(active ? "Showing %s" : "A shows the %s", PadType_Name(type)); });
				if(!active)
					tile.onClick([this, type]{ flipRequest = type; });
				tile.add(ui.overlay().size(railW - 16, railW - 16).add(img));
				railColumn->add(tile);
			}
		}
		GuiLayout& right = ui.column().gap(1);
		for(size_t i = 0; i < profile.right.size(); i++)
			right.add(bindingRow(profile.right[i], Side::RIGHT, sideW));

		// The picture and the groups sit straight on the page card: no tinted boxes behind them. A heading is just
		// small muted capitals, lined up with the text of the rows under it.
		GuiLayout& groups = ui.row().gap(6);
		for(size_t g = 0; g < profile.groups.size(); g++)
		{
			GuiLayout& column = ui.column().gap(1).size(groupSectionW, 0);
			column.add(ui.row().size(groupSectionW, 0).pad(10, 0, 0, 2).add(ui.label(profile.groups[g].title).fontSize(UI_FONT_SMALL - 1).muted()));
			for(size_t i = 0; i < profile.groups[g].rows.size(); i++)
				column.add(bindingRow(profile.groups[g].rows[i], Side::GROUP, groupSectionW - 8));
			groups.add(column);
		}

		// the picture marks a control, and draws the line to it, only while its row has the selection
		ui.bind([this]{
			for(size_t i = 0; i < rowCards.size(); i++)
				if(rowCards[i]->isSelected())
					return;
			if(!view->getHighlight().empty())
			{
				view->setHighlight(0);
				view->setLeader(false);
			}
		});

		// The card is always the same height, whatever is drawn in it, and the rail always sits in the same place: the
		// card's content is a fixed block, the rail is pinned to its top left, and the drawing with its rows is centred
		// in what is left. A drawing with groups under it gets the stage above them; one without (an upright Wiimote)
		// gets all of it.
		const bool hasGroups = !profile.groups.empty();
		const int stageH = hasGroups ? kContentH - kGroupsH - 6 : kContentH;
		const int railSlotW = rail ? railW + 4 : 0;
		f.content->gap(4).size(contentW, kContentH);
		GuiLayout& top = ui.row().size(contentW, stageH).gap(4).align(LAYOUT_ALIGN::CENTRE);
		if(railColumn)
			top.add(*railColumn, GuiItem().alignStart());
		GuiLayout& stage = ui.row().size(contentW - railSlotW, stageH).gap(stageGap).align(LAYOUT_ALIGN::CENTRE).justifyContent(LAYOUT_JUSTIFY::CENTRE);
		top.add(stage.add(left).add(*view).add(right));
		f.content->add(top);
		if(hasGroups)
			f.content->add(groups.size(contentW, kGroupsH));
	}

	// Footer: Back. (Saving what the controls do is the Games screen's Save: the whole game, controls included.)
	GuiTextButton& back = MenuPage_Button(ui, "Back", 76);
	back.setTrigger(1, &cancel);
	backBtn = &back;
	f.footerRight->add(back);

	ui.attachTo(*this);
	// When the page takes focus its window steps the selection down from whatever is selected, or goes to the first
	// thing in reading order when nothing is, which would be a header button. Starting from the In DOS button, which
	// sits over the right-hand column, steps onto a control.
	emulatedBtn.select();
}

// ---- target chooser

void TargetChooserView::optionButtons(GuiLayout& grid, TARGET kind, const std::vector<int>& codes, int w, int h, int fontPx)
{
	const std::vector<std::string>& names = Catalog_Names(kind);
	for(size_t i = 0; i < codes.size(); i++)
	{
		const int code = codes[i];
		// the longest names do not fit a key: draw the symbol, and name it on the hint line when it is selected
		const std::string& full = names[(size_t)code];
		const char * shownName = full.c_str();
		if(kind == TARGET::KEY)
		{
			static const char * const caps[][2] = { { "Backspace", "Bksp" }, { "Minus", "-" }, { "Equals", "=" }, { "Comma", "," },
				{ "Period", "." }, { "Slash", "/" }, { "Semicolon", ";" }, { "Quote", "'" }, { "Backslash", "\\" }, { "Grave", "`" } };
			for(size_t c = 0; c < sizeof(caps) / sizeof(caps[0]); c++)
				if(full == caps[c][0])
					shownName = caps[c][1];
		}
		const bool now = current.kind == kind && current.code == code;
		GuiTextButton& b = ui.button(shownName).size(w, h).fontSize(fontPx).style(MenuBarButtonStyle(now));
		b.onClick([this, kind, code]{
			picked = BindingTarget(kind, code);
			done = true;
		});
		if(kind == TARGET::KEY)
			b.onFocus([this, full]{ if(!listen) hintText = GuiFormat("Key: %s", full.c_str()); });
		grid.add(b);
	}
}

void TargetChooserView::optionRows(GuiLayout& list, TARGET kind, const std::vector<int>& codes, int w, int h)
{
	const std::vector<std::string>& names = Catalog_Names(kind);
	for(size_t i = 0; i < codes.size(); i++)
	{
		const int code = codes[i];
		std::string label = names[(size_t)code];
		if(!label.empty())
			label[0] = (char)toupper((unsigned char)label[0]);
		GuiCard& row = MenuPopover_Row(ui, w, h, label, current.kind == kind && current.code == code);
		row.onClick([this, kind, code]{
			picked = BindingTarget(kind, code);
			done = true;
		});
		list.add(row);
	}
}

void TargetChooserView::targetRows(GuiLayout& list, const std::vector<BindingTarget>& targets, int w, int h)
{
	for(size_t i = 0; i < targets.size(); i++)
	{
		const BindingTarget t = targets[i];
		GuiCard& row = MenuPopover_Row(ui, w, h, t.describe(), t == current);
		row.onClick([this, t]{
			picked = t;
			done = true;
		});
		list.add(row);
	}
}

// The key picker: "Press a key" for a USB keyboard, then the keys most DOS games want, and the rest in groups behind
// tabs, laid out like a keyboard (Letters in QWERTY rows). Only keys the mapper can bind for this player are drawn.
void TargetChooserView::keyPane(GuiLayout& pane, int player, int w)
{
	const std::vector<int> allowed = Controls().choices(player, TARGET::KEY);
	const std::vector<std::string>& names = Catalog_Names(TARGET::KEY);
	static const char * const caps[][2] = { { "Backspace", "Bksp" }, { "Minus", "-" }, { "Equals", "=" }, { "Comma", "," },
		{ "Period", "." }, { "Slash", "/" }, { "Semicolon", ";" }, { "Quote", "'" }, { "Backslash", "\\" }, { "Grave", "`" }, { "Less", "<" } };

	// a key by name, as a cap `kw` wide; nothing when the build or player cannot bind it
	auto cap = [&](GuiLayout& row, const char * name, int kw, int kh) -> bool {
		const int code = Catalog_Find(TARGET::KEY, name);
		if(code < 0 || std::find(allowed.begin(), allowed.end(), code) == allowed.end())
			return false;
		const std::string full = names[(size_t)code];
		const char * label = full.c_str();
		if(full.compare(0, 3, "KP ") == 0)
			label += 3;	// the Keypad tab is drawn like a number pad: "KP 7" is a cap that says 7 (the hint line has the full name)
		for(size_t c = 0; c < sizeof(caps) / sizeof(caps[0]); c++)
			if(full == caps[c][0])
				label = caps[c][1];
		const bool inUse = current.kind == TARGET::KEY && current.code == code;
		GuiTextButton& b = ui.button(label).size(kw, kh).fontSize(UI_FONT_SMALL).style(MenuKeycapStyle(inUse)).rounded(6.0f).litTextColor(MenuPaletteCurrent().text);
		b.onClick([this, code]{
			picked = BindingTarget(TARGET::KEY, code);
			done = true;
		});
		b.onFocus([this, full]{ if(!listen) hintText = GuiFormat("Key: %s", full.c_str()); });
		row.add(b);
		keyCaps++;
		return true;
	};

	// each tab: its rows of keys (a row is a list of names, with a left offset for the stagger)
	struct Row { std::vector<const char *> keys; int indent; };
	struct Tab { const char * label; int width; int capW; int capH; std::vector<Row> rows; };
	const std::vector<Tab> tabs = {
		// left and right modifiers are different keys, so each side has its own row, one under the other
		{ "Common", 47, 58, 26, { { { "Enter", "Esc", "Space", "Tab" }, 0 }, { { "Backspace", "LCtrl", "LAlt", "LShift" }, 0 }, { { "RCtrl", "RAlt", "RShift" }, 60 }, { { "Up", "Down", "Left", "Right" }, 0 } } },
		{ "A-Z", 27, 22, 30, { { { "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P" }, 0 }, { { "A", "S", "D", "F", "G", "H", "J", "K", "L" }, 11 }, { { "Z", "X", "C", "V", "B", "N", "M" }, 23 } } },
		{ "0-9", 27, 22, 30, { { { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0" }, 0 } } },
		{ "F-keys", 37, 36, 30, { { { "F1", "F2", "F3", "F4", "F5", "F6" }, 0 }, { { "F7", "F8", "F9", "F10", "F11", "F12" }, 0 } } },
		{ "Edit", 29, 54, 30, { { { "PgUp", "PgDn", "Home", "End" }, 0 }, { { "Ins", "Del", "CapsLk", "ScrLk" }, 0 }, { { "PrtSc", "Pause" }, 0 } } },
		{ "Symbols", 45, 36, 30, { { { "Minus", "Equals", "Comma", "Period", "Slash", "Semicolon" }, 0 }, { { "Quote", "[", "]", "Backslash", "Grave", "Less" }, 0 } } },
		// the number pad, laid out as on a keyboard (many DOS games move with it)
		{ "Keypad", 43, 54, 20, { { { "NumLk", "KP /", "KP *", "KP -" }, 0 }, { { "KP 7", "KP 8", "KP 9", "KP +" }, 0 }, { { "KP 4", "KP 5", "KP 6", "KP Enter" }, 0 }, { { "KP 1", "KP 2", "KP 3", "KP ." }, 0 }, { { "KP 0" }, 0 } } },
	};

	// open on the tab with the key in use
	keyTab = 0;
	if(current.kind == TARGET::KEY && current.code >= 0)
		for(size_t t = 0; t < tabs.size(); t++)
			for(size_t r = 0; r < tabs[t].rows.size(); r++)
				for(size_t k = 0; k < tabs[t].rows[r].keys.size(); k++)
					if(Catalog_Find(TARGET::KEY, tabs[t].rows[r].keys[k]) == current.code)
						keyTab = (int)t;

	GuiTextButton& press = ui.button("").size(w, 24).fontSize(UI_FONT_SMALL).style(MenuKeycapStyle()).rounded(8.0f).litTextColor(MenuPaletteCurrent().text)
		.bind([this](UiText& t){ t.set(listen && listenKind == TARGET::KEY ? "Press a key..." : "Press a key on the keyboard"); })
		.visibleWhen([]{ return Controls().devices().keyboard; })
		.onClick([this]{ startListening(TARGET::KEY); });

	GuiLayout& tabRow = ui.row().gap(2).size(w, 22);
	std::vector<GuiTextButton*>& tabButtons = ui.own<std::vector<GuiTextButton*> >();
	GuiLayout& stack = ui.overlay().size(w, 112);
	for(size_t t = 0; t < tabs.size(); t++)
	{
		const int idx = (int)t;
		GuiTextButton& tb = ui.button(tabs[t].label).size(tabs[t].width, 22).fontSize(UI_FONT_SMALL - 1).style(MenuRowHighlightStyle()).rounded(6.0f).litTextColor(MenuPaletteCurrent().text);
		tb.onFocus([this, idx]{ keyTab = idx; });
		tb.onClick([this, idx]{ keyTab = idx; });
		tabButtons.push_back(&tb);
		tabRow.add(tb);

		GuiLayout& body = ui.column().gap(2);
		for(size_t r = 0; r < tabs[t].rows.size(); r++)
		{
			GuiLayout& row = ui.row().gap(2);
			if(tabs[t].rows[r].indent > 0)
				row.addGap((float)tabs[t].rows[r].indent);
			for(size_t k = 0; k < tabs[t].rows[r].keys.size(); k++)
				cap(row, tabs[t].rows[r].keys[k], tabs[t].capW, tabs[t].capH);
			body.add(row);
		}
		stack.add(body, GuiItem().at(LAYOUT_ALIGN::START, LAYOUT_ALIGN::START));
		ui.visibleWhen(body, [this, idx]{ return keyTab == idx; });
	}
	// the tab that is showing keeps a fill
	int styled = -1;
	ui.bind([&tabButtons, styled, this]() mutable {
		if(styled == keyTab)
			return;
		styled = keyTab;
		for(size_t k = 0; k < tabButtons.size(); k++)
			tabButtons[k]->style((int)k == keyTab ? MenuPopoverShownStyle() : MenuRowHighlightStyle());
	});

	keyTabs = (int)tabs.size();
	pane.add(press).add(tabRow).add(stack);
}

void TargetChooserView::startListening(TARGET kind)
{
	Controls().beginCapture();
	listen = true;
	listenKind = kind;
	hintText = kind == TARGET::KEY ? "Press a key on the keyboard.  B cancels" : "Click a mouse button.  B cancels";
}

std::string TargetChooserView::defaultHint() const
{
	return shown == keyPanel ? "L and R change tab" : "Move over a kind to see its choices";
}

void TargetChooserView::stopListening()
{
	listen = false;
	hintText = defaultHint();
}

void TargetChooserView::stepKeyTab(int dir)
{
	if(keyTabs <= 0)
		return;
	keyTab = ((keyTab + dir) % keyTabs + keyTabs) % keyTabs;
}

void TargetChooserView::update(InputController * c)
{
	GuiOverlay::update(c);
	if(!c || listen || shown != keyPanel)
		return;
	const auto pressed = c->getPadData().buttons_d;
	if(pressed & INPUT_TRIGGER_L)
		stepKeyTab(-1);
	if(pressed & INPUT_TRIGGER_R)
		stepKeyTab(1);
}

void TargetChooserView::showCategory(int index)
{
	if(index < 0 || index >= kinds || index == shown)
		return;
	shown = index;
	stopListening();
}

void TargetChooserView::selectCategory()
{
	if(kindCards.empty())
		return;
	for(size_t i = 0; i < kindCards.size(); i++)
		kindCards[i]->deselect();
	kindCards[(size_t)shown < kindCards.size() ? (size_t)shown : 0]->select();
}

TargetChooserView::TargetChooserView(const char * controlName, int player, int control, const BindingTarget& now, const BindingTarget& defaultTarget, const GuiPopover::Anchor& anchor) :
	GuiPopover(anchor, MenuPopover_Insets()),
	current(now), picked(), shown(0), done(false), hintText("Move over a kind to see its choices"),
	listen(false), listenKind(TARGET::KEY), kinds(0), keyTab(0), keyTabs(0), keyCaps(0), keyPanel(-1), panelWidth(404), panelHeight(0)
{
	ControlsModel& m = Controls();
	const std::vector<BindingTarget> suggested = m.suggestions(player, control);

	const int pad = 10, inner = panelWidth - 2 * pad;
	const int leftW = 104, gap = 8, rightW = inner - leftW - gap;
	const int rowH = 28, rowGap = 2, kindH = 30;

	// the kinds down the left (a joystick only when the player has one), each with the choices it shows
	struct Panel { const char * name; GuiLayout * layout; TARGET kind; int height; };
	std::vector<Panel> panels;

	if(!suggested.empty())
	{
		GuiLayout& g = ui.column().gap(rowGap);
		targetRows(g, suggested, rightW, rowH);
		panels.push_back({ "Suggested", &g, TARGET::NONE, (int)suggested.size() * (rowH + rowGap) });
	}

	// Key: a row that waits for a real key press, then the common keys and groups of the rest behind tabs
	{
		GuiLayout& pane = ui.column().gap(4);
		keyPane(pane, player, rightW);
		panels.push_back({ "Key", &pane, TARGET::KEY, 24 + 4 + 22 + 4 + 112 });
		keyPanel = (int)panels.size() - 1;
	}

	if(m.joystickButtons(player) > 0)
	{
		GuiLayout& g = ui.column().gap(rowGap);
		const std::vector<int> codes = m.choices(player, TARGET::JOYSTICK);
		optionRows(g, TARGET::JOYSTICK, codes, rightW, rowH);
		panels.push_back({ "Joystick", &g, TARGET::JOYSTICK, (int)codes.size() * (rowH + rowGap) });
	}

	{
		GuiLayout& g = ui.column().gap(rowGap);
		const std::vector<int> codes = m.choices(player, TARGET::MOUSE);
		GuiTextButton& click = ui.button("").size(rightW, 24).fontSize(UI_FONT_SMALL).style(MenuBarButtonStyle())
			.bind([this](UiText& t){ t.set(listen && listenKind == TARGET::MOUSE ? "Click a button..." : "Click a mouse button"); })
			.visibleWhen([]{ return Controls().devices().mouse; })
			.onClick([this]{ startListening(TARGET::MOUSE); });
		g.add(click);
		optionRows(g, TARGET::MOUSE, codes, rightW, rowH);
		panels.push_back({ "Mouse", &g, TARGET::MOUSE, 26 + (int)codes.size() * (rowH + rowGap) });
	}

	{
		GuiLayout& g = ui.column().gap(rowGap);
		const std::vector<int> codes = m.choices(player, TARGET::HOTKEY);
		optionRows(g, TARGET::HOTKEY, codes, rightW, rowH);
		panels.push_back({ "DOSBox", &g, TARGET::HOTKEY, (int)codes.size() * (rowH + rowGap) });
	}

	{
		GuiCard& clear = MenuPopover_Row(ui, rightW, rowH, "Leave unassigned", now.kind == TARGET::NONE);
		clear.onClick([this]{
			picked = BindingTarget();
			done = true;
		});
		GuiLayout& g = ui.column().gap(6).add(clear).add(ui.label("This control will do nothing.").fontSize(UI_FONT_SMALL).muted());
		panels.push_back({ "None", &g, TARGET::NONE, rowH + 6 + 18 });
	}

	// open on the kind the control uses now; failing that, the suggestions (the first panel) when there are any
	shown = 0;
	for(size_t i = 0; i < panels.size(); i++)
		if(now.kind != TARGET::NONE && panels[i].kind == now.kind)
			shown = (int)i;
	kinds = (int)panels.size();
	hintText = defaultHint();

	// one fixed size for every kind, so the panel does not jump as the cursor moves down the left
	int bodyH = kinds * (kindH + rowGap);
	for(size_t i = 0; i < panels.size(); i++)
		bodyH = std::max(bodyH, panels[i].height);
	const int headH = 24, footH = 26;
	panelHeight = 2 * pad + headH + 7 + bodyH + 8 + footH;

	// the kinds: plain rows, the one showing is filled
	GuiLayout& list = ui.column().gap(rowGap).size(leftW, bodyH);
	for(size_t i = 0; i < panels.size(); i++)
	{
		const int idx = (int)i;
		GuiCard& row = MenuPopover_Row(ui, leftW, kindH, panels[i].name, false, false);
		row.onFocus([this, idx]{ showCategory(idx); });
		row.onClick([this, idx]{ showCategory(idx); });
		kindCards.push_back(&row);
		list.add(row);
	}
	// the kind that is showing keeps a fill, apart from the highlight, while the cursor is over its choices
	{
		std::vector<GuiCard*>& cards = kindCards;
		int styled = -1;
		ui.bind([&cards, styled, this]() mutable {
			if(styled == shown)
				return;
			styled = shown;
			for(size_t k = 0; k < cards.size(); k++)
				cards[k]->style((int)k == shown ? MenuPopoverShownStyle() : MenuRowHighlightStyle());
		});
	}

	GuiLayout& stack = ui.overlay().size(rightW, bodyH);
	for(size_t i = 0; i < panels.size(); i++)
	{
		stack.add(*panels[i].layout, GuiItem().at(LAYOUT_ALIGN::START, LAYOUT_ALIGN::START));
		const int idx = (int)i;
		ui.visibleWhen(*panels[i].layout, [this, idx]{ return shown == idx; });
	}

	// the head says what is being set and what it does now; the foot says what the row under the cursor is, and offers the preset's default
	GuiLabel& title = ui.label(GuiFormat("What should %s do?", controlName).c_str()).fontSize(UI_FONT_SMALL).muted();
	GuiLabel& nowLabel = ui.label(GuiFormat("Now: %s", m.describe(player, control).c_str()).c_str()).fontSize(UI_FONT_SMALL).muted();
	GuiCard& close = MenuPopover_CloseButton(ui, [this]{ dismiss(); });
	GuiLabel& hint = ui.label().fontSize(UI_FONT_SMALL).muted().bind([this](UiText& t){ t.set(hintText.c_str()); });
	hint.setMaxWidth(inner - 74);
	GuiTextButton& useDefault = ui.button("Default").size(70, footH).fontSize(UI_FONT_SMALL).style(MenuKeycapStyle()).rounded(8.0f).litTextColor(MenuPaletteCurrent().text)
		.onClick([this, defaultTarget]{
			picked = defaultTarget;
			done = true;
		})
		.onFocus([this, defaultTarget]{ hintText = GuiFormat("A picks the preset's default: %s", defaultTarget.describe().c_str()); });

	GuiLayout& content = ui.column().size(inner, panelHeight - 2 * pad)
		.add(ui.row().size(inner, headH).align(LAYOUT_ALIGN::CENTRE).add(title).addSpace().add(nowLabel).addGap(8).add(close))
		.add(MenuPopover_Divider(ui, inner))
		.addGap(6)
		.add(ui.row().size(inner, bodyH).gap(gap).align(LAYOUT_ALIGN::START).add(list).add(stack))
		.addGap(8)
		.add(ui.row().size(inner, footH).align(LAYOUT_ALIGN::CENTRE).add(hint).addSpace().add(useDefault));

	GuiCard& panel = ui.card().selectable(false).style(MenuPopoverStyle()).corners(GuiCorners(12.0f)).pad(pad, pad).size(panelWidth, panelHeight);
	panel.add(content);
	setPanel(panel, MenuPaletteCurrent().surfaceRaised);

	// while listening: the first press that is a key (or mouse button) the mapper can bind is the answer
	ui.bind([this, player]{
		if(!listen)
			return;
		CaptureEvent e;
		while(Controls().pollCapture(e))
		{
			if(e.kind != listenKind)
				continue;
			if(e.code < 0 || !Controls().usable(player, BindingTarget(e.kind, e.code)))
			{
				hintText = "That one can't be used here.  Press another, or B";
				continue;
			}
			picked = BindingTarget(e.kind, e.code);
			done = true;
			listen = false;
			return;
		}
	});
}

// ---- list pickers

std::vector<PickerItem> Picker_EmulatedItems(std::vector<int> * index)
{
	ControlsModel& m = Controls();
	const std::vector<EmulatedMode> modes = m.emulatedModes();
	std::vector<PickerItem> items;
	if(index)
		index->clear();
	for(size_t i = 0; i < modes.size(); i++)
	{
		// the advanced types are set from Settings: listed only while one is in effect, so it can be left
		if(modes[i].advanced && (int)i != m.currentEmulated())
			continue;
		if(index)
			index->push_back((int)i);
		PickerItem it;
		it.name = modes[i].name;
		it.current = (int)i == m.currentEmulated();
		MenuPopover_Wrap(it.lines, modes[i].description, 44);
		// (most descriptions already give the buttons: do not say it twice)
		if(modes[i].joysticks > 0 && modes[i].description.find("button") == std::string::npos)
			it.lines.push_back(GuiFormat("%d buttons, %d axes each.", modes[i].buttons, modes[i].axes));
		it.lines.push_back(modes[i].joysticks > 0 ? "Players without one use keys and the mouse." : "Keyboard and mouse stay available.");
		for(int p = 0; p < m.playerCount(); p++)
		{
			if(!m.player(p).connected)
				continue;
			PickerRow r;
			r.label = GuiFormat("Player %d", p + 1);
			const int slot = p - modes[i].firstPlayer;
			r.value = slot >= 0 && slot < modes[i].joysticks ? GuiFormat("Joystick %d", slot + 1) : std::string("Keys + mouse");
			it.rows.push_back(r);
		}
		items.push_back(it);
	}
	return items;
}

std::vector<PickerItem> Picker_PresetItems(int player, std::vector<int>& index)
{
	ControlsModel& m = Controls();
	const std::vector<PresetInfo> presets = m.presets();
	static const struct { int control; const char * name; } shown[] = {
		{ INPUT_BTN_A, "A Button" }, { INPUT_BTN_B, "B Button" }, { INPUT_BTN_X, "X Button" }, { INPUT_BTN_Y, "Y Button" },
		{ INPUT_BTN_UP, "D-pad Up" }, { INPUT_BTN_PLUS, "Plus" }, { INPUT_BTN_MINUS, "Minus" } };
	const int now = m.currentPreset(player);
	const bool edited = m.modified(player);

	// what a preset gives the buttons that matter most, for the right-hand pane
	const auto describe = [&](PickerItem& it, int preset){
		for(size_t c = 0; c < sizeof(shown) / sizeof(shown[0]); c++)
		{
			PickerRow r;
			r.label = shown[c].name;
			r.value = m.describeTarget(player, m.presetBinding(preset, shown[c].control));
			it.rows.push_back(r);
		}
	};

	std::vector<PickerItem> items;
	index.clear();
	// first, when this player has changed buttons: go back to the preset they started from. This is what Reset was.
	if(edited && now >= 0 && now < (int)presets.size())
	{
		PickerItem it;
		it.name = "Undo my changes";
		it.current = false;
		it.lines.push_back(GuiFormat("Back to %s.", presets[(size_t)now].name.c_str()));
		describe(it, now);
		it.divider = true;
		items.push_back(it);
		index.push_back(-1);
	}
	for(size_t i = 0; i < presets.size(); i++)
	{
		const bool inUse = (int)i == now;
		// a preset that fires the joystick means nothing without one (unless it is the one in use, which must stay visible)
		if(presets[i].needsJoystick && m.joystickButtons(player) == 0 && !inUse)
			continue;
		PickerItem it;
		it.name = presets[i].name;
		it.current = inUse;
		MenuPopover_Wrap(it.lines, presets[i].description, 44);
		describe(it, (int)i);
		items.push_back(it);
		index.push_back((int)i);
	}
	return items;
}

// ---- running the screens on the menu's main window

namespace {

// The chooser is a popover over the setup screen, which the caller has disabled and which stays drawn.
bool ChooserScreen(const char * name, int player, int control, BindingTarget& target, const BindingTarget& defaultTarget, const GuiPopover::Anchor& anchor)
{
	TargetChooserView view(name, player, control, target, defaultTarget, anchor);
	MenuScreenWindow screen(view);
	UpdateGui();
	mainWindow->changeFocus(&screen.window());
	screen.window().resetState();	// taking the focus selected the first control; the kind showing is the one to start on
	view.selectCategory();

	while(true)
	{
		if(!UpdateGui())
			return false;	// leaving the app: as Back
		if(view.chosen())
		{
			target = view.result();
			return true;
		}
		if(view.isDismissed())
		{
			if(!view.listening())
				return false;
			view.stopListening(); // B while waiting for a key only stops waiting
			view.reopen();
		}
	}
}

// Runs a picker as a popover over whatever screen is running (which stays on the window, disabled by the caller: a
// question asked in place, not a trip to another page). The index chosen, or -1 on Back. `preview` hears the index of
// the row under the cursor; `perFrame` runs after each frame (to let a screen that is not being updated follow it).
void EmulatedPicker(const GuiPopover::Anchor& anchor)
{
	std::vector<int> index;
	const int chosen = MenuPopover_Pick("What does DOS see?", Picker_EmulatedItems(&index), anchor);
	if(chosen >= 0 && (size_t)chosen < index.size())
		Controls().setEmulated(index[(size_t)chosen]);
}

// What the hint line should say after. The setup screen behind it previews the preset under the cursor.
std::string PresetPicker(int player, ControllerConfigView& behind)
{
	std::vector<int> index;
	ControlsModel& m = Controls();
	const std::string title = ConnectedCount() >= 2 ? GuiFormat("Preset for Player %d", player + 1) : std::string("Choose a preset");
	const int chosen = MenuPopover_Pick(title.c_str(), Picker_PresetItems(player, index), behind.anchorFor(ControllerConfigView::Pick::PRESET),
		[&](int i){
			const int preset = i >= 0 && (size_t)i < index.size() ? index[(size_t)i] : -1;
			behind.setPreview(preset < 0 ? m.currentPreset(player) : preset); // "Undo my changes" shows the preset they started from
		},
		[&]{ behind.refresh(); });
	behind.setPreview(-1);
	behind.refresh();
	if(chosen < 0)
		return std::string();
	const std::vector<PresetInfo> presets = m.presets();
	if(index[(size_t)chosen] < 0)
	{
		m.resetBindings(player);
		return GuiFormat("Buttons back to %s", presets[(size_t)m.currentPreset(player)].name.c_str());
	}
	m.applyPreset(player, index[(size_t)chosen]);
	return GuiFormat("Preset: %s", presets[(size_t)index[(size_t)chosen]].name.c_str());
}

// Asks something with a few answers; the index chosen, or -1.
// The device each slot's setup screen last drew, so a choice on the rail survives a rebuild or coming back to the screen
PadType shownDevice[4] = { PadType::NONE, PadType::NONE, PadType::NONE, PadType::NONE };

void ConfigScreen(int player)
{
	player = ResolvePlayer(player);
	bool leave = false;

	// The screen is built for one controller. When the player is switched, or a controller comes or goes, it is built again.
	while(!leave)
	{
		ControllerConfigView view(player, shownDevice[player & 3]);
		MenuScreenWindow screen(view);

		ProfileRow row;
		while(true)
		{
			if(!UpdateGui())
			{
				leave = true;	// leaving the app: as Back
				break;
			}
			if(view.backButton().getState() == STATE::CLICKED)
			{
				leave = true;
				break;
			}
			const int sw = view.takeSwitch();
			if(sw != 0)
			{
				player = NextPlayer(view.player(), sw);
				break;
			}
			const PadType flip = view.takeFlip();
			if(flip != PadType::NONE)
			{
				shownDevice[view.player() & 3] = flip;
				break;
			}
			if(view.outOfDate())
			{
				player = ResolvePlayer(view.player());
				break;
			}
			if(view.takeRequest(row))
			{
				BindingTarget target = Controls().binding(view.player(), row.binding);
				screen.setEnabled(false);
				if(ChooserScreen(row.name, view.player(), row.binding, target, Controls().defaultBinding(view.player(), row.binding), view.anchorForRow(row.binding)))
					Controls().setBinding(view.player(), row.binding, target);
				screen.setEnabled(true);
				mainWindow->changeFocus(&screen.window());
			}
			const ControllerConfigView::Pick pick = view.takePick();
			if(pick != ControllerConfigView::Pick::NONE)
			{
				// Both are popovers over this screen, which stays drawn (dimmed) where it is.
				std::string said;
				const GuiPopover::Anchor anchor = view.anchorFor(pick);
				screen.setEnabled(false);
				if(pick == ControllerConfigView::Pick::EMULATED)
					EmulatedPicker(anchor);
				else
					said = PresetPicker(view.player(), view);
				screen.setEnabled(true);
				// the screen takes the focus back, and the selection returns to the button that was pressed
				mainWindow->changeFocus(&screen.window());
				screen.window().resetState();
				view.selectHeader(pick);
				if(!said.empty())
					view.setStatus(said);
			}
		}
	}
}

} // namespace

const unsigned char * Controls_PadIcon(PadType t)
{
	switch(t)
	{
		case PadType::WIIMOTE: return icon_wiimote_png;
		case PadType::WIIMOTE_NUNCHUK: return icon_wiimote_nunchuk_png;
		case PadType::CLASSIC: return icon_classic_png;
		case PadType::WIIU_PRO: return icon_wiiu_pro_png;
		case PadType::GAMECUBE: return icon_gamecube_png;
		case PadType::GAMEPAD: return icon_gamepad_png;
		default: return icon_wiiu_pro_png;
	}
}

void Controls_Menu(GuiWindow * home, int player)
{
	mainWindow->remove(home);
	ConfigScreen(player);
	mainWindow->append(home);
}
