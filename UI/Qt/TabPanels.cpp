#include <LibURL/Parser.h>
#include <LibURL/URL.h>
#include <UI/Qt/Application.h>
#include <UI/Qt/Bookmarks.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/ChromeStyle.h>
#include <UI/Qt/Menu.h>
#include <UI/Qt/PanelIcons.h>
#include <UI/Qt/SessionStore.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/Tab.h>
#include <UI/Qt/TabBar.h>
#include <UI/Qt/TabPanels.h>
#include <UI/Qt/Theme.h>

#include <QContextMenuEvent>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSaveFile>
#include <QToolButton>
#include <QWheelEvent>

namespace Ladybird {

static constexpr int PANEL_CELL_SIZE = 30;
static constexpr int PANEL_STRIP_BOTTOM_MARGIN = 6;
// Lines the active panel up with the favicons of the collapsed sidebar.
static constexpr int COLLAPSED_CELL_LEFT = 5;
// Centers the button after the panels above the close buttons of the tabs.
static constexpr int LAST_BUTTON_RIGHT_MARGIN = 5;
static constexpr PaintedItems::Id NEW_PANEL_ITEM = -1;
static constexpr PaintedItems::Id MORE_PANELS_ITEM = -2;
static constexpr int FOOTER_BUTTON_SIZE = 28;
static constexpr int FOOTER_MARGIN = 4;
// Centers the button that stays in the collapsed sidebar under the favicons, which sit left of the middle.
static constexpr int FOOTER_COLLAPSED_RIGHT_MARGIN = 10;
static constexpr int FOOTER_CLOSED_LIMIT = 15;

static QIcon color_swatch(QColor const& color)
{
    QPixmap pixmap(32, 32);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawEllipse(4, 4, 24, 24);
    return pixmap;
}

QString outline_color_name(QColor const& color)
{
    for (auto const& entry : OUTLINE_COLORS) {
        if (color.isValid() && color.rgb() == entry.color)
            return entry.name;
    }
    return {};
}

static void add_color_menu(QMenu& menu, QColor const& current, bool allows_none, std::function<void(QColor)> on_choice)
{
    auto* colors = menu.addMenu("&Color");
    auto add = [&](QString const& name, QColor color) {
        auto* action = colors->addAction(name);
        if (color.isValid())
            action->setIcon(color_swatch(color));
        action->setCheckable(true);
        action->setChecked(color == current);
        QObject::connect(action, &QAction::triggered, colors, [on_choice, color] { on_choice(color); });
    };
    if (allows_none)
        add("None", {});
    for (auto const& entry : OUTLINE_COLORS)
        add(entry.name, QColor::fromRgb(entry.color));
}

static QColor next_group_color(TabOutline const& outline)
{
    auto used = outline.groups_in_panel(outline.active_panel()).size();
    return QColor::fromRgb(OUTLINE_COLORS[static_cast<size_t>(used) % std::size(OUTLINE_COLORS)].color);
}

TabPanelStrip::TabPanelStrip(TabBar& tab_bar, QWidget* parent)
    : QWidget(parent)
    , m_tab_bar(tab_bar)
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    update_height();
    connect(&tab_bar, &TabBar::outline_updated, this, [this] {
        update_height();
        update();
        // The focus follows the panel shown, such as when a shortcut switches it.
        if (auto panel = m_tab_bar.outline().active_panel(); std::exchange(m_shown_panel, panel) != panel && hasFocus())
            focus_item(panel);
        if (!QAccessible::isActive())
            return;
        report_items();
        if (auto panel = m_tab_bar.outline().active_panel(); panel != m_announced_panel) {
            painted_item_selection_changed(*this, std::exchange(m_announced_panel, panel));
            painted_item_selection_changed(*this, panel);
        }
    });
}

void TabPanelStrip::report_items()
{
    if (auto items = painted_items(); QAccessible::isActive() && items != m_announced_items) {
        m_announced_items = std::move(items);
        painted_items_changed(*this);
    }
}

void TabPanelStrip::set_shows_all_panels(bool shows_all_panels)
{
    if (m_shows_all_panels == shows_all_panels)
        return;
    m_shows_all_panels = shows_all_panels;
    m_hovered_cell = -1;
    update_height();
    update();
}

void TabPanelStrip::set_expanded(bool expanded)
{
    if (m_expanded == expanded)
        return;
    m_expanded = expanded;
    update();
}

void TabPanelStrip::set_layout_width(int width)
{
    if (m_layout_width == width)
        return;
    m_layout_width = width;
    update_height();
    update();
    report_items();
}

int TabPanelStrip::columns() const
{
    return std::max(2, m_layout_width / PANEL_CELL_SIZE);
}

bool TabPanelStrip::overflows() const
{
    return !m_shows_all_panels && m_tab_bar.outline().panels().size() + 1 > columns();
}

