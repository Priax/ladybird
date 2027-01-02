#pragma once

#include <UI/Qt/PanelDialog.h>
#include <UI/Qt/PlainText.h>
#include <UI/Qt/TabAccessibility.h>
#include <UI/Qt/TabOutline.h>

#include <QJsonObject>
#include <QWidget>

class QMenu;
class QToolButton;

namespace Ladybird {

class Tab;
class TabBar;

// The colors that panels and groups can have.
struct NamedColor {
    char const* name;
    QRgb color;
};
inline constexpr NamedColor OUTLINE_COLORS[] = {
    { "Blue", 0xff4a90e2 },
    { "Turquoise", 0xff1fb5a8 },
    { "Green", 0xff4caf50 },
    { "Yellow", 0xffe0b000 },
    { "Orange", 0xffef7f1a },
    { "Red", 0xffe0483e },
    { "Pink", 0xffe667af },
    { "Purple", 0xff9b59d0 },
};

// The row of panel buttons above vertical tabs. A menu lists the panels that don't fit. While the sidebar is collapsed,
// the strip only shows the active panel.
class TabPanelStrip final
    : public QWidget
    , public PaintedItems {
    Q_OBJECT

public:
    TabPanelStrip(TabBar&, QWidget* parent);

    void set_expanded(bool);
    // The strip keeps the height it has at this width, so that no tab moves while the sidebar opens.
    void set_layout_width(int);
    // Returns nothing if no button is at the position.
    Optional<ToolTipContent> tooltip_at(QPoint) const;
    // Returns the panel whose button is at the position, or 0.
    int panel_at(QPoint) const;
    // Returns whether the button of the menu that lists the other panels is at the position.
    bool is_more_button_at(QPoint) const;
    // Shows all of the panels, on as many rows as they take, for a drag to reach them.
    void set_shows_all_panels(bool);
    // Highlights the panel that a dragged tab would move to.
    void set_drop_panel(int);
    // Ask for the name and the icon of a new panel, or for others for a panel.
    void add_panel();
    void edit_panel(int panel, PanelDialogFocus = PanelDialogFocus::Name);

private:
    virtual bool event(QEvent*) override;
    virtual void paintEvent(QPaintEvent*) override;
    virtual void mousePressEvent(QMouseEvent*) override;
    virtual void mouseMoveEvent(QMouseEvent*) override;
    virtual void mouseReleaseEvent(QMouseEvent*) override;
    virtual void mouseDoubleClickEvent(QMouseEvent*) override;
    virtual void leaveEvent(QEvent*) override;
    virtual void wheelEvent(QWheelEvent*) override;
    virtual void contextMenuEvent(QContextMenuEvent*) override;
    virtual void keyPressEvent(QKeyEvent*) override;
    virtual void focusInEvent(QFocusEvent*) override;
    virtual void focusOutEvent(QFocusEvent*) override;
    virtual bool focusNextPrevChild(bool next) override;
    virtual bool eventFilter(QObject*, QEvent*) override;

    // An item is either the button of a panel, whose ID is the panel's, or the button after them, which adds a panel or
    // opens the menu of those that don't fit.
    virtual QString painted_items_name() const override;
    virtual QList<PaintedItems::Id> painted_items() const override;
    virtual std::optional<PaintedItems::Item> painted_item(PaintedItems::Id) const override;
    virtual PaintedItems::Id focused_painted_item() const override;
    virtual void act_on_painted_item(PaintedItems::Id, PaintedItems::Action) override;
    void show_menu(int panel, QPoint global_position);

    int index_of(int panel) const;
    void drag_panel_to(QPoint);
    QRect dragged_rect() const;
    void end_panel_drag();

    int columns() const;
    bool overflows() const;
    // The items that the strip has room for, in order.
    QList<PaintedItems::Id> cells() const;
    // The active panel also opens the menu, in a collapsed sidebar that doesn't open on hover.
    bool opens_more_panels_menu(PaintedItems::Id) const;
    void update_height();
    void report_items();
    void show_more_panels_menu();
    QRect cell_rect(int cell) const;
    int cell_at(QPoint) const;
    void activate(int panel);
    void focus_item(PaintedItems::Id);
    bool press_key_on_item(QKeyEvent const&);

    TabBar& m_tab_bar;
    bool m_expanded { true };
    bool m_shows_all_panels { false };
    int m_layout_width { 0 };
    int m_hovered_cell { -1 };
    int m_drop_panel { 0 };
    int m_wheel_delta { 0 };
    QList<PaintedItems::Id> m_announced_items;
    int m_announced_panel { 0 };
    PaintedItems::Id m_focused_item { 0 };
    int m_shown_panel { 0 };

    int m_pressed_panel { 0 };
    QPoint m_press_position;
    QPoint m_press_offset;
    bool m_is_dragging { false };
    int m_index_before_drag { 0 };
    QPoint m_drag_position;
};

// The buttons at the bottom of the sidebar: recently closed tabs, bookmarks and history.
class TabPanelFooter final : public QWidget {
    Q_OBJECT

public:
    explicit TabPanelFooter(QWidget* parent);

    void set_expanded(bool);
    void recreate_icons();
    bool has_open_menu() const;

private:
    void show_recently_closed();

    QMenu* m_bookmarks_menu { nullptr };
    QMenu* m_closed_menu { nullptr };
    QToolButton* m_closed_button { nullptr };
    QToolButton* m_bookmarks_button { nullptr };
    QToolButton* m_history_button { nullptr };
};

// Keeps the panels, groups and trees of windows in a file beside the session database, which stays as Ladybird made it.
class TabPanelsFile {
public:
    // Nothing is saved until this is called.
    static void set_directory(QString const&);
    // Forgets the windows that are not in the session database, as a new window can get the id of one of them.
    static void keep_only_windows(ReadonlySpan<i64> ids);
    // Returns the last saved panels, without tabs, for a window that was not saved.
    static QJsonObject load(qint64 window_id);
    static void save(qint64 window_id, QJsonObject outline);
    // Remembers where a closed tab was, for when it reopens. The next save writes it.
    static void tab_closed(qint64 tab_id, QJsonObject place);
    static QJsonObject take_closed_tab(qint64 tab_id);
};

// Fill the submenus of a tab's context menu that move it to another panel or group.
void fill_panels_menu(QMenu&, TabBar&, QList<TabOutline::Key> const& tabs);
void fill_groups_menu(QMenu&, TabBar&, QList<TabOutline::Key> const& tabs);
void show_selected_tabs_menu(TabBar&, QPoint global_position);
void show_group_menu(TabBar&, int group, QPoint global_position);
// Ask for the name of a new group for tabs, or for another name for a group.
void ask_for_group(TabBar&, QList<TabOutline::Key> const& tabs);
void rename_group(TabBar&, int group);
// Returns the name of a color of the palette, or an empty string.
QString outline_color_name(QColor const&);

}
