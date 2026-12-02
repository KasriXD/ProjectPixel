#pragma once

#include <string_view>

namespace px::studio {

class StudioApp;

// The tabbed toolbar under the menu bar (docs/studio.md#the-toolbar): Home, Insert,
// Test, View and Publish, each a row of labelled buttons in groups. Every button
// explains itself when the mouse is over it.
class Ribbon {
public:
    enum class Tab { Home, Insert, Test, View, Publish };

    // Takes its height from the top of the window (before the panels are laid out).
    void draw(StudioApp& app);
    void show(Tab tab) { m_selectTab = tab; m_hasSelectTab = true; }

private:
    void drawHome(StudioApp& app);
    void drawInsert(StudioApp& app);
    void drawTest(StudioApp& app);
    void drawView(StudioApp& app);
    void drawPublish(StudioApp& app);

    Tab m_selectTab = Tab::Home;
    bool m_hasSelectTab = false;
};

// The help line at the bottom of the window: what the mouse is over, in one line.
void drawHelpLine(StudioApp& app);

// The Help panel: the explanation of what the mouse was over last, at length, and
// what the selected entity is made of.
class HelpPanel {
public:
    void draw(StudioApp& app);
};

// Adds a component to the selected entity (or to a new entity named after it at
// the middle of the view when nothing is selected), as Insert does.
void insertComponent(StudioApp& app, std::string_view component);

} // namespace px::studio