QList<PaintedItems::Id> TabPanelStrip::cells() const
{
    auto const& panels = m_tab_bar.outline().panels();
    PaintedItems::Id active = m_tab_bar.outline().active_panel();
    if (!m_expanded)
        return { active };
    auto is_overflowing = overflows();
    auto room = is_overflowing ? columns() - 1 : panels.size();
    QList<PaintedItems::Id> cells;
    for (qsizetype index = 0; index < room; ++index)
        cells.append(panels[index].id);
    // The panel shown always has its button.
    if (!cells.contains(active))
        cells.last() = active;
    cells.append(is_overflowing ? MORE_PANELS_ITEM : NEW_PANEL_ITEM);
    return cells;
}

void TabPanelStrip::update_height()
{
    // NB: The last cell adds a panel.
    auto cells = static_cast<int>(m_tab_bar.outline().panels().size()) + 1;
    auto rows = overflows() ? 1 : (cells + columns() - 1) / columns();
    setFixedHeight((rows * PANEL_CELL_SIZE) + PANEL_STRIP_BOTTOM_MARGIN);
}

QRect TabPanelStrip::cell_rect(int cell) const
{
    if (!m_expanded)
        return { COLLAPSED_CELL_LEFT, 0, PANEL_CELL_SIZE, PANEL_CELL_SIZE };
    auto per_row = columns();
    auto left = (cell % per_row) * PANEL_CELL_SIZE;
    // The button after the panels stays at the right edge, however many panels there are.
    if (cell == (overflows() ? per_row - 1 : m_tab_bar.outline().panels().size()))
        left = std::max(left, m_layout_width - LAST_BUTTON_RIGHT_MARGIN - PANEL_CELL_SIZE);
    return { left, (cell / per_row) * PANEL_CELL_SIZE, PANEL_CELL_SIZE, PANEL_CELL_SIZE };
}

int TabPanelStrip::cell_at(QPoint position) const
{
    auto count = cells().size();
    for (int cell = 0; cell < count; ++cell) {
        if (cell_rect(cell).contains(position))
            return cell;
    }
    return -1;
}

int TabPanelStrip::panel_at(QPoint position) const
{
    auto cell = cell_at(position);
    return cell < 0 ? 0 : static_cast<int>(std::max<PaintedItems::Id>(cells()[cell], 0));
}

bool TabPanelStrip::is_more_button_at(QPoint position) const
{
    auto cell = cell_at(position);
    return cell >= 0 && cells()[cell] == MORE_PANELS_ITEM;
}

bool TabPanelStrip::opens_more_panels_menu(PaintedItems::Id item) const
{
    if (item == MORE_PANELS_ITEM)
        return true;
    return !m_expanded && item == m_tab_bar.outline().active_panel() && !m_tab_bar.tab_widget()->can_expand_vertical_tabs_on_hover();
}

void TabPanelStrip::set_drop_panel(int panel)
{
    if (m_drop_panel == panel)
        return;
    m_drop_panel = panel;
    update();
}

void TabPanelStrip::activate(int panel)
{
    m_tab_bar.switch_to_panel(panel, TabBar::SelectLastTab::AtOnce);
}

void TabPanelStrip::add_panel()
{
    ask_for_panel(*this, "New panel", "Create", {}, PanelDialogFocus::Name, [this](auto const& look) {
        auto panel = m_tab_bar.outline().add_panel(look.name, look.icon, look.color);
        m_focused_item = panel;
        activate(panel);
    });
}

void TabPanelStrip::edit_panel(int id, PanelDialogFocus focus)
{
    auto const* panel = m_tab_bar.outline().panel(id);
    if (!panel)
        return;
    ask_for_panel(*this, "Edit panel", "Save", *panel, focus, [this, id](auto const& look) {
        // NB: The panel can go while the dialog is open.
        auto const* panel = m_tab_bar.outline().panel(id);
        if (!panel)
            return;
        auto edited = *panel;
        edited.name = look.name;
        edited.icon = look.icon;
        edited.color = look.color;
        m_tab_bar.outline().update_panel(edited);
        m_tab_bar.outline_changed();
    });
}

Optional<ToolTipContent> TabPanelStrip::tooltip_at(QPoint position) const
{
    auto cell = cell_at(position);
    if (cell < 0)
        return {};
    auto const& outline = m_tab_bar.outline();
    QString text = is_more_button_at(position) ? "More Panels" : "New Panel";
    if (auto const* panel = outline.panel(panel_at(position)))
        text = QStringLiteral("%1 (%2)").arg(panel->name).arg(outline.tab_count(panel->id, m_tab_bar.outline_order()));
    return ToolTipContent { .text = text, .rect = cell_rect(cell) };
}

bool TabPanelStrip::event(QEvent* event)
{
    // NB: Escape is also the shortcut that stops loading the page.
    if (event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        event->accept();
        return true;
    }
    return QWidget::event(event);
}

void TabPanelStrip::focusInEvent(QFocusEvent* event)
{
    QWidget::focusInEvent(event);
    // NB: The focus also comes back here from a menu or a dialog, and then stays on the item it was on.
    if (event->reason() != Qt::ActiveWindowFocusReason && event->reason() != Qt::PopupFocusReason)
        m_focused_item = 0;
    focus_item(focused_painted_item());
}

void TabPanelStrip::focusOutEvent(QFocusEvent* event)
{
    QWidget::focusOutEvent(event);
    update();
}

bool TabPanelStrip::focusNextPrevChild(bool next)
{
    if (!next || !m_tab_bar.takes_keyboard_focus())
        return QWidget::focusNextPrevChild(next);
    m_tab_bar.setFocus(Qt::TabFocusReason);
    return true;
}

void TabPanelStrip::keyPressEvent(QKeyEvent* event)
{
    if (press_key_on_item(*event))
        event->accept();
    else
        QWidget::keyPressEvent(event);
}

bool TabPanelStrip::press_key_on_item(QKeyEvent const& event)
{
    auto const items = cells();
    auto item = focused_painted_item();
    auto position = items.indexOf(item);
    if (position < 0)
        return false;
    auto move_to = [&](qsizetype target) { focus_item(items[std::clamp<qsizetype>(target, 0, items.size() - 1)]); };

    switch (event.key()) {
    case Qt::Key_Left:
        move_to(position - 1);
        return true;
    case Qt::Key_Right:
        move_to(position + 1);
        return true;
    case Qt::Key_Home:
        move_to(0);
        return true;
    case Qt::Key_End:
        move_to(items.size() - 1);
        return true;
    case Qt::Key_Up:
        if (position >= columns())
            move_to(position - columns());
        return true;
    case Qt::Key_Down:
        // The tabs are below the last row of panels.
        if (position / columns() < (items.size() - 1) / columns())
            move_to(position + columns());
        else if (m_tab_bar.takes_keyboard_focus())
            m_tab_bar.focus_first_item();
        return true;
    case Qt::Key_Space:
        act_on_painted_item(item, PaintedItems::Action::Press);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        act_on_painted_item(item, PaintedItems::Action::Press);
        if (item > 0 && m_tab_bar.takes_keyboard_focus())
            m_tab_bar.setFocus(Qt::ShortcutFocusReason);
        return true;
    case Qt::Key_F2:
        edit_panel(static_cast<int>(item));
        return true;
    case Qt::Key_Escape:
        if (auto* browser_window = qobject_cast<BrowserWindow*>(window()))
            browser_window->focus_page();
        return true;
    default:
        return false;
    }
}

void TabPanelStrip::focus_item(PaintedItems::Id item)
{
    m_focused_item = item;
    update();
    painted_item_focused(*this, item);
}

PaintedItems::Id TabPanelStrip::focused_painted_item() const
{
    if (!hasFocus())
        return 0;
    return cells().contains(m_focused_item) ? m_focused_item : m_tab_bar.outline().active_panel();
}

void TabPanelStrip::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    auto const& outline = m_tab_bar.outline();
    auto text_color = Theme::chrome(*this).text;

    auto fill_cell = [&](QRect const& cell, qreal alpha) {
        auto fill = text_color;
        fill.setAlphaF(alpha);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(QRectF(cell).adjusted(1, 1, -1, -1), 6, 6);
    };

    auto paint_panel = [&](TabOutline::Panel const& panel, QRect const& rect, bool is_hovered) {
        auto is_active = panel.id == outline.active_panel();
        if (panel.id == m_drop_panel)
            fill_cell(rect, 0.30);
        else if (is_active)
            fill_cell(rect, 0.14);
        else if (is_hovered)
            fill_cell(rect, 0.07);

        painter.setOpacity(is_active || is_hovered ? 1.0 : 0.65);
        paint_panel_icon(painter, rect, panel.icon, panel.name, panel.color.isValid() ? panel.color : text_color);
        painter.setOpacity(1.0);
        if (is_active) {
            auto line = panel.color.isValid() ? panel.color : Theme::accent();
            painter.fillRect(QRect(rect.left() + 8, rect.bottom() - 2, rect.width() - 16, 2), line);
        }
    };

    auto paint_focus_ring = [&](QRect const& rect) {
        painter.setPen(QPen(Theme::accent(), 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(QRectF(rect).adjusted(2, 2, -2, -2), 5, 5);
    };

    auto paint_button = [&](PaintedItems::Id item, QRect const& rect, bool is_hovered) {
        if (is_hovered)
            fill_cell(rect, 0.07);
        painter.setPen(QPen(Theme::chrome(*this).muted, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        auto center = QRectF(rect).center();
        if (item == MORE_PANELS_ITEM) {
            painter.drawPolyline(QPolygonF { { center + QPointF(-4.5, -2) }, { center + QPointF(0, 2.5) }, { center + QPointF(4.5, -2) } });
            return;
        }
        painter.drawLine(center - QPointF(5, 0), center + QPointF(5, 0));
        painter.drawLine(center - QPointF(0, 5), center + QPointF(0, 5));
    };

    auto const items = cells();
    for (int cell = 0; cell < items.size(); ++cell) {
        auto is_hovered = m_expanded && cell == m_hovered_cell;
        if (auto const* panel = outline.panel(static_cast<int>(items[cell])); !panel)
            paint_button(items[cell], cell_rect(cell), is_hovered);
        else if (!m_is_dragging || panel->id != m_pressed_panel)
            paint_panel(*panel, cell_rect(cell), is_hovered);
    }
    if (auto item = focused_painted_item(); item && !m_is_dragging)
        paint_focus_ring(cell_rect(static_cast<int>(items.indexOf(item))));

    if (m_is_dragging) {
        // The dragged panel covers those that it passes over.
        painter.setPen(Qt::NoPen);
        painter.setBrush(Theme::chrome(*this).sidebar_active_tab);
        painter.drawRoundedRect(QRectF(dragged_rect()).adjusted(1, 1, -1, -1), 6, 6);
        if (auto const* panel = outline.panel(m_pressed_panel))
            paint_panel(*panel, dragged_rect(), true);
    }
}

int TabPanelStrip::index_of(int id) const
{
    auto const& panels = m_tab_bar.outline().panels();
    for (int index = 0; index < panels.size(); ++index) {
        if (panels[index].id == id)
            return index;
    }
    return 0;
}

QRect TabPanelStrip::dragged_rect() const
{
    // NB: The last cell is a button.
    auto last = static_cast<int>(cells().size()) - 2;
    auto position = m_drag_position - m_press_offset;
    return {
        std::clamp(position.x(), 0, std::min(columns() - 1, last) * PANEL_CELL_SIZE),
        std::clamp(position.y(), 0, (last / columns()) * PANEL_CELL_SIZE),
        PANEL_CELL_SIZE,
        PANEL_CELL_SIZE,
    };
}

void TabPanelStrip::drag_panel_to(QPoint position)
{
    if (!m_is_dragging) {
        m_is_dragging = true;
        m_index_before_drag = index_of(m_pressed_panel);
        m_hovered_cell = -1;
        hide_tooltip();
        qApp->installEventFilter(this);
    }
    m_drag_position = position;
    if (is_more_button_at(position))
        set_shows_all_panels(true);

    // The other panels make way once the dragged one covers half of their place.
    auto center = dragged_rect().center();
    auto cell = ((center.y() / PANEL_CELL_SIZE) * columns()) + (center.x() / PANEL_CELL_SIZE);
    if (cells().indexOf(m_pressed_panel) != cell)
        m_tab_bar.outline().move_panel(m_pressed_panel, cell);
    update();
}

void TabPanelStrip::end_panel_drag()
{
    m_pressed_panel = 0;
    if (!m_is_dragging)
        return;
    m_is_dragging = false;
    set_shows_all_panels(false);
    qApp->removeEventFilter(this);
    m_tab_bar.outline_changed();
    update();
}

bool TabPanelStrip::eventFilter(QObject* watched, QEvent* event)
{
    auto is_key = event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress;
    if (m_is_dragging && is_key && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        m_tab_bar.outline().move_panel(m_pressed_panel, m_index_before_drag);
        end_panel_drag();
        event->accept();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void TabPanelStrip::mousePressEvent(QMouseEvent* event)
{
    auto cell = cell_at(event->pos());
    if (cell < 0) {
        event->ignore();
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;
    auto panel = panel_at(event->pos());
    if (!panel || !m_expanded) {
        act_on_painted_item(cells()[cell], PaintedItems::Action::Press);
        return;
    }
    m_pressed_panel = panel;
    m_press_position = event->pos();
    m_press_offset = event->pos() - cell_rect(cell).topLeft();
    activate(panel);
}

void TabPanelStrip::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        end_panel_drag();
}

void TabPanelStrip::mouseMoveEvent(QMouseEvent* event)
{
    if (m_pressed_panel && event->buttons().testFlag(Qt::LeftButton)) {
        if (m_is_dragging || (event->pos() - m_press_position).manhattanLength() >= QApplication::startDragDistance())
            drag_panel_to(event->pos());
        return;
    }
    if (auto cell = cell_at(event->pos()); cell != m_hovered_cell) {
        m_hovered_cell = cell;
        update();
    }
}

void TabPanelStrip::mouseDoubleClickEvent(QMouseEvent* event)
{
    // NB: The empty part of the sidebar takes a double click as one on the title bar.
    if (cell_at(event->pos()) < 0)
        event->ignore();
}

void TabPanelStrip::leaveEvent(QEvent*)
{
    m_hovered_cell = -1;
    update();
}

void TabPanelStrip::wheelEvent(QWheelEvent* event)
{
    event->accept();
    if (m_is_dragging)
        return;
    m_wheel_delta += event->angleDelta().y();
    if (std::abs(m_wheel_delta) < 120)
        return;
    auto step = m_wheel_delta > 0 ? -1 : 1;
    m_wheel_delta = 0;

    m_tab_bar.step_panel(step, TabBar::StepsAround::No);
}

void TabPanelStrip::contextMenuEvent(QContextMenuEvent* event)
{
    end_panel_drag();
    if (event->reason() != QContextMenuEvent::Keyboard)
        show_menu(panel_at(event->pos()), event->globalPos());
    else if (auto item = focused_painted_item(); item > 0)
        act_on_painted_item(item, PaintedItems::Action::ShowMenu);
}

QString TabPanelStrip::painted_items_name() const
{
    return "Tab Panels";
}

QList<PaintedItems::Id> TabPanelStrip::painted_items() const
{
    QList<PaintedItems::Id> items;
    for (auto const& panel : m_tab_bar.outline().panels())
        items.append(panel.id);
    items.append(overflows() ? MORE_PANELS_ITEM : NEW_PANEL_ITEM);
    return items;
}

std::optional<PaintedItems::Item> TabPanelStrip::painted_item(PaintedItems::Id id) const
{
    auto const& outline = m_tab_bar.outline();
    auto index = static_cast<int>(painted_items().indexOf(id));
    if (index < 0)
        return {};
    PaintedItems::Item item;
    item.position = index + 1;
    item.item_count = static_cast<int>(outline.panels().size()) + 1;
    if (auto cell = cells().indexOf(id); cell >= 0)
        item.rect = cell_rect(static_cast<int>(cell));
    if (id == NEW_PANEL_ITEM) {
        item.name = "New Panel";
        return item;
    }
    if (id == MORE_PANELS_ITEM) {
        item.name = "More Panels";
        item.role = QAccessible::ButtonMenu;
        item.state.hasPopup = true;
        return item;
    }
    auto tab_count = outline.tab_count(static_cast<int>(id), m_tab_bar.outline_order());
    item.name = outline.panel(static_cast<int>(id))->name;
    item.description = tab_count == 1 ? QStringLiteral("1 tab") : QStringLiteral("%1 tabs").arg(tab_count);
    item.role = QAccessible::PageTab;
    item.state.selectable = true;
    item.state.selected = id == outline.active_panel();
    item.has_menu = true;
    return item;
}

void TabPanelStrip::act_on_painted_item(PaintedItems::Id id, PaintedItems::Action action)
{
    if (action == PaintedItems::Action::ShowMenu)
        show_menu(static_cast<int>(id), mapToGlobal(cell_rect(std::max(0, static_cast<int>(cells().indexOf(id)))).center()));
    else if (id == NEW_PANEL_ITEM)
        add_panel();
    else if (opens_more_panels_menu(id))
        show_more_panels_menu();
    else
        m_tab_bar.tab_widget()->keep_focus_during([&] { activate(static_cast<int>(id)); });
}

static QAction* add_panel_action(QMenu& menu, TabOutline::Panel const& panel)
{
    auto icon = create_panel_icon(panel.icon, panel.color.isValid() ? panel.color : ChromeStyle::chrome_text(menu.palette()), menu.devicePixelRatioF());
    auto name = panel.icon.isEmpty() || panel.icon.startsWith(LUCIDE_PREFIX) ? panel.name : QStringLiteral("%1 %2").arg(panel.icon, panel.name);
    return menu.addAction(icon, name.replace('&', "&&"));
}

void TabPanelStrip::show_more_panels_menu()
{
    auto* menu = &m_tab_bar.create_sidebar_menu();
    auto const items = cells();
    for (auto const& panel : m_tab_bar.outline().panels()) {
        if (items.contains(panel.id))
            continue;
        connect(add_panel_action(*menu, panel), &QAction::triggered, this, [this, id = panel.id] {
            act_on_painted_item(id, PaintedItems::Action::Press);
        });
    }
    menu->addSeparator();
    connect(menu->addAction("&New Panel…"), &QAction::triggered, this, &TabPanelStrip::add_panel);
    auto button = cell_rect(static_cast<int>(items.size()) - 1);
    m_tab_bar.execute_sidebar_menu(*menu, mapToGlobal(button.bottomLeft() + QPoint(0, 4)));
}

void TabPanelStrip::show_menu(int id, QPoint global_position)
{
    auto& outline = m_tab_bar.outline();
    auto const* found = outline.panel(id);
    if (!found)
        return;
    auto panel = *found;

    auto apply = [this](TabOutline::Panel const& changed) {
        m_tab_bar.outline().update_panel(changed);
        m_tab_bar.outline_changed();
    };
    auto* menu = &m_tab_bar.create_sidebar_menu();
    connect(menu->addAction("&Rename…"), &QAction::triggered, this, [this, id] { edit_panel(id); });
    connect(menu->addAction("Change &Icon…"), &QAction::triggered, this, [this, id] { edit_panel(id, PanelDialogFocus::Icon); });
    add_color_menu(*menu, panel.color, true, [panel, apply](QColor color) mutable {
        panel.color = color;
        apply(panel);
    });
    menu->addSeparator();

    int index = 0;
    while (outline.panels()[index].id != id)
        ++index;
    auto add_move = [&](QString const& text, int destination) {
        auto* action = menu->addAction(text);
        action->setEnabled(destination >= 0 && destination < outline.panels().size());
        connect(action, &QAction::triggered, this, [this, id, destination] {
            m_tab_bar.outline().move_panel(id, destination);
            m_tab_bar.outline_changed();
        });
    };
    add_move("Move &Left", index - 1);
    add_move("Move Ri&ght", index + 1);
    menu->addSeparator();
    auto* remove = menu->addAction("&Delete Panel and Keep Tabs");
    remove->setEnabled(outline.panels().size() > 1);
    connect(remove, &QAction::triggered, this, [this, id] {
        m_tab_bar.outline().remove_panel(id);
        m_tab_bar.outline_changed();
    });
    m_tab_bar.execute_sidebar_menu(*menu, global_position);
}

TabPanelFooter::TabPanelFooter(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(FOOTER_MARGIN, FOOTER_MARGIN, FOOTER_MARGIN, 0);
    layout->setSpacing(4);
    auto add_button = [&](QString const& name) {
        auto* button = new QToolButton(this);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setFixedSize(FOOTER_BUTTON_SIZE, FOOTER_BUTTON_SIZE);
        button->setIconSize({ 16, 16 });
        button->setToolTip(name);
        button->setAccessibleName(name);
        layout->addWidget(button);
        return button;
    };
    layout->addStretch(1);
    m_closed_button = add_button("Recently Closed Tabs");
    m_bookmarks_button = add_button("Bookmarks");
    m_history_button = add_button("History");
    layout->addStretch(1);

    m_closed_menu = new QMenu(m_closed_button);
    m_bookmarks_menu = &Application::bookmarks().create_menu(*m_bookmarks_button);
    connect(m_closed_button, &QToolButton::clicked, this, &TabPanelFooter::show_recently_closed);
    connect(m_bookmarks_button, &QToolButton::clicked, this, [this] {
        m_bookmarks_menu->popup(m_bookmarks_button->mapToGlobal(QPoint(0, -m_bookmarks_menu->sizeHint().height() - 4)));
    });
    connect(m_history_button, &QToolButton::clicked, this, [this] {
        auto url = URL::Parser::basic_parse("about:history"sv).release_value();
        auto* browser_window = qobject_cast<BrowserWindow*>(window());
        if (browser_window && !browser_window->activate_tab_with_url(url, URL::ExcludeFragment::Yes))
            browser_window->new_tab_from_url(url, Web::HTML::ActivateTab::Yes, BrowserWindow::TabLocation::end());
    });
    recreate_icons();
}

void TabPanelFooter::set_expanded(bool expanded)
{
    m_bookmarks_button->setVisible(expanded);
    m_history_button->setVisible(expanded);
    layout()->setContentsMargins(FOOTER_MARGIN, FOOTER_MARGIN, expanded ? FOOTER_MARGIN : FOOTER_COLLAPSED_RIGHT_MARGIN, 0);
}

bool TabPanelFooter::has_open_menu() const
{
    return m_closed_menu->isVisible() || m_bookmarks_menu->isVisible();
}

void TabPanelFooter::recreate_icons()
{
    auto color = Theme::chrome(*this).text;
    auto draw = [&](auto const& paint) {
        auto ratio = devicePixelRatioF();
        QPixmap pixmap(QSize(16, 16) * ratio);
        pixmap.setDevicePixelRatio(ratio);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(color, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        paint(painter);
        return QIcon(pixmap);
    };
    m_closed_button->setIcon(draw([](QPainter& painter) {
        painter.drawLine(QPointF(2.5, 4.5), QPointF(13.5, 4.5));
        painter.drawPolyline(QPolygonF { { 6, 4 }, { 6, 2.5 }, { 10, 2.5 }, { 10, 4 } });
        painter.drawPolyline(QPolygonF { { 4, 4.5 }, { 4.6, 13.5 }, { 11.4, 13.5 }, { 12, 4.5 } });
        painter.drawLine(QPointF(6.7, 7), QPointF(6.9, 11));
        painter.drawLine(QPointF(9.3, 7), QPointF(9.1, 11));
    }));
    m_bookmarks_button->setIcon(draw([](QPainter& painter) {
        painter.drawPolygon(QPolygonF { { 4, 2.5 }, { 12, 2.5 }, { 12, 13.5 }, { 8, 10.5 }, { 4, 13.5 } });
    }));
    m_history_button->setIcon(draw([](QPainter& painter) {
        painter.drawEllipse(QPointF(8, 8), 5.7, 5.7);
        painter.drawPolyline(QPolygonF { { 8, 4.8 }, { 8, 8 }, { 10.3, 9.4 } });
    }));
}

void TabPanelFooter::show_recently_closed()
{
    m_closed_menu->clear();
    auto* browser_window = qobject_cast<BrowserWindow*>(window());
    if (!browser_window)
        return;
    for (auto const& unit : browser_window->session().recently_closed_units(FOOTER_CLOSED_LIMIT)) {
        auto entry = browser_window->history_entry_for_url(unit.active_url);
        auto title = entry.has_value() && entry->title.has_value() ? qstring_from_ak_string(*entry->title) : qstring_from_ak_string(unit.active_url.serialize());
        if (unit.tab_count > 1)
            title = QStringLiteral("%1 (+%2)").arg(title).arg(unit.tab_count - 1);
        auto text = fontMetrics().elidedText(title, Qt::ElideRight, 360).replace('&', "&&");
        auto* action = m_closed_menu->addAction(browser_window->favicon_for_unloaded_tab(unit.active_url, entry), text);
        connect(action, &QAction::triggered, browser_window, [browser_window, id = unit.id] {
            Application::the().reopen_recently_closed_tab(browser_window, id);
        });
    }
    if (m_closed_menu->isEmpty())
        m_closed_menu->addAction("No Recently Closed Tabs")->setEnabled(false);
    m_closed_menu->popup(m_closed_button->mapToGlobal(QPoint(0, -m_closed_menu->sizeHint().height() - 4)));
}

static constexpr int MAX_SAVED_WINDOWS = 30;
// As many as the session store keeps for reopening.
static constexpr int MAX_SAVED_CLOSED_TABS = 25;
static QString s_panels_path;
static QJsonObject s_closed_tabs;

static void remove_oldest_beyond(QJsonObject& saved, int limit)
{
    while (saved.size() > limit) {
        auto oldest = saved.begin();
        for (auto it = saved.begin(); it != saved.end(); ++it) {
            if (it.value().toObject()["savedAt"].toDouble() < oldest.value().toObject()["savedAt"].toDouble())
                oldest = it;
        }
        saved.erase(oldest);
    }
}

static QJsonObject read_panels_file()
{
    QFile file(s_panels_path);
    if (s_panels_path.isEmpty() || !file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

static void write_panels_file(QJsonObject const& contents)
{
    QSaveFile file(s_panels_path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning("Unable to save the tab panels: %s", qPrintable(file.errorString()));
        return;
    }
    file.write(QJsonDocument(contents).toJson(QJsonDocument::Compact));
    if (!file.commit())
        qWarning("Unable to save the tab panels: %s", qPrintable(file.errorString()));
}

void TabPanelsFile::set_directory(QString const& directory)
{
    s_panels_path = QDir(directory).filePath("TabPanels.json");
    s_closed_tabs = read_panels_file()["closedTabs"].toObject();
}

void TabPanelsFile::keep_only_windows(ReadonlySpan<i64> ids)
{
    // The tab that a closed tab was under went away with its window. The name of the panel still tells where it goes.
    for (auto it = s_closed_tabs.begin(); it != s_closed_tabs.end(); ++it) {
        auto place = it.value().toObject();
        if (ids.contains_slow(place["window"].toString().toLongLong()))
            continue;
        place.remove("window");
        place.remove("parent");
        it.value() = place;
    }

    auto file = read_panels_file();
    auto windows = file["windows"].toObject();
    auto const saved_count = windows.size();
    for (auto const& id : windows.keys()) {
        if (!ids.contains_slow(id.toLongLong()))
            windows.remove(id);
    }
    if (windows.size() == saved_count)
        return;
    file["windows"] = windows;
    file["closedTabs"] = s_closed_tabs;
    write_panels_file(file);
}

QJsonObject TabPanelsFile::load(qint64 window_id)
{
    auto const file = read_panels_file();
    auto const window = file["windows"].toObject()[QString::number(window_id)].toObject();
    if (!window.isEmpty())
        return window;
    return { { "panels", file["panels"] }, { "active", file["active"] } };
}

void TabPanelsFile::save(qint64 window_id, QJsonObject outline)
{
    if (s_panels_path.isEmpty())
        return;

    auto windows = read_panels_file()["windows"].toObject();
    auto panels = outline["panels"];
    auto active = outline["active"];
    outline["savedAt"] = QDateTime::currentMSecsSinceEpoch();
    windows[QString::number(window_id)] = outline;
    remove_oldest_beyond(windows, MAX_SAVED_WINDOWS);

    write_panels_file({ { "windows", windows }, { "closedTabs", s_closed_tabs }, { "panels", panels }, { "active", active } });
}

void TabPanelsFile::tab_closed(qint64 tab_id, QJsonObject place)
{
    place["savedAt"] = QDateTime::currentMSecsSinceEpoch();
    s_closed_tabs[QString::number(tab_id)] = place;
    remove_oldest_beyond(s_closed_tabs, MAX_SAVED_CLOSED_TABS);
}

QJsonObject TabPanelsFile::take_closed_tab(qint64 tab_id)
{
    return s_closed_tabs.take(QString::number(tab_id)).toObject();
}

void fill_panels_menu(QMenu& menu, TabBar& tab_bar, QList<TabOutline::Key> const& tabs)
{
    auto& outline = tab_bar.outline();

    menu.clear();
    for (auto const& panel : outline.panels()) {
        auto* action = add_panel_action(menu, panel);
        action->setEnabled(panel.id != outline.panel_of(tabs.first()));
        QObject::connect(action, &QAction::triggered, &tab_bar, [&tab_bar, tabs, id = panel.id] {
            tab_bar.move_to_panel(tabs, id);
        });
    }
    menu.addSeparator();
    QObject::connect(menu.addAction("&New Panel…"), &QAction::triggered, &tab_bar, [&tab_bar, tabs] {
        ask_for_panel(tab_bar, "New panel", "Create", {}, PanelDialogFocus::Name, [&tab_bar, tabs](auto const& look) {
            tab_bar.move_to_panel(tabs, tab_bar.outline().add_panel(look.name, look.icon, look.color));
        });
    });
}

void fill_groups_menu(QMenu& menu, TabBar& tab_bar, QList<TabOutline::Key> const& tabs)
{
    auto& outline = tab_bar.outline();

    menu.clear();
    // The group that all of the tabs are in, if any.
    auto current_group = outline.group_of(tabs.first());
    auto is_in_group = false;
    for (auto tab : tabs) {
        is_in_group |= outline.group_of(tab) != 0;
        if (outline.group_of(tab) != current_group)
            current_group = 0;
    }
    QObject::connect(menu.addAction("&New Group…"), &QAction::triggered, &tab_bar, [&tab_bar, tabs] { ask_for_group(tab_bar, tabs); });
    auto* leave = menu.addAction("&Remove from Group");
    leave->setEnabled(is_in_group);
    QObject::connect(leave, &QAction::triggered, &tab_bar, [&tab_bar, tabs] { tab_bar.move_to_group(tabs, 0); });
    menu.addSeparator();
    for (auto const& group : outline.groups_in_panel(outline.panel_of(tabs.first()))) {
        auto* action = menu.addAction(color_swatch(group.color), QString(group.name).replace('&', "&&"));
        action->setEnabled(group.id != current_group);
        QObject::connect(action, &QAction::triggered, &tab_bar, [&tab_bar, tabs, id = group.id] { tab_bar.move_to_group(tabs, id); });
    }
}

void ask_for_group(TabBar& tab_bar, QList<TabOutline::Key> const& tabs)
{
    ask_for_group_name(tab_bar, "New group", "Create", {}, [&tab_bar, tabs](auto const& name) {
        tab_bar.create_group_with(tabs, name, next_group_color(tab_bar.outline()));
    });
}

void rename_group(TabBar& tab_bar, int id)
{
    auto const* group = tab_bar.outline().group(id);
    if (!group)
        return;
    ask_for_group_name(tab_bar, "Rename group", "Rename", group->name, [&tab_bar, id](auto const& name) {
        // NB: The group can go while the dialog is open.
        auto const* group = tab_bar.outline().group(id);
        if (!group)
            return;
        auto renamed = *group;
        renamed.name = name;
        tab_bar.outline().update_group(renamed);
        tab_bar.outline_changed();
    });
}

static void add_new_window_action(QMenu& menu, TabBar& tab_bar, QList<TabOutline::Key> const& tabs)
{
    auto* action = menu.addAction("Move to New &Window");
    action->setEnabled(tab_bar.outline().branches(tabs, tab_bar.outline_order()).size() < tab_bar.count());
    QObject::connect(action, &QAction::triggered, &tab_bar, [&tab_bar, tabs] { tab_bar.move_tabs_to_new_window(tabs); });
}

void show_selected_tabs_menu(TabBar& tab_bar, QPoint global_position)
{
    auto const tabs = tab_bar.selected_tabs();
    if (tabs.isEmpty())
        return;

    auto* menu = &tab_bar.create_sidebar_menu();
    fill_panels_menu(*menu->addMenu("Move to &Panel"), tab_bar, tabs);
    fill_groups_menu(*menu->addMenu("Move to &Group"), tab_bar, tabs);
    menu->addSeparator();
    add_new_window_action(*menu, tab_bar, tabs);
    menu->addSeparator();
    QObject::connect(menu->addAction(QStringLiteral("&Close %1 Tabs").arg(tabs.size())), &QAction::triggered, &tab_bar, [&tab_bar, tabs] { tab_bar.close_tabs(tabs); });
    tab_bar.execute_sidebar_menu(*menu, global_position);
}

void show_group_menu(TabBar& tab_bar, int id, QPoint global_position)
{
    auto const* found = tab_bar.outline().group(id);
    if (!found)
        return;
    auto group = *found;

    auto* menu = &tab_bar.create_sidebar_menu();
    QObject::connect(menu->addAction("&Rename…"), &QAction::triggered, &tab_bar, [&tab_bar, id] { rename_group(tab_bar, id); });
    add_color_menu(*menu, group.color, false, [&tab_bar, group](QColor color) mutable {
        group.color = color;
        tab_bar.outline().update_group(group);
        tab_bar.outline_changed();
    });
    menu->addSeparator();
    QObject::connect(menu->addAction("&Ungroup"), &QAction::triggered, &tab_bar, [&tab_bar, id] {
        tab_bar.outline().remove_group(id);
        tab_bar.outline_changed();
    });
    add_new_window_action(*menu, tab_bar, tab_bar.tabs_in_group(id));
    menu->addSeparator();
    QObject::connect(menu->addAction("&Close Tabs in Group"), &QAction::triggered, &tab_bar, [&tab_bar, id] { tab_bar.close_tabs(tab_bar.tabs_in_group(id)); });
    tab_bar.execute_sidebar_menu(*menu, global_position);
}

}
